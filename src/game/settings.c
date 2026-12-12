#include "game/settings.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include <dangling/core/err.h>
#include <dangling/str/fmt.h>
#include <dangling/core/macros.h>
#include <dangling/str/str.h>

#define SETTINGS_DOUBLE_CUNT 38
#define SETTINGS_RESERVED_VOL_LEN (2U * sizeof(double))
#define SETTINGS_UINT32_CUNT 8
#define SETTINGS_FX_TOGGLE_CUNT 11
#define SETTINGS_RESERVED_VOICE_LEN 5
#define SETTINGS_TOGGLE_CUNT 22
#define SETTINGS_KEYBIND_CUNT CROSSTALK_GAME_KEYBIND_CUNT
#define SETTINGS_WHITELIST_LEN (CROSSTALK_GAME_SETTINGS_WHITELIST_CAP * CROSSTALK_GAME_SETTINGS_WHITELIST_NAME_CAP)
#define SETTINGS_RESERVED_ASK_LEN 1
#define SETTINGS_RESERVED_BIND_LEN sizeof(uint32_t)
#define SETTINGS_XOXO_SRC_STEAM 1U
#define SETTINGS_XOXO_ID_LEN (CROSSTALK_GAME_SETTINGS_XOXO_CAP * 8)
#define SETTINGS_XOXO_SRC_LEN CROSSTALK_GAME_SETTINGS_XOXO_CAP
#define SETTINGS_BLOB_LEN (SETTINGS_DOUBLE_CUNT * 8 + SETTINGS_RESERVED_VOL_LEN + SETTINGS_UINT32_CUNT * 4 + SETTINGS_TOGGLE_CUNT + SETTINGS_KEYBIND_CUNT * 4 + SETTINGS_RESERVED_BIND_LEN + SETTINGS_WHITELIST_LEN + SETTINGS_RESERVED_ASK_LEN + SETTINGS_XOXO_ID_LEN + SETTINGS_XOXO_SRC_LEN)
#define SETTINGS_KEYBIND_CTRL_FIRST 0x01U
#define SETTINGS_KEYBIND_CTRL_LAST 0x1AU
#define SETTINGS_KEYBIND_CTRL_BASE 'a'
#define SETTINGS_KEYBIND_SHIFTED "~!@#$%^&*()_+{}|:\"<>?"
#define SETTINGS_KEYBIND_UNSHIFTED "`1234567890-=[]\\;',./"
#define SETTINGS_KEYBIND_SET_NONE 0x0U
#define SETTINGS_KEYBIND_SET_ARROWS 0x1U
#define SETTINGS_KEYBIND_SET_DIGITS 0x2U
#define SETTINGS_KEYBIND_SET_HJKL 0x4U
#define SETTINGS_KEYBIND_LHS_CODE 'h'
#define SETTINGS_KEYBIND_DOWN_CODE 'j'
#define SETTINGS_KEYBIND_UP_CODE 'k'
#define SETTINGS_KEYBIND_RHS_CODE 'l'
#define SETTINGS_KEYBIND_CMDLINE_CODE ';'
#define SETTINGS_KEYBIND_HUB_CODE 'h'
#define SETTINGS_KEYBIND_MUSIC_PREV_CODE ','
#define SETTINGS_KEYBIND_MUSIC_NEXT_CODE '.'
#define SETTINGS_KEYBIND_MUSIC_TOGGLE_CODE '/'
#define SETTINGS_KEYBIND_SHOT_CODE 'p'
#define SETTINGS_KEYBIND_SAVE_CODE 's'
#define SETTINGS_KEYBIND_OPEN_CODE 'o'
#define SETTINGS_KEYBIND_FKEY_FIRST_NUM 1U
#define SETTINGS_KEYBIND_KEY_TEXT_CAP 16
#define SETTINGS_QUANT_SCALE 10000.0
#define LAST_STATE_DOUBLE_CUNT 20
#define LAST_STATE_BLOB_LEN (LAST_STATE_DOUBLE_CUNT * 8)

static void buff_wr(uint8_t *out, uint32_t *offset, const void *src, uint32_t len)
{
    memcpy(out + *offset, src, len);
    *offset = *offset + len;
}

static void buff_rd(const uint8_t *buff, uint32_t *offset, void *dst, uint32_t len)
{
    memcpy(dst, buff + *offset, len);
    *offset = *offset + len;
}

