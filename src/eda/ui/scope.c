#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <dangling/core/bits.h>
#include <dangling/core/err.h>
#include <dangling/str/fmt.h>
#include <dangling/core/macros.h>
#include <dangling/str/str.h>
#include <dangling/logging/logging.h>

#include "core/log.h"
#include "eda/clk/clk.h"
#include "eda/ui/scope.h"
#include "ui/cell.h"

#define SCOPE_ORIG_COL 0
#define SCOPE_IDLE_ROW 0
#define SCOPE_PLOT_ORIG 0
#define SCOPE_FADE_FULL 255
#define SCOPE_RGBA_ALPHA_FULL 0xFFU
#define SCOPE_RGBA_RED_SHIFT 24
#define SCOPE_RGBA_GREEN_SHIFT 16
#define SCOPE_RGBA_BLUE_SHIFT 8
#define SCOPE_STATUS_FMT "%.15s.%.7s %s %.2f Vpp modeled; %u64 Hz / %u64 Hz comp; %u64 ns/div; %.2f V/div"
#define SCOPE_STATUS_SIG_FMT "%u64 Hz; %u64 ns/sample; %u64 ns/div; %.2f V/div"
#define SCOPE_STATUS_SIG_TIMED_FMT "%u64 Hz; timed; %u64 ns/div; %.2f V/div"
#define SCOPE_STATUS_MEM_FMT "%.31s: %.3f; "
#define SCOPE_SIG_RGBA CROSSTALK_UI_THEME_MARK_RGBA
#define SCOPE_WAVE_SINE_TEXT "sine"
#define SCOPE_WAVE_SQUARE_TEXT "square"

