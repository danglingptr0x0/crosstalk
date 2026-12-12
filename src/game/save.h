#ifndef GAME_SAVE_H
#define GAME_SAVE_H

#include <stdint.h>

#include <dangling/io/path.h>

#include "game/settings.h"
#include "game/credit.h"

#define CROSSTALK_GAME_SAVE_SECT_ZONE "ZONE"
#define CROSSTALK_GAME_SAVE_SECT_LAYOUT "LAYOUT"
#define CROSSTALK_GAME_SAVE_SECT_RTL "RTL"
#define CROSSTALK_GAME_SAVE_SECT_SCRIPT "SCRIPT"
#define CROSSTALK_GAME_SAVE_SECT_CALC "CALC"
#define CROSSTALK_GAME_SAVE_SECT_TERM "TERM"
#define CROSSTALK_GAME_SAVE_SECT_CRT "CRT"
#define CROSSTALK_GAME_SAVE_SECT_RENG "RENG"
#define CROSSTALK_GAME_SAVE_SECT_EMU "EMU"
#define CROSSTALK_GAME_SAVE_SECT_RE "RE"
#define CROSSTALK_GAME_SAVE_SECT_MUSIC "MUSIC"
#define CROSSTALK_GAME_SAVE_ONBOARD_TOUR 0x01U
#define CROSSTALK_GAME_SAVE_SIZE_PROBE 0

typedef struct crosstalk_game_save_editor_sect
{
    const char *name;
    const uint8_t *blob;
    uint64_t work_ms;
    uint32_t blob_len;
    uint8_t pudding[4];
} crosstalk_game_save_editor_sect_t;

#define CROSSTALK_GAME_SAVE_BLOCK_BYTES 4096U
#define CROSSTALK_GAME_SAVE_IO_BYTES (CROSSTALK_GAME_SAVE_BLOCK_BYTES * 3U)

typedef struct crosstalk_game_save_pending
{
    char path[LDG_IO_PATH_MAX];
    uint64_t previous_size;
    uint8_t *frame;
    uint32_t len;
    uint8_t pudding[4];
} crosstalk_game_save_pending_t;

uint32_t crosstalk_game_save_publish(crosstalk_game_save_pending_t *pending, uint8_t *io_buff, const char *previous, uint8_t allow);
uint32_t crosstalk_game_save_prepare(const crosstalk_game_last_state_t *state, const crosstalk_game_credit_ctx_t *credit, uint64_t author_steam_id, const char *author_name, uint64_t created_epoch_ms, uint64_t bench_ms_total, uint64_t sim_ms_total, const crosstalk_game_save_editor_sect_t *editor_sects, uint32_t editor_sect_cunt, const char *path, crosstalk_game_save_pending_t *pending);
uint32_t crosstalk_game_save_editor_sect_rd(const char *path, const char *name, uint8_t *buff, uint32_t cap, uint32_t *out_len);
uint32_t crosstalk_game_save_rd(const char *path, crosstalk_game_settings_t *out_settings, uint8_t *out_settings_present, crosstalk_game_last_state_t *out_state, uint8_t *out_state_present, crosstalk_game_credit_ctx_t *out_credit, uint64_t *out_author_steam_id, char *out_author_name, uint32_t author_name_cap, uint64_t *out_created_epoch_ms, uint64_t *out_ld_ms_total, uint64_t *out_sim_ms_total);
uint32_t crosstalk_game_save_meta_rd(const char *path, char *out_author_name, uint32_t author_name_cap, uint64_t *out_created_epoch_ms, char *out_editors, uint32_t editors_cap);
uint32_t crosstalk_game_save_conf_wr(const crosstalk_game_settings_t *settings, uint8_t onboard, const char *path, uint8_t *io_buff);
uint32_t crosstalk_game_save_settings_rd(const char *path, crosstalk_game_settings_t *out_settings, uint8_t *out_present, uint8_t *out_onboard);

#endif