static const uint8_t* settings_double_at_get(const crosstalk_game_settings_t *settings, uint32_t idx)
{
    return (const uint8_t *)settings + offsetof(crosstalk_game_settings_t, tonemap_exposure) + (uint64_t)idx * (uint64_t)sizeof(double);
}

static const uint8_t* settings_uint32_at_get(const crosstalk_game_settings_t *settings, uint32_t idx)
{
    return (const uint8_t *)settings + offsetof(crosstalk_game_settings_t, res_w) + (uint64_t)idx * (uint64_t)sizeof(uint32_t);
}

static const uint8_t* settings_toggle_at_get(const crosstalk_game_settings_t *settings, uint32_t idx)
{
    return (const uint8_t *)settings + offsetof(crosstalk_game_settings_t, bloom_on) + (uint64_t)idx;
}

static uint8_t* settings_double_at_wr_get(crosstalk_game_settings_t *settings, uint32_t idx)
{
    return (uint8_t *)settings + offsetof(crosstalk_game_settings_t, tonemap_exposure) + (uint64_t)idx * (uint64_t)sizeof(double);
}

static uint8_t* settings_uint32_at_wr_get(crosstalk_game_settings_t *settings, uint32_t idx)
{
    return (uint8_t *)settings + offsetof(crosstalk_game_settings_t, res_w) + (uint64_t)idx * (uint64_t)sizeof(uint32_t);
}

static uint8_t* settings_toggle_at_wr_get(crosstalk_game_settings_t *settings, uint32_t idx)
{
    return (uint8_t *)settings + offsetof(crosstalk_game_settings_t, bloom_on) + (uint64_t)idx;
}

static const uint8_t* last_state_double_at_get(const crosstalk_game_last_state_t *state, uint32_t idx)
{
    return (const uint8_t *)state + offsetof(crosstalk_game_last_state_t, cam_hdg) + (uint64_t)idx * (uint64_t)sizeof(double);
}

static uint8_t* last_state_double_at_wr_get(crosstalk_game_last_state_t *state, uint32_t idx)
{
    return (uint8_t *)state + offsetof(crosstalk_game_last_state_t, cam_hdg) + (uint64_t)idx * (uint64_t)sizeof(double);
}