uint32_t crosstalk_eda_ui_scope_init(crosstalk_eda_ui_scope_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    memset(ctx, 0x0, sizeof(*ctx));

    ctx->win.open = LDG_TRUTH_FALSE;
    ctx->open = LDG_TRUTH_FALSE;
    ctx->div_span = (uint64_t)CROSSTALK_EDA_UI_SCOPE_NS_PER_DIV_DEFAULT;
    ctx->div_level = CROSSTALK_EDA_UI_SCOPE_VOLT_PER_DIV_DEFAULT;
    ctx->amplitude = CROSSTALK_EDA_UI_SCOPE_LOGIC_VOLT;
    ctx->mem_mode = (uint32_t)CROSSTALK_EDA_UI_SCOPE_MODE_YT;
    ctx->xy_x = (uint32_t)UINT32_MAX;
    ctx->xy_y = (uint32_t)UINT32_MAX;
    ctx->ok = LDG_TRUTH_TRUE;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_shutdown(crosstalk_eda_ui_scope_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    memset(ctx, 0x0, sizeof(*ctx));

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_open_set(crosstalk_eda_ui_scope_ctx_t *ctx, uint8_t open)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    ctx->open = open;
    ctx->win.open = open;

    return LDG_ERR_AOK;
}

uint8_t crosstalk_eda_ui_scope_open_is(const crosstalk_eda_ui_scope_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return ctx->win.open != LDG_TRUTH_FALSE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

uint32_t crosstalk_eda_ui_scope_detach(crosstalk_eda_ui_scope_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    ctx->live = LDG_TRUTH_FALSE;
    ctx->hd = 0;
    ctx->cunt = 0;
    ctx->src_freq = CROSSTALK_EDA_UI_SCOPE_HZ_NONE;
    ctx->src = (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_PIN;
    ctx->sig[0] = LDG_STR_TERM;
    ctx->sig_step = 0;
    ctx->sig_at = 0;
    ctx->now = 0;
    ctx->timed = LDG_TRUTH_FALSE;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_sig_attach(crosstalk_eda_ui_scope_ctx_t *ctx, const char *sig, uint64_t step)
{
    uint32_t ret = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || sig == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->ok != LDG_TRUTH_TRUE) { return LDG_ERR_NOT_INIT; }

    if (step == 0) { return CROSSTALK_EDA_UI_SCOPE_ERR_TIMEBASE; }

    ret = ldg_str_rbrcpy(ctx->sig, sig, (uint64_t)sizeof(ctx->sig));
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_STR_TRUNC)) { return ret; }

    ctx->ref[0] = LDG_STR_TERM;
    ctx->pin[0] = LDG_STR_TERM;
    ctx->src = (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG;
    ctx->sig_step = step;
    ctx->sig_at = 0;
    ctx->src_freq = (uint64_t)LDG_NS_PER_SEC / step;
    ctx->hd = 0;
    ctx->cunt = 0;
    ctx->last_stamp = 0;
    ctx->now = 0;
    ctx->div_span = step * (uint64_t)CROSSTALK_EDA_UI_SCOPE_PERIOD_SAMPLES;
    ctx->live = LDG_TRUTH_TRUE;

    ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_INFO, "scope: signal attached; sig: %.63s; step: %u64 ns; ns/div: %u64", sig, step, ctx->div_span);

    return LDG_ERR_AOK;
}

static uint64_t scope_at_time_get(uint8_t at_timed, uint64_t at, uint64_t clk_period)
{
    if (at_timed == LDG_TRUTH_TRUE) { return at / (uint64_t)LDG_PS_PER_NS; }

    return at / (uint64_t)LDG_PS_PER_NS * clk_period + at % (uint64_t)LDG_PS_PER_NS * clk_period / (uint64_t)LDG_PS_PER_NS;
}

static double scope_level_get(uint64_t val, uint32_t width)
{
    double full = 0.0;

    if (width == 0) { return 0.0; }

    if (width >= (uint32_t)(sizeof(uint64_t) * LDG_BYTE_BITS)) { full = (double)UINT64_MAX; }
    else { full = ldexp((double)CROSSTALK_EDA_UI_SCOPE_FRAC_MAX, (int32_t)width) - CROSSTALK_EDA_UI_SCOPE_FRAC_MAX; }

    return (double)val / full * CROSSTALK_EDA_UI_SCOPE_LOGIC_VOLT;
}

uint32_t crosstalk_eda_ui_scope_probe_pump(crosstalk_eda_ui_scope_ctx_t *ctx, crosstalk_eda_logic_probe_ctx_t *probes, uint32_t handle, uint64_t clk_period, uint64_t now_at)
{
    crosstalk_eda_logic_probe_sample_t drain[CROSSTALK_EDA_UI_SCOPE_DRAIN_CAP];
    const crosstalk_eda_logic_probe_t *probe = 0x0;
    uint32_t got = 0;
    uint32_t idx = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || probes == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->live != LDG_TRUTH_TRUE || ctx->src != (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG) { return LDG_ERR_AOK; }

    if (crosstalk_eda_logic_probe_live_is(probes, handle) != LDG_TRUTH_TRUE) { return LDG_ERR_CLOSED; }

    probe = &probes->probe[handle];

    do
    {
        ret = crosstalk_eda_logic_probe_drain(probes, handle, drain, (uint32_t)CROSSTALK_EDA_UI_SCOPE_DRAIN_CAP, &got);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

        for (idx = 0; idx < got; idx++)
        {
            uint32_t slot = (ctx->hd + ctx->cunt) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP;
            uint64_t stamp = scope_at_time_get(probe->at_timed, drain[idx].at, clk_period);

            ctx->sample[slot].stamp = stamp;
            ctx->sample[slot].level = scope_level_get(drain[idx].val, probe->width);

            if (ctx->cunt < (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP) { ctx->cunt = ctx->cunt + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP; }
            else { ctx->hd = (ctx->hd + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP; }

            ctx->last_stamp = stamp;
        }
    } while (got == (uint32_t)CROSSTALK_EDA_UI_SCOPE_DRAIN_CAP);

    ctx->now = scope_at_time_get(probe->at_timed, now_at, clk_period);
    if (ctx->now < ctx->last_stamp) { ctx->now = ctx->last_stamp; }

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_timebase_step(crosstalk_eda_ui_scope_ctx_t *ctx, int32_t dir)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (dir > 0 && ctx->div_span < (uint64_t)CROSSTALK_EDA_UI_SCOPE_NS_PER_DIV_MAX) { ctx->div_span = ctx->div_span * (uint64_t)CROSSTALK_EDA_UI_SCOPE_TIMEBASE_STEP; }

    if (dir < 0 && ctx->div_span > (uint64_t)CROSSTALK_EDA_UI_SCOPE_NS_PER_DIV_MIN) { ctx->div_span = ctx->div_span / (uint64_t)CROSSTALK_EDA_UI_SCOPE_TIMEBASE_STEP; }

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_capture(crosstalk_eda_ui_scope_ctx_t *ctx, uint64_t stamp)
{
    uint64_t period = 0;
    uint64_t step = 0;
    uint64_t at_stamp = 0;

    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->live != LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    if (ctx->src == (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG) { return LDG_ERR_AOK; }

    if (ctx->src_freq == 0) { return CROSSTALK_EDA_UI_SCOPE_ERR_NO_SIG; }

    if (stamp <= ctx->last_stamp) { return LDG_ERR_AOK; }

    period = (uint64_t)LDG_NS_PER_SEC / ctx->src_freq;
    if (period == 0) { period = (uint64_t)CROSSTALK_EDA_UI_SCOPE_EDGE_MIN; }

    step = period / (uint64_t)CROSSTALK_EDA_UI_SCOPE_PERIOD_SAMPLES;
    if (step == 0) { step = (uint64_t)CROSSTALK_EDA_UI_SCOPE_STEP; }

    if (ctx->last_stamp == 0)
    {
        uint64_t back = (uint64_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP * step;

        ctx->last_stamp = stamp > back ? stamp - back : (uint64_t)CROSSTALK_EDA_UI_SCOPE_TIME_ORIG;
    }

    for (at_stamp = ctx->last_stamp + step; at_stamp <= stamp; at_stamp = at_stamp + step)
    {
        uint32_t slot = (ctx->hd + ctx->cunt) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP;
        uint64_t in_period = at_stamp % period;
        double turn = (double)in_period / (double)period;

        ctx->sample[slot].stamp = at_stamp;

        if (ctx->wave == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WAVE_SINE) { ctx->sample[slot].level = ctx->amplitude * CROSSTALK_EDA_UI_SCOPE_MID * (CROSSTALK_EDA_UI_SCOPE_FRAC_MAX + sin(CROSSTALK_EDA_UI_SCOPE_TAU * turn)); }
        else { ctx->sample[slot].level = turn < CROSSTALK_EDA_UI_SCOPE_MID ? ctx->amplitude : 0.0; }

        if (ctx->cunt < (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP) { ctx->cunt = ctx->cunt + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP; }
        else { ctx->hd = (ctx->hd + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP; }

        ctx->last_stamp = at_stamp;
    }

    ctx->last_stamp = stamp;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_freq_measure(const crosstalk_eda_ui_scope_ctx_t *ctx, uint64_t *out)
{
    uint64_t first_stamp = 0;
    uint64_t last_stamp = 0;
    double mid = 0.0;
    uint32_t edges = 0;
    uint32_t idx = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out = CROSSTALK_EDA_UI_SCOPE_HZ_NONE;

    mid = ctx->amplitude * CROSSTALK_EDA_UI_SCOPE_MID;

    if (ctx->cunt < (uint32_t)CROSSTALK_EDA_UI_SCOPE_EDGE_MIN) { return LDG_ERR_EMPTY; }

    for (idx = CROSSTALK_EDA_UI_SCOPE_STEP; idx < ctx->cunt; idx++)
    {
        uint32_t prev = (ctx->hd + idx - (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP;
        uint32_t curr = (ctx->hd + idx) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP;

        if (ctx->sample[prev].level >= mid) { continue; }

        if (ctx->sample[curr].level < mid) { continue; }

        if (edges == 0) { first_stamp = ctx->sample[curr].stamp; }

        last_stamp = ctx->sample[curr].stamp;
        edges = edges + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP;
    }

    if (edges < (uint32_t)CROSSTALK_EDA_UI_SCOPE_EDGE_MIN || last_stamp <= first_stamp) { return LDG_ERR_EMPTY; }

    *out = (uint64_t)(edges - (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP) * (uint64_t)LDG_NS_PER_SEC / (last_stamp - first_stamp);

    return LDG_ERR_AOK;
}

uint8_t crosstalk_eda_ui_scope_mem_live_is(const crosstalk_eda_ui_scope_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return ctx->mem_cunt != 0 ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

uint32_t crosstalk_eda_ui_scope_mem_clear(crosstalk_eda_ui_scope_ctx_t *ctx)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    memset(&ctx->mem_trace[0], 0x0, sizeof(ctx->mem_trace));

    ctx->mem_cunt = 0;
    ctx->mem_mode = (uint32_t)CROSSTALK_EDA_UI_SCOPE_MODE_YT;
    ctx->xy_x = (uint32_t)UINT32_MAX;
    ctx->xy_y = (uint32_t)UINT32_MAX;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_mem_attach(crosstalk_eda_ui_scope_ctx_t *ctx, uint64_t addr, uint32_t width, uint8_t fixed, const char *label, uint32_t *out_idx)
{
    crosstalk_eda_ui_scope_mem_trace_t *trace = 0x0;

    if (LDG_UNLIKELY(ctx == 0x0 || label == 0x0 || out_idx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_idx = (uint32_t)UINT32_MAX;

    if (width > (uint32_t)CROSSTALK_EDA_UI_SCOPE_WIDTH_INT32) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (ctx->mem_cunt >= (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_TRACE_MAX) { return LDG_ERR_FULL; }

    trace = &ctx->mem_trace[ctx->mem_cunt];

    memset(trace, 0x0, sizeof(*trace));

    trace->addr = addr;
    trace->width = width;
    trace->fixed = fixed != LDG_TRUTH_FALSE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
    trace->live = LDG_TRUTH_TRUE;

    if (ldg_str_rbrcpy(trace->label, label, (uint64_t)sizeof(trace->label)) == LDG_ERR_STR_TRUNC) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "scope trace label truncated"); }

    *out_idx = ctx->mem_cunt;
    ctx->mem_cunt = ctx->mem_cunt + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_eda_ui_scope_xy_set(crosstalk_eda_ui_scope_ctx_t *ctx, uint32_t trace_x, uint32_t trace_y)
{
    if (LDG_UNLIKELY(ctx == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (trace_x == (uint32_t)UINT32_MAX || trace_y == (uint32_t)UINT32_MAX)
    {
        ctx->mem_mode = (uint32_t)CROSSTALK_EDA_UI_SCOPE_MODE_YT;

        return LDG_ERR_AOK;
    }

    if (trace_x >= ctx->mem_cunt || trace_y >= ctx->mem_cunt) { return CROSSTALK_EDA_UI_SCOPE_ERR_TRACE; }

    ctx->xy_x = trace_x;
    ctx->xy_y = trace_y;
    ctx->mem_mode = (uint32_t)CROSSTALK_EDA_UI_SCOPE_MODE_XY;

    return LDG_ERR_AOK;
}

static double scope_mem_val_get(const uint64_t *byte, uint32_t width, uint8_t fixed)
{
    uint32_t raw = 0;
    double val = 0.0;

    raw = (uint32_t)((byte[0] & (uint64_t)LDG_BYTE_MASK) | ((byte[1] & (uint64_t)LDG_BYTE_MASK) << (uint64_t)LDG_BYTE_BITS) | ((byte[2] & (uint64_t)LDG_BYTE_MASK) << ((uint64_t)LDG_BYTE_BITS * 0x2)) | ((byte[3] & (uint64_t)LDG_BYTE_MASK) << ((uint64_t)LDG_BYTE_BITS * 0x3)));

    if (width == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WIDTH_UINT8) { val = (double)(raw & (uint32_t)LDG_BYTE_MASK); }
    else if (width == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WIDTH_UINT16) { val = (double)(raw & (uint32_t)UINT16_MAX); }
    else if (width == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WIDTH_INT8) { val = (double)(int8_t)(raw & (uint32_t)LDG_BYTE_MASK); }
    else if (width == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WIDTH_INT16) { val = (double)(int16_t)(raw & (uint32_t)UINT16_MAX); }
    else if (width == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WIDTH_INT32) { val = (double)(int32_t)raw; }
    else { val = (double)raw; }

    if (fixed == LDG_TRUTH_TRUE) { return val / CROSSTALK_EDA_UI_SCOPE_FIXED_SCALE; }

    return val;
}

uint32_t crosstalk_eda_ui_scope_mem_capture(crosstalk_eda_ui_scope_ctx_t *ctx, const crosstalk_eda_ic_fpga_ctx_t *fpga, uint32_t slot_idx, const char *sig)
{
    uint32_t at = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || fpga == 0x0 || sig == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    for (at = 0; at < ctx->mem_cunt; at = at + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        crosstalk_eda_ui_scope_mem_trace_t *trace = &ctx->mem_trace[at];
        uint64_t byte[CROSSTALK_EDA_UI_SCOPE_MEM_WORD_BYTES] = LDG_ARR_ZERO_INIT;
        uint32_t got = 0;
        uint32_t slot = 0;

        if (trace->live != LDG_TRUTH_TRUE) { continue; }

        if (crosstalk_eda_ic_fpga_mem_byte_rd(fpga, slot_idx, sig, trace->addr, byte, (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_WORD_BYTES, &got) != LDG_ERR_AOK) { continue; }

        if (got < (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_WORD_BYTES) { continue; }

        trace->last = scope_mem_val_get(byte, trace->width, trace->fixed);

        slot = (trace->hd + trace->cunt) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP;
        trace->val[slot] = trace->last;

        if (trace->cunt < (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP) { trace->cunt = trace->cunt + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP; }
        else { trace->hd = (trace->hd + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP; }
    }

    return LDG_ERR_AOK;
}

static uint32_t scope_mem_range_get(crosstalk_eda_ui_scope_mem_trace_t *trace)
{
    uint32_t at = 0;

    if (LDG_UNLIKELY(trace == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (trace->cunt == 0) { return LDG_ERR_EMPTY; }

    trace->lo = trace->val[trace->hd];
    trace->hi = trace->lo;

    for (at = 0; at < trace->cunt; at = at + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        double val = trace->val[(trace->hd + at) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP];

        if (val < trace->lo) { trace->lo = val; }

        if (val > trace->hi) { trace->hi = val; }
    }

    if (trace->hi - trace->lo < CROSSTALK_EDA_UI_SCOPE_RANGE_FLAT)
    {
        trace->lo = trace->lo - CROSSTALK_EDA_UI_SCOPE_RANGE_FLAT;
        trace->hi = trace->hi + CROSSTALK_EDA_UI_SCOPE_RANGE_FLAT;
    }

    return LDG_ERR_AOK;
}

static uint32_t scope_trace_col_get(uint32_t idx)
{
    if (idx == 0) { return (uint32_t)CROSSTALK_UI_THEME_LIVE_RGBA; }

    if (idx == 1) { return (uint32_t)CROSSTALK_EDA_UI_SCOPE_TRACE_B_COL; }

    if (idx == 0x2) { return (uint32_t)CROSSTALK_UI_THEME_FOCUS_RGBA; }

    return (uint32_t)CROSSTALK_UI_THEME_ACCENT_RGBA;
}

static uint32_t scope_step_draw(ldg_term_render_t *render, double prev_x, double prev_y, double at_x, double at_y, uint32_t rgba)
{
    uint32_t col_lhs = 0;
    uint32_t col_rhs = 0;
    uint32_t row_from = 0;
    uint32_t row_to = 0;
    uint32_t row_lo = 0;
    uint32_t row_hi = 0;
    uint32_t col = 0;
    uint32_t row = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(render == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (render->sample_col_cunt == 0 || render->sample_row_cunt == 0) { return LDG_ERR_AOK; }

    col_lhs = (uint32_t)prev_x / render->sample_col_cunt;
    col_rhs = (uint32_t)at_x / render->sample_col_cunt;
    row_from = (uint32_t)prev_y / render->sample_row_cunt;
    row_to = (uint32_t)at_y / render->sample_row_cunt;

    for (col = col_lhs + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP; col < col_rhs; col = col + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        ret = crosstalk_ui_cell_rgba_put(render, col, row_from, CROSSTALK_UI_CELL_CH_LEVEL, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    if (row_to == row_from)
    {
        if (col_rhs == col_lhs) { return LDG_ERR_AOK; }

        return crosstalk_ui_cell_rgba_put(render, col_rhs, row_from, CROSSTALK_UI_CELL_CH_LEVEL, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
    }

    row_lo = row_from < row_to ? row_from : row_to;
    row_hi = row_from < row_to ? row_to : row_from;

    for (row = row_lo + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP; row < row_hi; row = row + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        ret = crosstalk_ui_cell_rgba_put(render, col_rhs, row, CROSSTALK_UI_CELL_CH_EDGE, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    ret = crosstalk_ui_cell_rgba_put(render, col_rhs, row_from, CROSSTALK_UI_CELL_CH_CORNER, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    return crosstalk_ui_cell_rgba_put(render, col_rhs, row_to, CROSSTALK_UI_CELL_CH_CORNER, (uint64_t)CROSSTALK_UI_CELL_CH_CAP, rgba, 0x0);
}

static uint32_t scope_fade_rgba_get(uint32_t rgba, double fade)
{
    uint32_t level = (uint32_t)fade;
    uint32_t red = (rgba >> (uint32_t)SCOPE_RGBA_RED_SHIFT) & (uint32_t)LDG_BYTE_MASK;
    uint32_t green = (rgba >> (uint32_t)SCOPE_RGBA_GREEN_SHIFT) & (uint32_t)LDG_BYTE_MASK;
    uint32_t blue = (rgba >> (uint32_t)SCOPE_RGBA_BLUE_SHIFT) & (uint32_t)LDG_BYTE_MASK;

    if (level > (uint32_t)SCOPE_FADE_FULL) { level = (uint32_t)SCOPE_FADE_FULL; }

    red = red * level / (uint32_t)SCOPE_FADE_FULL;
    green = green * level / (uint32_t)SCOPE_FADE_FULL;
    blue = blue * level / (uint32_t)SCOPE_FADE_FULL;

    return (red << (uint32_t)SCOPE_RGBA_RED_SHIFT) | (green << (uint32_t)SCOPE_RGBA_GREEN_SHIFT) | (blue << (uint32_t)SCOPE_RGBA_BLUE_SHIFT) | (uint32_t)SCOPE_RGBA_ALPHA_FULL;
}

static uint32_t scope_mem_yt_draw(crosstalk_eda_ui_scope_ctx_t *ctx, ldg_term_render_t *render, double grid_w, double grid_h)
{
    uint32_t at = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || render == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    for (at = 0; at < ctx->mem_cunt; at = at + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        crosstalk_eda_ui_scope_mem_trace_t *trace = &ctx->mem_trace[at];
        uint32_t rgba = scope_trace_col_get(at);
        double prev_x = 0.0;
        double prev_y = 0.0;
        uint8_t have_prev = LDG_TRUTH_FALSE;
        uint32_t idx = 0;

        if (trace->live != LDG_TRUTH_TRUE || scope_mem_range_get(trace) != LDG_ERR_AOK) { continue; }

        for (idx = 0; idx < trace->cunt; idx = idx + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
        {
            double val = trace->val[(trace->hd + idx) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP];
            double at_x = grid_w * (double)idx / (double)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP;
            double at_y = grid_h - grid_h * (val - trace->lo) / (trace->hi - trace->lo);

            if (have_prev == LDG_TRUTH_TRUE)
            {
                ret = scope_step_draw(render, prev_x, prev_y, at_x, at_y, rgba);
                if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
            }

            prev_x = at_x;
            prev_y = at_y;
            have_prev = LDG_TRUTH_TRUE;
        }
    }

    return LDG_ERR_AOK;
}

static uint32_t scope_mem_xy_draw(crosstalk_eda_ui_scope_ctx_t *ctx, ldg_term_render_t *render, double grid_w, double grid_h)
{
    crosstalk_eda_ui_scope_mem_trace_t *trace_x = 0x0;
    crosstalk_eda_ui_scope_mem_trace_t *trace_y = 0x0;
    uint32_t span = 0;
    uint32_t idx = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(ctx == 0x0 || render == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->xy_x >= ctx->mem_cunt || ctx->xy_y >= ctx->mem_cunt) { return CROSSTALK_EDA_UI_SCOPE_ERR_TRACE; }

    trace_x = &ctx->mem_trace[ctx->xy_x];
    trace_y = &ctx->mem_trace[ctx->xy_y];

    if (scope_mem_range_get(trace_x) != LDG_ERR_AOK || scope_mem_range_get(trace_y) != LDG_ERR_AOK) { return LDG_ERR_EMPTY; }

    span = trace_x->cunt < trace_y->cunt ? trace_x->cunt : trace_y->cunt;

    for (idx = 0; idx < span; idx = idx + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        double val_x = trace_x->val[(trace_x->hd + idx) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP];
        double val_y = trace_y->val[(trace_y->hd + idx) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_MEM_SAMPLE_CAP];
        double at_x = grid_w * (val_x - trace_x->lo) / (trace_x->hi - trace_x->lo);
        double at_y = grid_h - grid_h * (val_y - trace_y->lo) / (trace_y->hi - trace_y->lo);
        double fade = CROSSTALK_EDA_UI_SCOPE_XY_FADE_MIN + (CROSSTALK_EDA_UI_SCOPE_XY_FADE_MAX - CROSSTALK_EDA_UI_SCOPE_XY_FADE_MIN) * (double)idx / (double)span;

        ret = crosstalk_ui_cell_dot_draw(render, (uint32_t)at_x, (uint32_t)at_y, scope_fade_rgba_get(scope_trace_col_get(ctx->xy_y), fade));
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    return LDG_ERR_AOK;
}

static uint32_t scope_grid_draw(ldg_term_render_t *render, uint32_t divs_x, uint32_t divs_y)
{
    uint32_t grid_w = divs_x * (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;
    uint32_t grid_h = divs_y * (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;
    uint32_t idx = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(render == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    for (idx = 0; idx <= divs_x; idx = idx + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        uint32_t grid_x = idx * (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;

        ret = crosstalk_ui_cell_line_draw(render, grid_x, (uint32_t)SCOPE_PLOT_ORIG, grid_x, grid_h, (uint32_t)CROSSTALK_UI_THEME_GRID_RGBA);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    for (idx = 0; idx <= divs_y; idx = idx + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        uint32_t grid_y = idx * (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;

        ret = crosstalk_ui_cell_line_draw(render, (uint32_t)SCOPE_PLOT_ORIG, grid_y, grid_w, grid_y, (uint32_t)CROSSTALK_UI_THEME_GRID_RGBA);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
    }

    return LDG_ERR_AOK;
}

static uint32_t scope_draw_cb(uint64_t win_id, void *user, ldg_term_render_t *render, uint32_t col_cunt, uint32_t row_cunt)
{
    uint64_t fmt_len = 0;
    crosstalk_eda_ui_scope_ctx_t *ctx = (crosstalk_eda_ui_scope_ctx_t *)user;
    char status[CROSSTALK_EDA_UI_SCOPE_STATUS_CAP] = LDG_ARR_ZERO_INIT;
    uint64_t meas_freq = 0;
    uint64_t win_lo = 0;
    uint64_t win_hi = 0;
    double grid_w = 0.0;
    double grid_h = 0.0;
    double mid_y = 0.0;
    double prev_x = 0.0;
    double prev_y = 0.0;
    uint64_t win_span = 0;
    uint32_t plot_row_cunt = 0;
    uint32_t divs_x = 0;
    uint32_t divs_y = 0;
    uint32_t idx = 0;
    uint32_t ret = 0;
    uint8_t have_prev = LDG_TRUTH_FALSE;

    if (LDG_UNLIKELY(ctx == 0x0 || render == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (ctx->ok != LDG_TRUTH_TRUE) { return LDG_ERR_NOT_INIT; }

    if (win_id != (uint64_t)CROSSTALK_EDA_UI_SCOPE_WINDOW_ID) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (col_cunt == 0 || row_cunt <= (uint32_t)CROSSTALK_EDA_UI_SCOPE_STATUS_ROW_CUNT) { return LDG_ERR_AOK; }

    if (ctx->live != LDG_TRUTH_TRUE && crosstalk_eda_ui_scope_mem_live_is(ctx) != LDG_TRUTH_TRUE) { return crosstalk_ui_cell_rgba_put(render, (uint32_t)SCOPE_ORIG_COL, (uint32_t)SCOPE_IDLE_ROW, CROSSTALK_EDA_UI_SCOPE_IDLE_TEXT, (uint64_t)sizeof(CROSSTALK_EDA_UI_SCOPE_IDLE_TEXT), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0); }

    plot_row_cunt = row_cunt - (uint32_t)CROSSTALK_EDA_UI_SCOPE_STATUS_ROW_CUNT;
    divs_x = col_cunt * render->sample_col_cunt / (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;
    divs_y = plot_row_cunt * render->sample_row_cunt / (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;

    if (divs_x < (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_MIN || divs_y < (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_MIN) { return LDG_ERR_AOK; }

    grid_w = (double)(divs_x * (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES);
    grid_h = (double)(divs_y * (uint32_t)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES);
    mid_y = grid_h * CROSSTALK_EDA_UI_SCOPE_MID;

    ret = scope_grid_draw(render, divs_x, divs_y);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (crosstalk_eda_ui_scope_mem_live_is(ctx) == LDG_TRUTH_TRUE)
    {
        uint32_t trace_at = 0;
        uint32_t pos = 0;

        if (ctx->mem_mode == (uint32_t)CROSSTALK_EDA_UI_SCOPE_MODE_XY) { ret = scope_mem_xy_draw(ctx, render, grid_w, grid_h); }
        else { ret = scope_mem_yt_draw(ctx, render, grid_w, grid_h); }

        if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_EMPTY && ret != (uint32_t)CROSSTALK_EDA_UI_SCOPE_ERR_TRACE)) { return ret; }

        for (trace_at = 0; trace_at < ctx->mem_cunt && pos + LDG_STR_TERM_SIZE < (uint32_t)sizeof(status); trace_at = trace_at + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
        {
            int32_t put = ldg_str_fmt(&status[pos], (uint64_t)(sizeof(status) - pos), &fmt_len, SCOPE_STATUS_MEM_FMT, ctx->mem_trace[trace_at].label, ctx->mem_trace[trace_at].last) == LDG_ERR_AOK ? (int32_t)fmt_len : -1;

            if (put < 0) { break; }

            pos = pos + (uint32_t)put;
        }

        return crosstalk_ui_cell_rgba_put(render, (uint32_t)SCOPE_ORIG_COL, plot_row_cunt, status, (uint64_t)sizeof(status), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0);
    }

    if (ctx->cunt == 0) { return crosstalk_ui_cell_rgba_put(render, (uint32_t)SCOPE_ORIG_COL, (uint32_t)SCOPE_IDLE_ROW, CROSSTALK_EDA_UI_SCOPE_DEAD_TEXT, (uint64_t)sizeof(CROSSTALK_EDA_UI_SCOPE_DEAD_TEXT), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0); }

    win_span = (uint64_t)divs_x * ctx->div_span;

    win_hi = ctx->sample[(ctx->hd + ctx->cunt - (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP].stamp;
    if (ctx->src == (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG && ctx->now > win_hi) { win_hi = ctx->now; }

    win_lo = win_hi > win_span ? win_hi - win_span : (uint64_t)CROSSTALK_EDA_UI_SCOPE_TIME_ORIG;

    for (idx = 0; idx < ctx->cunt; idx = idx + (uint32_t)CROSSTALK_EDA_UI_SCOPE_STEP)
    {
        uint32_t slot = (ctx->hd + idx) % (uint32_t)CROSSTALK_EDA_UI_SCOPE_SAMPLE_CAP;
        uint64_t at_stamp = ctx->sample[slot].stamp;
        double at_x = (double)SCOPE_PLOT_ORIG;
        double at_y = 0.0;

        if (win_hi <= win_lo) { break; }

        if (at_stamp >= win_lo) { at_x = (double)(at_stamp - win_lo) / (double)ctx->div_span * (double)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES; }

        if (at_x > grid_w) { break; }

        at_y = mid_y - (ctx->sample[slot].level - ctx->amplitude * CROSSTALK_EDA_UI_SCOPE_MID) / ctx->div_level * (double)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;

        if (at_y < (double)SCOPE_PLOT_ORIG) { at_y = (double)SCOPE_PLOT_ORIG; }

        if (at_y >= grid_h) { at_y = grid_h - (double)CROSSTALK_EDA_UI_SCOPE_STEP; }

        if (have_prev == LDG_TRUTH_TRUE && at_stamp >= win_lo)
        {
            ret = scope_step_draw(render, prev_x, prev_y, at_x, at_y, (uint32_t)SCOPE_SIG_RGBA);
            if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
        }

        prev_x = at_x;
        prev_y = at_y;
        have_prev = LDG_TRUTH_TRUE;
    }

    if (have_prev == LDG_TRUTH_TRUE && ctx->src == (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG)
    {
        double end_x = (double)(win_hi - win_lo) / (double)ctx->div_span * (double)CROSSTALK_EDA_UI_SCOPE_DIV_SAMPLES;

        if (end_x > grid_w) { end_x = grid_w; }

        if (end_x > prev_x)
        {
            ret = scope_step_draw(render, prev_x, prev_y, end_x, prev_y, (uint32_t)SCOPE_SIG_RGBA);
            if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
        }
    }

    if (crosstalk_eda_ui_scope_freq_measure(ctx, &meas_freq) != LDG_ERR_AOK) { meas_freq = CROSSTALK_EDA_UI_SCOPE_HZ_NONE; }

    if (ctx->src == (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG && ctx->timed == LDG_TRUTH_TRUE) { if (ldg_str_fmt(status, (uint64_t)sizeof(status), &fmt_len, SCOPE_STATUS_SIG_TIMED_FMT, meas_freq, ctx->div_span, ctx->div_level) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; } }
    else if (ctx->src == (uint32_t)CROSSTALK_EDA_UI_SCOPE_SRC_SIG) { if (ldg_str_fmt(status, (uint64_t)sizeof(status), &fmt_len, SCOPE_STATUS_SIG_FMT, meas_freq, ctx->sig_step, ctx->div_span, ctx->div_level) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; } }
    else if (ldg_str_fmt(status, (uint64_t)sizeof(status), &fmt_len, SCOPE_STATUS_FMT, ctx->ref, ctx->pin, ctx->wave == (uint32_t)CROSSTALK_EDA_UI_SCOPE_WAVE_SINE ? SCOPE_WAVE_SINE_TEXT : SCOPE_WAVE_SQUARE_TEXT, ctx->amplitude, meas_freq, ctx->src_freq, ctx->div_span, ctx->div_level) != LDG_ERR_AOK) { return LDG_ERR_STR_FMT; }

    return crosstalk_ui_cell_rgba_put(render, (uint32_t)SCOPE_ORIG_COL, plot_row_cunt, status, (uint64_t)sizeof(status), (uint32_t)CROSSTALK_UI_THEME_DIM_RGBA, 0x0);
}

uint32_t crosstalk_eda_ui_scope_win_reg(crosstalk_eda_ui_scope_ctx_t *ctx, crosstalk_ui_window_ctx_t *win_nav, uint32_t *out_slot)
{
    if (LDG_UNLIKELY(ctx == 0x0 || win_nav == 0x0 || out_slot == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return crosstalk_ui_window_reg(win_nav, (uint64_t)CROSSTALK_EDA_UI_SCOPE_WINDOW_ID, CROSSTALK_EDA_UI_SCOPE_WINDOW_TITLE, &ctx->win, scope_draw_cb, 0x0, ctx, out_slot);
}
