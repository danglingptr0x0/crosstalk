#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <dangling/core/err.h>
#include <dangling/str/fmt.h>
#include <dangling/core/macros.h>
#include <dangling/str/str.h>

#include "eda/ui/analyzer.h"
#include "ui/cell.h"
#include "ui/theme.h"

#define ANALYZER_STEP 1
#define ANALYZER_ORIG_COL 0
#define ANALYZER_HDR_ROW 0
#define ANALYZER_LANE_ROW_FIRST 1
#define ANALYZER_LANE_ROW_CUNT 3
#define ANALYZER_LANE_MID_ROW 1
#define ANALYZER_LANE_LO_ROW 2
#define ANALYZER_RULER_ROW_CUNT 1
#define ANALYZER_RULER_TICK_CELLS 16
#define ANALYZER_RULER_UNIT_MIN 10
#define ANALYZER_LABEL_W 24
#define ANALYZER_BUS_LABEL_MIN_CELLS 6
#define ANALYZER_HINT_TEXT "analyzer <sigs|arr[i]|arr[lo:hi]>; up to 4 lanes; analyzer span <cycles, or a time like 200ns on a timed design>; analyzer off"
#define ANALYZER_HDR_FMT "span %u64 cycles; now %u64"
#define ANALYZER_HDR_TIMED_FMT "span %u64%s; now %u64 ps"
#define ANALYZER_RULER_FMT "%u64%s"
#define ANALYZER_LABEL_FMT "%.18s 0x%X64"
#define ANALYZER_BUS_LABEL_FMT "%X64"
#define ANALYZER_UNIT_CYCLE_TEXT ""
#define ANALYZER_UNIT_PS_TEXT " ps"
#define ANALYZER_UNIT_NS_TEXT " ns"
#define ANALYZER_UNIT_US_TEXT " us"
#define ANALYZER_UNIT_MS_TEXT " ms"
#define ANALYZER_UNIT_BASE_DIV 1
#define ANALYZER_LINE_CAP 96
#define ANALYZER_DRAIN_CAP 256
#define ANALYZER_BIT_WIDTH 1
#define ANALYZER_CYCLE_ORIG 0

static uint32_t analyzer_lane_pump(crosstalk_eda_ui_analyzer_ctx_t *ctx, crosstalk_eda_ui_analyzer_lane_t *lane)
{
    crosstalk_eda_logic_probe_sample_t drain[ANALYZER_DRAIN_CAP];
    uint32_t got = 0;
    uint32_t idx = 0;
    uint32_t at = 0;

    if (ctx->probes == 0x0 || lane->live != LDG_TRUTH_TRUE) { return LDG_ERR_NOT_INIT; }

    if (crosstalk_eda_logic_probe_live_is(ctx->probes, lane->probe_handle) != LDG_TRUTH_TRUE) { return LDG_ERR_CLOSED; }

    do
    {
        if (crosstalk_eda_logic_probe_drain(ctx->probes, lane->probe_handle, drain, (uint32_t)ANALYZER_DRAIN_CAP, &got) != LDG_ERR_AOK) { return LDG_ERR_AOK; }

        for (idx = 0; idx < got; idx++)
        {
            if (lane->cunt < (uint32_t)CROSSTALK_EDA_UI_ANALYZER_EDGE_CAP)
            {
                at = (lane->hd + lane->cunt) % (uint32_t)CROSSTALK_EDA_UI_ANALYZER_EDGE_CAP;
                lane->cunt++;
            }
            else
            {
                at = lane->hd;
                lane->hd = (lane->hd + (uint32_t)ANALYZER_STEP) % (uint32_t)CROSSTALK_EDA_UI_ANALYZER_EDGE_CAP;
            }

            lane->edge_at[at] = drain[idx].at;
            lane->edge_val[at] = drain[idx].val;
            lane->last_val = drain[idx].val;
        }
    } while (got == (uint32_t)ANALYZER_DRAIN_CAP);

    return LDG_ERR_AOK;
}