uint8_t crosstalk_game_settings_fab_unlocked_is(const crosstalk_game_settings_t *settings)
{
    if (LDG_UNLIKELY(settings == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return (settings->fab_safety_off != LDG_TRUTH_FALSE && settings->fab_interlock_off != LDG_TRUTH_FALSE) ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

uint32_t crosstalk_game_settings_quantize(crosstalk_game_settings_t *settings)
{
    uint8_t *slot = 0x0;
    double val = 0.0;
    uint32_t idx = 0;

    if (LDG_UNLIKELY(settings == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    for (idx = 0; idx < SETTINGS_DOUBLE_CUNT; idx++)
    {
        slot = settings_double_at_wr_get(settings, idx);
        memcpy(&val, slot, sizeof(val));
        val = round(val * SETTINGS_QUANT_SCALE) / SETTINGS_QUANT_SCALE;
        memcpy(slot, &val, sizeof(val));
    }

    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_settings_serialize(const crosstalk_game_settings_t *settings, uint8_t *out, uint32_t cap, uint32_t *out_len)
{
    uint32_t offset = 0;
    uint32_t idx = 0;

    if (LDG_UNLIKELY(settings == 0x0 || out_len == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_len = SETTINGS_BLOB_LEN;
    if (out == 0x0) { return LDG_ERR_AOK; }

    if (cap < SETTINGS_BLOB_LEN) { return LDG_ERR_BOUNDS; }

    memset(out, 0, SETTINGS_BLOB_LEN);

    for (idx = 0; idx < SETTINGS_DOUBLE_CUNT; idx++) { buff_wr(out, &offset, settings_double_at_get(settings, idx), 8); }

    offset += (uint32_t)SETTINGS_RESERVED_VOL_LEN;
    for (idx = 0; idx < SETTINGS_UINT32_CUNT; idx++) { buff_wr(out, &offset, settings_uint32_at_get(settings, idx), 4); }

    for (idx = 0; idx < SETTINGS_FX_TOGGLE_CUNT; idx++) { buff_wr(out, &offset, settings_toggle_at_get(settings, idx), 1); }

    offset += SETTINGS_RESERVED_VOICE_LEN;
    buff_wr(out, &offset, &settings->fab_safety_off, sizeof(settings->fab_safety_off));
    buff_wr(out, &offset, &settings->fab_interlock_off, sizeof(settings->fab_interlock_off));
    offset++;
    buff_wr(out, &offset, &settings->music_src, sizeof(settings->music_src));
    offset++;
    buff_wr(out, &offset, &settings->focus_pause_on, sizeof(settings->focus_pause_on));

    for (idx = 0; idx < SETTINGS_KEYBIND_CUNT; idx++) { buff_wr(out, &offset, &settings->keybind[idx], 4); }

    offset += (uint32_t)SETTINGS_RESERVED_BIND_LEN;
    buff_wr(out, &offset, settings->music_whitelist, (uint32_t)SETTINGS_WHITELIST_LEN);
    offset += SETTINGS_RESERVED_ASK_LEN;
    buff_wr(out, &offset, settings->xoxo_id, (uint32_t)SETTINGS_XOXO_ID_LEN);
    for (idx = 0; idx < (uint32_t)CROSSTALK_GAME_SETTINGS_XOXO_CAP; idx++) { if (settings->xoxo_id[idx] != 0) { out[offset + idx] = SETTINGS_XOXO_SRC_STEAM; } }

    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_settings_deserialize(crosstalk_game_settings_t *settings, const uint8_t *buff, uint32_t len)
{
    uint32_t offset = 0;
    uint32_t idx = 0;

    if (LDG_UNLIKELY(settings == 0x0 || buff == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (len != SETTINGS_BLOB_LEN) { return LDG_ERR_IO_FMT; }

    for (idx = 0; idx < SETTINGS_DOUBLE_CUNT; idx++) { buff_rd(buff, &offset, settings_double_at_wr_get(settings, idx), 8); }

    offset += (uint32_t)SETTINGS_RESERVED_VOL_LEN;
    for (idx = 0; idx < SETTINGS_UINT32_CUNT; idx++) { buff_rd(buff, &offset, settings_uint32_at_wr_get(settings, idx), 4); }

    for (idx = 0; idx < SETTINGS_FX_TOGGLE_CUNT; idx++) { buff_rd(buff, &offset, settings_toggle_at_wr_get(settings, idx), 1); }

    offset += SETTINGS_RESERVED_VOICE_LEN;
    buff_rd(buff, &offset, &settings->fab_safety_off, sizeof(settings->fab_safety_off));
    buff_rd(buff, &offset, &settings->fab_interlock_off, sizeof(settings->fab_interlock_off));
    offset++;
    buff_rd(buff, &offset, &settings->music_src, sizeof(settings->music_src));
    offset++;
    buff_rd(buff, &offset, &settings->focus_pause_on, sizeof(settings->focus_pause_on));

    for (idx = 0; idx < SETTINGS_KEYBIND_CUNT; idx++) { buff_rd(buff, &offset, &settings->keybind[idx], 4); }

    offset += (uint32_t)SETTINGS_RESERVED_BIND_LEN;
    buff_rd(buff, &offset, settings->music_whitelist, (uint32_t)SETTINGS_WHITELIST_LEN);
    offset += SETTINGS_RESERVED_ASK_LEN;
    buff_rd(buff, &offset, settings->xoxo_id, (uint32_t)SETTINGS_XOXO_ID_LEN);
    for (idx = 0; idx < (uint32_t)CROSSTALK_GAME_SETTINGS_XOXO_CAP; idx++) { if (buff[offset + idx] != SETTINGS_XOXO_SRC_STEAM) { settings->xoxo_id[idx] = 0; } }

    for (idx = 0; idx < (uint32_t)CROSSTALK_GAME_SETTINGS_WHITELIST_CAP; idx++) { settings->music_whitelist[idx][CROSSTALK_GAME_SETTINGS_WHITELIST_NAME_CAP - LDG_STR_TERM_SIZE] = LDG_STR_TERM; }

    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_last_state_serialize(const crosstalk_game_last_state_t *state, uint8_t *out, uint32_t cap, uint32_t *out_len)
{
    uint32_t offset = 0;
    uint32_t idx = 0;

    if (LDG_UNLIKELY(state == 0x0 || out_len == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_len = LAST_STATE_BLOB_LEN;
    if (out == 0x0) { return LDG_ERR_AOK; }

    if (cap < LAST_STATE_BLOB_LEN) { return LDG_ERR_BOUNDS; }

    for (idx = 0; idx < LAST_STATE_DOUBLE_CUNT; idx++) { buff_wr(out, &offset, last_state_double_at_get(state, idx), 8); }

    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_last_state_deserialize(crosstalk_game_last_state_t *state, const uint8_t *buff, uint32_t len)
{
    uint32_t offset = 0;
    uint32_t idx = 0;
    uint32_t avail = 0;

    if (LDG_UNLIKELY(state == 0x0 || buff == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    avail = len / 8;
    if (avail > LAST_STATE_DOUBLE_CUNT) { avail = LAST_STATE_DOUBLE_CUNT; }

    for (idx = 0; idx < avail; idx++) { buff_rd(buff, &offset, last_state_double_at_wr_get(state, idx), 8); }

    return LDG_ERR_AOK;
}

static uint32_t settings_keybind_set_get(uint32_t action)
{
    if (action == (uint32_t)CROSSTALK_GAME_KEYBIND_WIN_FOCUS) { return (uint32_t)SETTINGS_KEYBIND_SET_ARROWS; }

    if (action == (uint32_t)CROSSTALK_GAME_KEYBIND_WIN_DIGIT) { return (uint32_t)SETTINGS_KEYBIND_SET_DIGITS; }

    if (action == (uint32_t)CROSSTALK_GAME_KEYBIND_WIN_RESIZE || action == (uint32_t)CROSSTALK_GAME_KEYBIND_WIN_MOV) { return (uint32_t)SETTINGS_KEYBIND_SET_ARROWS | (uint32_t)SETTINGS_KEYBIND_SET_HJKL; }

    return (uint32_t)SETTINGS_KEYBIND_SET_NONE;
}

static uint8_t settings_keybind_in_set_is(uint32_t set, uint32_t chord)
{
    uint32_t code = chord & (uint32_t)CROSSTALK_GAME_KEYBIND_CODE_MASK;

    if ((chord & (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL) != 0)
    {
        if ((set & (uint32_t)SETTINGS_KEYBIND_SET_ARROWS) == 0) { return LDG_TRUTH_FALSE; }

        if (code == (uint32_t)LDG_TERM_KEY_UP || code == (uint32_t)LDG_TERM_KEY_DOWN || code == (uint32_t)LDG_TERM_KEY_LHS || code == (uint32_t)LDG_TERM_KEY_RHS) { return LDG_TRUTH_TRUE; }

        return LDG_TRUTH_FALSE;
    }

    if ((set & (uint32_t)SETTINGS_KEYBIND_SET_DIGITS) != 0 && code <= (uint32_t)LDG_ASCII_MAX && ldg_char_digit_is((uint8_t)code) == LDG_TRUTH_TRUE) { return LDG_TRUTH_TRUE; }

    if ((set & (uint32_t)SETTINGS_KEYBIND_SET_HJKL) != 0 && (code == (uint32_t)SETTINGS_KEYBIND_LHS_CODE || code == (uint32_t)SETTINGS_KEYBIND_DOWN_CODE || code == (uint32_t)SETTINGS_KEYBIND_UP_CODE || code == (uint32_t)SETTINGS_KEYBIND_RHS_CODE)) { return LDG_TRUTH_TRUE; }

    return LDG_TRUTH_FALSE;
}

static uint8_t settings_keybind_collide_is(uint32_t a_action, uint32_t a_chord, uint32_t b_action, uint32_t b_chord)
{
    uint32_t a_set = settings_keybind_set_get(a_action);
    uint32_t b_set = settings_keybind_set_get(b_action);
    uint8_t mods_eq = (a_chord & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK) == (b_chord & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK) ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;

    if (a_set == (uint32_t)SETTINGS_KEYBIND_SET_NONE && b_set == (uint32_t)SETTINGS_KEYBIND_SET_NONE) { return a_chord == b_chord ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE; }

    if (mods_eq != LDG_TRUTH_TRUE) { return LDG_TRUTH_FALSE; }

    if (a_set != (uint32_t)SETTINGS_KEYBIND_SET_NONE && b_set != (uint32_t)SETTINGS_KEYBIND_SET_NONE) { return (a_set & b_set) != 0 ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE; }

    if (a_set != (uint32_t)SETTINGS_KEYBIND_SET_NONE) { return settings_keybind_in_set_is(a_set, b_chord); }

    return settings_keybind_in_set_is(b_set, a_chord);
}

static const char* settings_keybind_special_name_get(uint32_t key)
{
    if (key == (uint32_t)LDG_TERM_KEY_UP) { return "Up"; }

    if (key == (uint32_t)LDG_TERM_KEY_DOWN) { return "Down"; }

    if (key == (uint32_t)LDG_TERM_KEY_LHS) { return "Left"; }

    if (key == (uint32_t)LDG_TERM_KEY_RHS) { return "Right"; }

    if (key == (uint32_t)LDG_TERM_KEY_HOME) { return "Home"; }

    if (key == (uint32_t)LDG_TERM_KEY_END) { return "End"; }

    if (key == (uint32_t)LDG_TERM_KEY_INSERT) { return "Insert"; }

    if (key == (uint32_t)LDG_TERM_KEY_DELETE) { return "Delete"; }

    if (key == (uint32_t)LDG_TERM_KEY_PAGE_UP) { return "PgUp"; }

    if (key == (uint32_t)LDG_TERM_KEY_PAGE_DOWN) { return "PgDn"; }

    if (key == (uint32_t)LDG_TERM_KEY_BACKSPACE) { return "Backspace"; }

    if (key == (uint32_t)LDG_TERM_KEY_TAB) { return "Tab"; }

    if (key == (uint32_t)LDG_TERM_KEY_ENTER) { return "Return"; }

    if (key == (uint32_t)LDG_TERM_KEY_ESCAPE) { return "Esc"; }

    if (key == (uint32_t)LDG_TERM_KEY_BREAK) { return "Break"; }

    if (key == (uint32_t)LDG_TERM_KEY_PRINT) { return "Print"; }

    return 0x0;
}

uint32_t crosstalk_game_settings_keybind_default_fill(uint32_t *binds, uint32_t cunt)
{
    if (LDG_UNLIKELY(binds == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(cunt < (uint32_t)CROSSTALK_GAME_KEYBIND_CUNT)) { return LDG_ERR_FUNC_ARG_INVALID; }

    binds[CROSSTALK_GAME_KEYBIND_CMDLINE] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)SETTINGS_KEYBIND_CMDLINE_CODE;
    binds[CROSSTALK_GAME_KEYBIND_HUB] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)SETTINGS_KEYBIND_HUB_CODE;
    binds[CROSSTALK_GAME_KEYBIND_MUSIC_PREV] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)SETTINGS_KEYBIND_MUSIC_PREV_CODE;
    binds[CROSSTALK_GAME_KEYBIND_MUSIC_NEXT] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)SETTINGS_KEYBIND_MUSIC_NEXT_CODE;
    binds[CROSSTALK_GAME_KEYBIND_MUSIC_TOGGLE] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)SETTINGS_KEYBIND_MUSIC_TOGGLE_CODE;
    binds[CROSSTALK_GAME_KEYBIND_WIN_RECENT] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL | (uint32_t)LDG_TERM_KEY_TAB;
    binds[CROSSTALK_GAME_KEYBIND_WIN_CYCLE] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL | (uint32_t)LDG_TERM_KEY_TAB;
    binds[CROSSTALK_GAME_KEYBIND_WIN_FOCUS] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL;
    binds[CROSSTALK_GAME_KEYBIND_WIN_DIGIT] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL;
    binds[CROSSTALK_GAME_KEYBIND_WIN_RESIZE] = (uint32_t)CROSSTALK_GAME_KEYBIND_ALT;
    binds[CROSSTALK_GAME_KEYBIND_WIN_MOV] = (uint32_t)CROSSTALK_GAME_KEYBIND_ALT | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT;
    binds[CROSSTALK_GAME_KEYBIND_PAUSE] = (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT | (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL | (uint32_t)LDG_TERM_KEY_ESCAPE;
    binds[CROSSTALK_GAME_KEYBIND_SHOT] = (uint32_t)CROSSTALK_GAME_KEYBIND_ALT | (uint32_t)SETTINGS_KEYBIND_SHOT_CODE;
    binds[CROSSTALK_GAME_KEYBIND_SAVE] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)SETTINGS_KEYBIND_SAVE_CODE;
    binds[CROSSTALK_GAME_KEYBIND_OPEN] = (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL | (uint32_t)SETTINGS_KEYBIND_OPEN_CODE;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_settings_keybind_chord_get(const ldg_term_key_event_t *irq, uint32_t *out)
{
    const char *shifted = SETTINGS_KEYBIND_SHIFTED;
    const char *unshifted = SETTINGS_KEYBIND_UNSHIFTED;
    uint32_t mods = 0;
    uint32_t cp = 0;
    uint32_t at = 0;

    if (LDG_UNLIKELY(irq == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out = (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND;

    if (irq->kind == (uint8_t)LDG_TERM_KEY_KIND_RELEASE) { return LDG_ERR_AOK; }

    if ((irq->mods & (uint32_t)LDG_TERM_MOD_CTRL) != 0) { mods = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL; }

    if ((irq->mods & (uint32_t)LDG_TERM_MOD_SHIFT) != 0) { mods = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT; }

    if ((irq->mods & (uint32_t)LDG_TERM_MOD_ALT) != 0) { mods = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_ALT; }

    if (irq->key != (uint8_t)LDG_TERM_KEY_NONE)
    {
        if (irq->key >= (uint8_t)LDG_TERM_KEY_CUNT) { return LDG_ERR_AOK; }

        *out = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL | (uint32_t)irq->key;

        return LDG_ERR_AOK;
    }

    cp = irq->base != 0 ? irq->base : irq->codepoint;

    if (cp >= (uint32_t)SETTINGS_KEYBIND_CTRL_FIRST && cp <= (uint32_t)SETTINGS_KEYBIND_CTRL_LAST)
    {
        cp = (uint32_t)SETTINGS_KEYBIND_CTRL_BASE + cp - (uint32_t)SETTINGS_KEYBIND_CTRL_FIRST;
        mods = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL;
    }

    if (cp <= (uint32_t)LDG_ASCII_MAX && ldg_char_upper_is((uint8_t)cp) == LDG_TRUTH_TRUE)
    {
        cp = (uint32_t)(uint8_t)ldg_char_lower_get((char)cp);
        mods = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT;
    }

    for (at = 0; shifted[at] != LDG_STR_TERM; at++)
    {
        if (cp != (uint32_t)(uint8_t)shifted[at]) { continue; }

        cp = (uint32_t)(uint8_t)unshifted[at];
        mods = mods | (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT;
        break;
    }

    if (cp > (uint32_t)LDG_ASCII_MAX || ldg_char_printable_is((uint8_t)cp) != LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    *out = mods | cp;

    return LDG_ERR_AOK;
}

uint8_t crosstalk_game_settings_keybind_family_is(uint32_t action)
{
    return settings_keybind_set_get(action) != (uint32_t)SETTINGS_KEYBIND_SET_NONE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

uint8_t crosstalk_game_settings_keybind_match_is(const uint32_t *binds, uint32_t action, const ldg_term_key_event_t *irq)
{
    uint32_t chord = 0;
    uint32_t bind = 0;
    uint32_t set = 0;

    if (LDG_UNLIKELY(binds == 0x0 || irq == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(action >= (uint32_t)CROSSTALK_GAME_KEYBIND_CUNT)) { return LDG_ERR_FUNC_ARG_INVALID; }

    bind = binds[action];
    if (bind == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { return LDG_TRUTH_FALSE; }

    if (crosstalk_game_settings_keybind_chord_get(irq, &chord) != LDG_ERR_AOK || chord == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { return LDG_TRUTH_FALSE; }

    set = settings_keybind_set_get(action);

    if (set == (uint32_t)SETTINGS_KEYBIND_SET_NONE) { return chord == bind ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE; }

    if ((chord & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK) != (bind & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK)) { return LDG_TRUTH_FALSE; }

    return settings_keybind_in_set_is(set, chord);
}

uint32_t crosstalk_game_settings_keybind_capture_get(uint32_t action, const ldg_term_key_event_t *irq, uint32_t *out)
{
    uint32_t chord = 0;
    uint32_t set = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(irq == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out = (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND;

    if (LDG_UNLIKELY(action >= (uint32_t)CROSSTALK_GAME_KEYBIND_CUNT)) { return LDG_ERR_FUNC_ARG_INVALID; }

    ret = crosstalk_game_settings_keybind_chord_get(irq, &chord);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (chord == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { return LDG_ERR_AOK; }

    set = settings_keybind_set_get(action);

    if (set == (uint32_t)SETTINGS_KEYBIND_SET_NONE)
    {
        *out = chord;
        return LDG_ERR_AOK;
    }

    if (settings_keybind_in_set_is(set, chord) != LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    if ((chord & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK) == 0) { return LDG_ERR_INVALID; }

    *out = chord & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_settings_keybind_conflict_get(const uint32_t *binds, uint32_t action, uint32_t chord, uint32_t *out_owner)
{
    uint32_t other = 0;

    if (LDG_UNLIKELY(binds == 0x0 || out_owner == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_owner = (uint32_t)UINT32_MAX;

    if (LDG_UNLIKELY(action >= (uint32_t)CROSSTALK_GAME_KEYBIND_CUNT)) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (chord == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { return LDG_ERR_AOK; }

    for (other = 0; other < (uint32_t)CROSSTALK_GAME_KEYBIND_CUNT; other++)
    {
        if (other == action || binds[other] == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { continue; }

        if (settings_keybind_collide_is(action, chord, other, binds[other]) != LDG_TRUTH_TRUE) { continue; }

        *out_owner = other;
        break;
    }

    return LDG_ERR_AOK;
}

static uint32_t settings_keybind_fkey_fmt(uint32_t code, char *out, uint64_t cap)
{
    uint64_t fmt_len = 0;
    if (code < (uint32_t)LDG_TERM_KEY_F1 || code > (uint32_t)LDG_TERM_KEY_F12) { return LDG_ERR_NOT_FOUND; }

    return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "F%u32", code - (uint32_t)LDG_TERM_KEY_F1 + (uint32_t)SETTINGS_KEYBIND_FKEY_FIRST_NUM) != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK;
}

static const char* settings_keybind_vim_name_get(uint32_t code)
{
    if (code == (uint32_t)LDG_TERM_KEY_INSERT) { return "Insert"; }

    if (code == (uint32_t)LDG_TERM_KEY_DELETE) { return "Del"; }

    if (code == (uint32_t)LDG_TERM_KEY_PAGE_UP) { return "PageUp"; }

    if (code == (uint32_t)LDG_TERM_KEY_PAGE_DOWN) { return "PageDown"; }

    if (code == (uint32_t)LDG_TERM_KEY_BACKSPACE) { return "BS"; }

    if (code == (uint32_t)LDG_TERM_KEY_ENTER) { return "CR"; }

    return settings_keybind_special_name_get(code);
}

static const char* settings_keybind_unix_byte_get(uint32_t code)
{
    if (code == (uint32_t)LDG_TERM_KEY_ESCAPE) { return "^["; }

    if (code == (uint32_t)LDG_TERM_KEY_ENTER) { return "^M"; }

    if (code == (uint32_t)LDG_TERM_KEY_TAB) { return "^I"; }

    if (code == (uint32_t)LDG_TERM_KEY_BACKSPACE) { return "^?"; }

    return 0x0;
}

static const char* settings_keybind_unix_name_get(uint32_t code)
{
    if (code == (uint32_t)LDG_TERM_KEY_INSERT) { return "Ins"; }

    if (code == (uint32_t)LDG_TERM_KEY_DELETE) { return "Del"; }

    return settings_keybind_special_name_get(code);
}

static uint32_t settings_keybind_shifted_get(uint32_t code)
{
    const char *shifted = SETTINGS_KEYBIND_SHIFTED;
    const char *unshifted = SETTINGS_KEYBIND_UNSHIFTED;
    uint32_t at = 0;

    if (code <= (uint32_t)LDG_ASCII_MAX && ldg_char_lower_is((uint8_t)code) == LDG_TRUTH_TRUE) { return (uint32_t)(uint8_t)ldg_char_upper_get((char)code); }

    for (at = 0; unshifted[at] != LDG_STR_TERM; at++) { if (code == (uint32_t)(uint8_t)unshifted[at]) { return (uint32_t)(uint8_t)shifted[at]; } }

    return code;
}

static uint32_t settings_keybind_upper_get(uint32_t code)
{
    if (code <= (uint32_t)LDG_ASCII_MAX && ldg_char_lower_is((uint8_t)code) == LDG_TRUTH_TRUE) { return (uint32_t)(uint8_t)ldg_char_upper_get((char)code); }

    return code;
}

uint32_t crosstalk_game_settings_keybind_vim_fmt(uint32_t action, uint32_t chord, char *out, uint32_t cap)
{
    uint64_t fmt_len = 0;
    char key[SETTINGS_KEYBIND_KEY_TEXT_CAP] = LDG_ARR_ZERO_INIT;
    const char *ctrl = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL) != 0 ? "C-" : "";
    const char *shift = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT) != 0 ? "S-" : "";
    const char *alt = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_ALT) != 0 ? "A-" : "";
    const char *name = 0x0;
    uint32_t code = chord & (uint32_t)CROSSTALK_GAME_KEYBIND_CODE_MASK;
    uint32_t set = 0;

    if (LDG_UNLIKELY(out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(cap == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (chord == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "%.15s", "unbound") != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK; }

    set = settings_keybind_set_get(action);

    if (set == (uint32_t)SETTINGS_KEYBIND_SET_ARROWS) { name = "arrows"; }
    else if (set == (uint32_t)SETTINGS_KEYBIND_SET_DIGITS) { name = "0..9"; }
    else if (set != (uint32_t)SETTINGS_KEYBIND_SET_NONE) { name = "hjkl/arrows"; }
    else if ((chord & (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL) != 0)
    {
        name = settings_keybind_vim_name_get(code);

        if (name == 0x0 && settings_keybind_fkey_fmt(code, key, (uint64_t)sizeof(key)) == LDG_ERR_AOK) { name = key; }

        if (name == 0x0) { name = "?"; }
    }
    else if (code == (uint32_t)LDG_ASCII_SPACE) { name = "Space"; }
    else
    {
        key[0] = (char)code;

        if ((chord & (uint32_t)CROSSTALK_GAME_KEYBIND_MOD_MASK) == 0) { return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "%.15s", key) != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK; }

        name = key;
    }

    return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "<%.2s%.2s%.2s%.15s>", ctrl, shift, alt, name) != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK;
}

uint32_t crosstalk_game_settings_keybind_unix_fmt(uint32_t action, uint32_t chord, char *out, uint32_t cap)
{
    uint64_t fmt_len = 0;
    char key[SETTINGS_KEYBIND_KEY_TEXT_CAP] = LDG_ARR_ZERO_INIT;
    const char *alt = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_ALT) != 0 ? "M-" : "";
    const char *hat = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL) != 0 ? "^" : "";
    const char *shift = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT) != 0 ? "Shift" : "";
    const char *name = 0x0;
    uint8_t ctrl_on = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_CTRL) != 0 ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
    uint8_t shift_on = (chord & (uint32_t)CROSSTALK_GAME_KEYBIND_SHIFT) != 0 ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
    uint32_t code = chord & (uint32_t)CROSSTALK_GAME_KEYBIND_CODE_MASK;
    uint32_t set = 0;

    if (LDG_UNLIKELY(out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(cap == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (chord == (uint32_t)CROSSTALK_GAME_KEYBIND_UNBOUND) { return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "%.15s", "unbound") != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK; }

    set = settings_keybind_set_get(action);

    if (set == (uint32_t)SETTINGS_KEYBIND_SET_ARROWS) { name = "arrows"; }
    else if (set == (uint32_t)SETTINGS_KEYBIND_SET_DIGITS) { name = "0..9"; }
    else if (set != (uint32_t)SETTINGS_KEYBIND_SET_NONE)
    {
        if (ctrl_on != LDG_TRUTH_TRUE && shift_on == LDG_TRUTH_TRUE) { return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "%.2s%.23s", alt, "HJKL/Shiftarrows") != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK; }

        name = "hjkl/arrows";
    }
    else if ((chord & (uint32_t)CROSSTALK_GAME_KEYBIND_SPECIAL) != 0)
    {
        if (ctrl_on != LDG_TRUTH_TRUE) { name = settings_keybind_unix_byte_get(code); }

        if (name == 0x0) { name = settings_keybind_unix_name_get(code); }

        if (name == 0x0 && settings_keybind_fkey_fmt(code, key, (uint64_t)sizeof(key)) == LDG_ERR_AOK) { name = key; }

        if (name == 0x0) { name = "?"; }
    }
    else if (code == (uint32_t)LDG_ASCII_SPACE) { name = "Space"; }
    else if (ctrl_on == LDG_TRUTH_TRUE)
    {
        key[0] = (char)settings_keybind_upper_get(code);
        name = key;
    }
    else
    {
        key[0] = (char)(shift_on == LDG_TRUTH_TRUE ? settings_keybind_shifted_get(code) : code);

        return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "%.2s%.15s", alt, key) != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK;
    }

    return ldg_str_fmt(out, (uint64_t)(cap), &fmt_len, "%.2s%.1s%.5s%.15s", alt, hat, shift, name) != LDG_ERR_AOK ? LDG_ERR_STR_FMT : LDG_ERR_AOK;
}