static uint32_t analyzer_lane_newest_get(const crosstalk_eda_ui_analyzer_lane_t *lane, uint64_t *out)
{
    *out = 0;

    if (lane->cunt == 0) { return LDG_ERR_EMPTY; }

    *out = lane->edge_at[(lane->hd + lane->cunt - (uint32_t)ANALYZER_STEP) % (uint32_t)CROSSTALK_EDA_UI_ANALYZER_EDGE_CAP];

    return LDG_ERR_AOK;
}

static void analyzer_unit_get(uint8_t timed, uint64_t span, uint64_t *out_div, const char **out_name)
{
    *out_div = (uint64_t)ANALYZER_UNIT_BASE_DIV;
    *out_name = timed == LDG_TRUTH_TRUE ? ANALYZER_UNIT_PS_TEXT : ANALYZER_UNIT_CYCLE_TEXT;

    if (timed != LDG_TRUTH_TRUE) { return; }

    if (span >= (uint64_t)LDG_PS_PER_MS * (uint64_t)ANALYZER_RULER_UNIT_MIN)
    {
        *out_div = (uint64_t)LDG_PS_PER_MS;
        *out_name = ANALYZER_UNIT_MS_TEXT;
    }
    else if (span >= (uint64_t)LDG_PS_PER_US * (uint64_t)ANALYZER_RULER_UNIT_MIN)
    {
        *out_div = (uint64_t)LDG_PS_PER_US;
        *out_name = ANALYZER_UNIT_US_TEXT;
    }
    else if (span >= (uint64_t)LDG_PS_PER_NS * (uint64_t)ANALYZER_RULER_UNIT_MIN)
    {
        *out_div = (uint64_t)LDG_PS_PER_NS;
        *out_name = ANALYZER_UNIT_NS_TEXT;
    }
}

uint32_t crosstalk_eda_ui_analyzer_init(crosstalk_eda_ui_analyzer_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    memset(ctx, 0x0, sizeof(*ctx));

    ctx->win.scroll_on = LDG_TRUTH_TRUE;
    ctx->win.open = LDG_TRUTH_FALSE;
    ctx->span = (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_DEFAULT;
    ctx->timed = LDG_TRUTH_FALSE;
    ctx->open = LDG_TRUTH_FALSE;
    ctx->ok = LDG_TRUTH_TRUE;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_bind(crosstalk_eda_ui_analyzer_ctx_t *ctx, crosstalk_eda_logic_probe_ctx_t *probes)
{
    if (LDG_UNLIKELY(ctx == 0x0 || probes == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    ctx->probes = probes;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_lane_add(crosstalk_eda_ui_analyzer_ctx_t *ctx, const char *name, uint32_t probe_handle, uint32_t width)
{
    crosstalk_eda_ui_analyzer_lane_t *lane = 0x0;
    uint32_t at = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || name == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    for (at = 0; at < ctx->lane_cunt; at++) { if (strcmp(ctx->lane[at].name, name) == 0) { return LDG_ERR_EXISTS; } }

    if (ctx->lane_cunt >= (uint32_t)CROSSTALK_EDA_UI_ANALYZER_LANE_CAP) { return LDG_ERR_FULL; }

    lane = &ctx->lane[ctx->lane_cunt];
    memset(lane, 0x0, sizeof(*lane));

    if (ldg_str_rbrcpy(lane->name, name, sizeof(lane->name)) != LDG_ERR_AOK) { return LDG_ERR_STR_TRUNC; }

    lane->probe_handle = probe_handle;
    lane->width = width;
    lane->live = LDG_TRUTH_TRUE;
    ctx->lane_cunt++;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_lane_handle_get(const crosstalk_eda_ui_analyzer_ctx_t *ctx, uint32_t lane_idx, uint32_t *out)
{
    if (LDG_UNLIKELY(ctx == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out = UINT32_MAX;

    if (lane_idx >= ctx->lane_cunt) { return LDG_ERR_BOUNDS; }

    *out = ctx->lane[lane_idx].probe_handle;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_lane_cunt_get(const crosstalk_eda_ui_analyzer_ctx_t *ctx, uint32_t *out)
{
    if (LDG_UNLIKELY(ctx == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out = ctx->lane_cunt;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_rst(crosstalk_eda_ui_analyzer_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    memset(&ctx->lane[0], 0x0, sizeof(ctx->lane));
    ctx->lane_cunt = 0;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_span_set(crosstalk_eda_ui_analyzer_ctx_t *ctx, uint64_t span)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->timed == LDG_TRUTH_TRUE) { if (span < (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_TIMED_MIN || span > (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_TIMED_MAX) { return LDG_ERR_RANGE; } }
    else if (span < (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_MIN || span > (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_MAX) { return LDG_ERR_RANGE; }

    ctx->span = span;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_analyzer_now_set(crosstalk_eda_ui_analyzer_ctx_t *ctx, uint64_t now_at, uint8_t timed)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (timed != ctx->timed)
    {
        ctx->timed = timed;
        ctx->span = timed == LDG_TRUTH_TRUE ? (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_TIMED_DEFAULT : (uint64_t)CROSSTALK_EDA_UI_ANALYZER_SPAN_DEFAULT;
    }

    ctx->now = now_at;

    return LDG_ERR_AOK;
}

uint8_t crosstalk_eda_ui_analyzer_timed_is(const crosstalk_eda_ui_analyzer_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return ctx->timed == LDG_TRUTH_TRUE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

uint32_t crosstalk_eda_ui_analyzer_open_set(crosstalk_eda_ui_analyzer_ctx_t *ctx, uint8_t open)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    ctx->open = open;
    ctx->win.open = open;

    return LDG_ERR_AOK;
}

uint8_t crosstalk_eda_ui_analyzer_open_is(const crosstalk_eda_ui_analyzer_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return ctx->win.open != LDG_TRUTH_FALSE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

typedef struct analyzer_lane_geom
{
    uint32_t x_s;
    uint32_t w_s;
    uint32_t row;
    uint32_t sample_col;
} analyzer_lane_geom_t;

static uint32_t analyzer_seg_draw(ldg_term_render_t *render, const crosstalk_eda_ui_analyzer_lane_t *lane, uint32_t rgba, const analyzer_lane_geom_t *geom, uint32_t seg_x, uint32_t at_x, uint64_t seg_val)
{
    uint64_t fmt_len = 0;
    char text[ANALYZER_LINE_CAP] = LDG_ARR_ZERO_INIT;
    uint32_t col_lhs = seg_x / geom->sample_col;
    uint32_t col_rhs = at_x / geom->sample_col;
    uint32_t col = 0;
    uint32_t ret = 0;

    if (seg_x != geom->x_s) { col_lhs = col_lhs + (uint32_t)ANALYZER_STEP; }

    for (col = col_lhs; col < col_rhs; col = col + (uint32_t)ANALYZER_STEP)
    {
        if (lane->width == (uint32_t)ANALYZER_BIT_WIDTH)
        {
            ret = crosstalk_ui_cell_rgba_put(render, col, seg_val != 0 ? geom->row : geom->row + (uint32_t)ANALYZER_LANE_LO_ROW, CROSSTALK_UI_CELL_CH_LEVEL, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
            if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

            continue;
        }

        ret = crosstalk_ui_cell_rgba_put(render, col, geom->row, CROSSTALK_UI_CELL_CH_LEVEL, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
        if (ret == LDG_ERR_AOK) { ret = crosstalk_ui_cell_rgba_put(render, col, geom->row + (uint32_t)ANALYZER_LANE_LO_ROW, CROSSTALK_UI_CELL_CH_LEVEL, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0); }

        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    if (lane->width == (uint32_t)ANALYZER_BIT_WIDTH || col_rhs < col_lhs + (uint32_t)ANALYZER_BUS_LABEL_MIN_CELLS) { return LDG_ERR_AOK; }

    if (ldg_str_fmt(text, (uint64_t)sizeof(text), &fmt_len, ANALYZER_BUS_LABEL_FMT, seg_val) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; }

    return crosstalk_ui_cell_rgba_put(render, col_lhs + (uint32_t)ANALYZER_STEP, geom->row + (uint32_t)ANALYZER_LANE_MID_ROW, text, (uint64_t)sizeof(text), rgba, 0x0);
}

static uint32_t analyzer_change_draw(ldg_term_render_t *render, const crosstalk_eda_ui_analyzer_lane_t *lane, uint32_t rgba, const analyzer_lane_geom_t *geom, uint32_t at_x)
{
    uint32_t col = at_x / geom->sample_col;
    uint32_t ret = 0;

    if (lane->width != (uint32_t)ANALYZER_BIT_WIDTH) { return crosstalk_ui_cell_rgba_put(render, col, geom->row + (uint32_t)ANALYZER_LANE_MID_ROW, CROSSTALK_UI_CELL_CH_CROSS, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0); }

    ret = crosstalk_ui_cell_rgba_put(render, col, geom->row, CROSSTALK_UI_CELL_CH_CORNER, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
    if (ret == LDG_ERR_AOK) { ret = crosstalk_ui_cell_rgba_put(render, col, geom->row + (uint32_t)ANALYZER_LANE_MID_ROW, CROSSTALK_UI_CELL_CH_EDGE, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0); }

    if (ret == LDG_ERR_AOK) { ret = crosstalk_ui_cell_rgba_put(render, col, geom->row + (uint32_t)ANALYZER_LANE_LO_ROW, CROSSTALK_UI_CELL_CH_CORNER, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0); }

    return ret;
}

static uint32_t analyzer_lane_draw(ldg_term_render_t *render, const crosstalk_eda_ui_analyzer_lane_t *lane, uint32_t rgba, const analyzer_lane_geom_t *geom, uint64_t win_lo, uint64_t win_hi)
{
    uint64_t fmt_len = 0;
    char text[ANALYZER_LINE_CAP] = LDG_ARR_ZERO_INIT;
    uint32_t seg_x = 0;
    uint64_t seg_val = 0;
    uint64_t span = win_hi - win_lo;
    uint8_t seg_have = LDG_TRUTH_FALSE;
    uint32_t idx = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(render == 0x0 || lane == 0x0 || geom == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    seg_x = geom->x_s;

    for (idx = 0; span != 0 && geom->sample_col != 0 && idx <= lane->cunt; idx = idx + (uint32_t)ANALYZER_STEP)
    {
        uint64_t at_edge = 0;
        uint64_t at_val = 0;
        uint32_t at_x = 0;
        uint8_t last_pass = idx == lane->cunt ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;

        if (last_pass != LDG_TRUTH_TRUE)
        {
            uint32_t slot = (lane->hd + idx) % (uint32_t)CROSSTALK_EDA_UI_ANALYZER_EDGE_CAP;

            at_edge = lane->edge_at[slot];
            at_val = lane->edge_val[slot];

            if (at_edge > win_hi) { last_pass = LDG_TRUTH_TRUE; }
        }

        if (last_pass == LDG_TRUTH_TRUE)
        {
            at_edge = win_hi;
            at_val = seg_have == LDG_TRUTH_TRUE ? seg_val : lane->last_val;
        }

        if (at_edge < win_lo)
        {
            seg_val = at_val;
            seg_have = LDG_TRUTH_TRUE;
            continue;
        }

        at_x = geom->x_s + (uint32_t)((at_edge - win_lo) * (uint64_t)geom->w_s / span);

        if (seg_have == LDG_TRUTH_TRUE && at_x > seg_x)
        {
            ret = analyzer_seg_draw(render, lane, rgba, geom, seg_x, at_x, seg_val);
            if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
        }

        if (last_pass != LDG_TRUTH_TRUE && seg_have == LDG_TRUTH_TRUE && at_val != seg_val)
        {
            ret = analyzer_change_draw(render, lane, rgba, geom, at_x);
            if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
        }

        if (last_pass == LDG_TRUTH_TRUE) { break; }

        seg_x = at_x;
        seg_val = at_val;
        seg_have = LDG_TRUTH_TRUE;
    }

    if (ldg_str_fmt(text, (uint64_t)sizeof(text), &fmt_len, ANALYZER_LABEL_FMT, lane->name, seg_have == LDG_TRUTH_TRUE ? seg_val : lane->last_val) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; }

    return crosstalk_ui_cell_rgba_put(render, (uint32_t)ANALYZER_ORIG_COL, geom->row + (uint32_t)ANALYZER_LANE_MID_ROW, text, (uint64_t)sizeof(text), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0);
}

static uint32_t analyzer_ruler_draw(const crosstalk_eda_ui_analyzer_ctx_t *ctx, ldg_term_render_t *render, const analyzer_lane_geom_t *geom, uint32_t row, uint32_t col_cunt, uint64_t win_lo, uint64_t span)
{
    uint64_t fmt_len = 0;
    char text[ANALYZER_LINE_CAP] = LDG_ARR_ZERO_INIT;
    const char *unit_name = 0x0;
    uint64_t unit_div = 0;
    uint32_t col = 0;
    uint32_t ret = 0;

    if (span == 0 || geom->w_s == 0) { return LDG_ERR_AOK; }

    analyzer_unit_get(ctx->timed, span, &unit_div, &unit_name);

    for (col = (uint32_t)ANALYZER_LABEL_W; col < col_cunt; col = col + (uint32_t)ANALYZER_RULER_TICK_CELLS)
    {
        uint32_t tick_x = col * geom->sample_col;
        uint64_t tick_at = win_lo + (uint64_t)(tick_x - geom->x_s) * span / (uint64_t)geom->w_s;

        ret = crosstalk_ui_cell_rgba_put(render, col, row, CROSSTALK_UI_CELL_CH_EDGE, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

        if (ldg_str_fmt(text, (uint64_t)sizeof(text), &fmt_len, ANALYZER_RULER_FMT, tick_at / unit_div, unit_name) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; }

        ret = crosstalk_ui_cell_rgba_put(render, col + (uint32_t)ANALYZER_STEP, row, text, (uint64_t)sizeof(text), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    return LDG_ERR_AOK;
}

static uint32_t analyzer_draw_cb(uint64_t win_id, void *user, ldg_term_render_t *render, uint32_t col_cunt, uint32_t row_cunt)
{
    uint64_t fmt_len = 0;
    crosstalk_eda_ui_analyzer_ctx_t *ctx = (crosstalk_eda_ui_analyzer_ctx_t *)user;
    char text[ANALYZER_LINE_CAP] = LDG_ARR_ZERO_INIT;
    const uint32_t lane_rgba[CROSSTALK_EDA_UI_ANALYZER_LANE_CAP] = { CROSSTALK_UI_THEME_LIVE_RGBA, CROSSTALK_UI_THEME_MARK_RGBA, CROSSTALK_UI_THEME_HOT_RGBA, CROSSTALK_UI_THEME_TEXT_RGBA };
    analyzer_lane_geom_t geom = LDG_STRUCT_ZERO_INIT;
    const char *unit_name = 0x0;
    uint64_t unit_div = 0;
    uint64_t win_hi = 0;
    uint64_t win_lo = 0;
    uint64_t edge_hi = 0;
    uint64_t cut = 0;
    uint32_t idx = 0;
    uint32_t ret = 0;
    uint8_t cut_have = LDG_TRUTH_FALSE;

    if (LDG_UNLIKELY(ctx == 0x0 || render == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->ok != LDG_TRUTH_TRUE) { return LDG_ERR_NOT_INIT; }

    if (win_id != (uint64_t)CROSSTALK_EDA_UI_ANALYZER_WINDOW_ID || col_cunt == 0 || row_cunt == 0) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (ctx->lane_cunt == 0) { return crosstalk_ui_cell_rgba_put(render, (uint32_t)ANALYZER_ORIG_COL, (uint32_t)ANALYZER_HDR_ROW, ANALYZER_HINT_TEXT, (uint64_t)sizeof(ANALYZER_HINT_TEXT), (uint32_t)CROSSTALK_UI_THEME_DEAD_RGBA, 0x0); }

    for (idx = 0; idx < ctx->lane_cunt; idx = idx + (uint32_t)ANALYZER_STEP)
    {
        uint64_t newest_before = 0;
        uint64_t newest_after = 0;
        uint32_t had = analyzer_lane_newest_get(&ctx->lane[idx], &newest_before);

        if (analyzer_lane_pump(ctx, &ctx->lane[idx]) != LDG_ERR_AOK) { continue; }

        if (analyzer_lane_newest_get(&ctx->lane[idx], &newest_after) != LDG_ERR_AOK) { continue; }

        if (newest_after > edge_hi) { edge_hi = newest_after; }

        if (had == LDG_ERR_AOK && newest_after == newest_before) { continue; }

        if (cut_have != LDG_TRUTH_TRUE || newest_after < cut)
        {
            cut = newest_after;
            cut_have = LDG_TRUTH_TRUE;
        }
    }

    if (cut_have == LDG_TRUTH_TRUE) { win_hi = cut; }
    else if (ctx->now != 0) { win_hi = ctx->now; }
    else { win_hi = edge_hi; }

    win_lo = win_hi > ctx->span ? win_hi - ctx->span : (uint64_t)ANALYZER_CYCLE_ORIG;

    if (ctx->timed == LDG_TRUTH_TRUE)
    {
        analyzer_unit_get(ctx->timed, ctx->span, &unit_div, &unit_name);

        if (ldg_str_fmt(text, (uint64_t)sizeof(text), &fmt_len, ANALYZER_HDR_TIMED_FMT, ctx->span / unit_div, unit_name, win_hi) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; }
    }
    else if (ldg_str_fmt(text, (uint64_t)sizeof(text), &fmt_len, ANALYZER_HDR_FMT, ctx->span, win_hi) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; }

    ret = crosstalk_ui_cell_rgba_put(render, (uint32_t)ANALYZER_ORIG_COL, (uint32_t)ANALYZER_HDR_ROW, text, (uint64_t)sizeof(text), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ctx->win.content_row_cunt = (uint32_t)ANALYZER_LANE_ROW_FIRST + ctx->lane_cunt * (uint32_t)ANALYZER_LANE_ROW_CUNT + (uint32_t)ANALYZER_RULER_ROW_CUNT;

    if (col_cunt <= (uint32_t)ANALYZER_LABEL_W) { return LDG_ERR_AOK; }

    geom.sample_col = render->sample_col_cunt;
    geom.x_s = (uint32_t)ANALYZER_LABEL_W * geom.sample_col;
    geom.w_s = (col_cunt - (uint32_t)ANALYZER_LABEL_W) * geom.sample_col;

    for (idx = 0; idx < ctx->lane_cunt; idx = idx + (uint32_t)ANALYZER_STEP)
    {
        geom.row = (uint32_t)ANALYZER_LANE_ROW_FIRST + idx * (uint32_t)ANALYZER_LANE_ROW_CUNT;

        ret = analyzer_lane_draw(render, &ctx->lane[idx], lane_rgba[idx], &geom, win_lo, win_hi);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    return analyzer_ruler_draw(ctx, render, &geom, (uint32_t)ANALYZER_LANE_ROW_FIRST + ctx->lane_cunt * (uint32_t)ANALYZER_LANE_ROW_CUNT, col_cunt, win_lo, win_hi - win_lo);
}

uint32_t crosstalk_eda_ui_analyzer_win_reg(crosstalk_eda_ui_analyzer_ctx_t *ctx, crosstalk_ui_window_ctx_t *win_nav, uint32_t *out_slot)
{
    if (LDG_UNLIKELY(ctx == 0x0 || win_nav == 0x0 || out_slot == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return crosstalk_ui_window_reg(win_nav, (uint64_t)CROSSTALK_EDA_UI_ANALYZER_WINDOW_ID, CROSSTALK_EDA_UI_ANALYZER_WINDOW_TITLE, &ctx->win, analyzer_draw_cb, 0x0, ctx, out_slot);
}
