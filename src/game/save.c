#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "core/log.h"

#include <dangling/core/err.h>
#include <dangling/str/fmt.h>
#include <dangling/core/macros.h>
#include <dangling/str/str.h>
#include <dangling/mem/alloc.h>
#include <dangling/io/file.h>
#include <dangling/io/path.h>
#include <dangling/sys/uuid.h>
#include <dangling/time/time.h>
#include <dangling/proto/emiemi.h>

#include "game/save.h"

#define GAME_SAVE_REVISION 2U
#define GAME_SAVE_FILE_MODE 0644
#define GAME_SAVE_AUTHOR_NAME_CAP 64
#define GAME_SAVE_PROJ_NAME_CAP 64
#define GAME_SAVE_COMPANY_CAP 64
#define GAME_SAVE_BKP_SUFFIX ".bkp"
#define GAME_SAVE_SHRINK_RATIO 2U
#define GAME_SAVE_LOCK_NAME ".crosstalk-save.lock"
#define GAME_SAVE_STAGE_FMT "%s.%s.tmp"
#define GAME_SAVE_SIZE_PROBE 0
#define GAME_SAVE_MAGIC_LEN 4
#define GAME_SAVE_DIFFICULTY_NONE 0
#define GAME_SAVE_SECT_MAX 16
#define GAME_SAVE_SECT_NAME_CAP 8
#define GAME_SAVE_SECT_ONBOARD "ONBOARD"
#define GAME_SAVE_SECT_SETTINGS "SETTINGS"
#define GAME_SAVE_SECT_LASTSTAT "LASTSTAT"
#define GAME_SAVE_SECT_CREDIT "CREDIT"
#define GAME_SAVE_SECT_BENCH "BENCH"
#define GAME_SAVE_CONF_STEAM_ID_NONE 0U
#define GAME_SAVE_CONF_CREATED_NONE 0U
#define GAME_SAVE_CONF_WORK_MS_NONE 0U

typedef struct game_save_hdr
{
    ldg_byte_t magic[GAME_SAVE_MAGIC_LEN];
    uint32_t revision;
    uint32_t sect_cunt;
    uint32_t sect_table_off;
    uint32_t difficulty;
    char author[GAME_SAVE_AUTHOR_NAME_CAP];
    char proj_name[GAME_SAVE_PROJ_NAME_CAP];
    char company[GAME_SAVE_COMPANY_CAP];
    uint8_t pudding[4];
    uint64_t author_steam_id;
    uint64_t created_epoch_ms;
    uint64_t work_ms_total;
} game_save_hdr_t;

typedef struct game_save_sect_desc
{
    uint32_t off;
    uint32_t len;
    char name[GAME_SAVE_SECT_NAME_CAP];
} game_save_sect_desc_t;

typedef struct game_save_sect_stats
{
    uint64_t work_ms;
    uint64_t last_active_epoch_ms;
} game_save_sect_stats_t;

typedef struct game_save_bench_stats
{
    uint64_t bench_ms;
    uint64_t sim_ms;
} game_save_bench_stats_t;

typedef struct game_save_sect
{
    const char *name;
    ldg_byte_t *buff;
    uint32_t len;
    uint8_t borrowed;
    uint8_t pudding[3];
} game_save_sect_t;

static uint32_t save_hdr_parse(const ldg_byte_t *payload, ldg_dword_t payload_len, game_save_hdr_t *hdr)
{
    uint64_t table_end = 0;

    if (LDG_UNLIKELY(payload == 0x0 || hdr == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(payload_len < (ldg_dword_t)sizeof(game_save_hdr_t))) { return LDG_ERR_IO_FMT; }

    memcpy(hdr, payload, sizeof(game_save_hdr_t));
    if (LDG_UNLIKELY(hdr->magic[0] != 'X' || hdr->magic[1] != 'T' || hdr->magic[2] != 'L' || hdr->magic[3] != 'K')) { return LDG_ERR_IO_FMT; }

    if (LDG_UNLIKELY(hdr->revision != GAME_SAVE_REVISION)) { return LDG_ERR_UNSUPPORTED; }

    if (LDG_UNLIKELY(hdr->sect_cunt > GAME_SAVE_SECT_MAX)) { return LDG_ERR_IO_FMT; }

    if (LDG_UNLIKELY(hdr->sect_table_off < (uint32_t)sizeof(game_save_hdr_t))) { return LDG_ERR_IO_FMT; }

    table_end = (uint64_t)hdr->sect_table_off + (uint64_t)hdr->sect_cunt * (uint64_t)sizeof(game_save_sect_desc_t);
    if (LDG_UNLIKELY(table_end != (uint64_t)payload_len)) { return LDG_ERR_IO_FMT; }

    return LDG_ERR_AOK;
}

static uint32_t save_sect_find(const ldg_byte_t *payload, ldg_dword_t payload_len, const char *name, const ldg_byte_t **out_data, uint32_t *out_len)
{
    game_save_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    game_save_sect_desc_t desc = LDG_STRUCT_ZERO_INIT;
    char key[GAME_SAVE_SECT_NAME_CAP] = LDG_ARR_ZERO_INIT;
    uint64_t name_len = 0;
    uint32_t idx = 0;

    if (LDG_UNLIKELY(payload == 0x0 || name == 0x0 || out_data == 0x0 || out_len == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_data = 0x0;
    *out_len = 0;

    name_len = strlen(name);
    if (LDG_UNLIKELY(name_len > (uint64_t)sizeof(key))) { return LDG_ERR_FUNC_ARG_INVALID; }

    memcpy(key, name, name_len);

    if (LDG_UNLIKELY(payload_len < (ldg_dword_t)sizeof(hdr))) { return LDG_ERR_IO_FMT; }

    memcpy(&hdr, payload, sizeof(hdr));
    for (idx = 0; idx < hdr.sect_cunt; idx++)
    {
        uint64_t desc_at = (uint64_t)hdr.sect_table_off + (uint64_t)idx * (uint64_t)sizeof(desc);

        if (LDG_UNLIKELY(desc_at + (uint64_t)sizeof(desc) > (uint64_t)payload_len)) { return LDG_ERR_IO_FMT; }

        memcpy(&desc, payload + desc_at, sizeof(desc));
        if (memcmp(desc.name, key, sizeof(key)) != 0x0) { continue; }

        if (LDG_UNLIKELY(desc.off > payload_len || desc.len > payload_len - desc.off)) { return LDG_ERR_IO_FMT; }

        *out_data = payload + desc.off;
        *out_len = desc.len;
        return LDG_ERR_AOK;
    }

    return LDG_ERR_NOT_FOUND;
}

static uint32_t save_sect_add(game_save_sect_t *sects, uint32_t *cunt, const char *name, ldg_byte_t *buff, uint32_t len)
{
    if (LDG_UNLIKELY(sects == 0x0 || cunt == 0x0 || name == 0x0 || buff == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(strlen(name) > (uint64_t)GAME_SAVE_SECT_NAME_CAP)) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (LDG_UNLIKELY(*cunt >= GAME_SAVE_SECT_MAX)) { return LDG_ERR_FULL; }

    sects[*cunt].name = name;
    sects[*cunt].buff = buff;
    sects[*cunt].len = len;
    (*cunt)++;
    return LDG_ERR_AOK;
}

static uint32_t save_proj_name_get(const char *path, char *out, uint64_t cap)
{
    char base[LDG_IO_PATH_MAX] = LDG_ARR_ZERO_INIT;
    char *dot = 0x0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(path == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(cap == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

    out[0] = LDG_STR_TERM;

    ret = ldg_io_path_leaf_get(path, base, (uint64_t)sizeof(base));
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    dot = (strrchr)(base, '.');
    if (dot != 0x0) { *dot = LDG_STR_TERM; }

    ret = ldg_str_rbrcpy(out, base, cap);
    if (ret == LDG_ERR_STR_TRUNC) { ret = LDG_ERR_AOK; }

    return ret;
}

static uint32_t save_file_close(ldg_io_file_t *file, uint32_t status)
{
    uint32_t ret = ldg_io_file_close(file);

    return status == LDG_ERR_AOK ? ret : status;
}

static uint32_t save_stage(const char *path, const uint8_t *frame, ldg_io_file_t *src, uint64_t len, uint8_t *block, char *stage)
{
    uint8_t uuid[LDG_UUID_BYTE_SIZE] = LDG_ARR_ZERO_INIT;
    char ident[LDG_UUID_STR_SIZE] = LDG_ARR_ZERO_INIT;
    ldg_io_info_t info = LDG_STRUCT_ZERO_INIT;
    ldg_io_file_t *file = 0x0;
    uint8_t *verify = block + CROSSTALK_GAME_SAVE_BLOCK_BYTES;
    uint64_t fmt_len = 0;
    uint64_t at = 0;
    uint64_t span = 0;
    uint64_t done = 0;
    uint32_t ret = ldg_sys_uuid_gen(uuid);

    if (ret == LDG_ERR_AOK) { ret = ldg_sys_uuid_to_str(uuid, ident, sizeof(ident)); }

    if (ret == LDG_ERR_AOK) { ret = ldg_str_fmt(stage, LDG_IO_PATH_MAX, &fmt_len, GAME_SAVE_STAGE_FMT, path, ident); }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_open(stage, LDG_IO_DIRECT | LDG_IO_RD_WR | LDG_IO_CREATE | LDG_IO_EXCLUSIVE, GAME_SAVE_FILE_MODE, &file); }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    for (at = 0; at < len && ret == LDG_ERR_AOK; at += CROSSTALK_GAME_SAVE_BLOCK_BYTES)
    {
        span = len - at;
        if (span > CROSSTALK_GAME_SAVE_BLOCK_BYTES) { span = CROSSTALK_GAME_SAVE_BLOCK_BYTES; }

        if (src != 0x0)
        {
            ret = ldg_io_file_rd(src, block, CROSSTALK_GAME_SAVE_BLOCK_BYTES, &done);
            if (ret == LDG_ERR_AOK && done != span) { ret = LDG_ERR_IO_RD; }
        }
        else { memcpy(block, frame + at, span); }

        if (ret != LDG_ERR_AOK) { break; }

        memset(block + span, 0, CROSSTALK_GAME_SAVE_BLOCK_BYTES - span);
        ret = ldg_io_file_wr(file, block, CROSSTALK_GAME_SAVE_BLOCK_BYTES, &done);
        if (ret == LDG_ERR_AOK && done != CROSSTALK_GAME_SAVE_BLOCK_BYTES) { ret = LDG_ERR_IO_WR; }
    }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_truncate(file, len); }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_commit(file); }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_info_get(file, &info); }

    if (ret == LDG_ERR_AOK && info.size != len) { ret = LDG_ERR_IO_WR; }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_seek(file, 0, LDG_IO_SEEK_START); }

    if (ret == LDG_ERR_AOK && src != 0x0) { ret = ldg_io_file_seek(src, 0, LDG_IO_SEEK_START); }

    for (at = 0; at < len && ret == LDG_ERR_AOK; at += CROSSTALK_GAME_SAVE_BLOCK_BYTES)
    {
        span = len - at;
        if (span > CROSSTALK_GAME_SAVE_BLOCK_BYTES) { span = CROSSTALK_GAME_SAVE_BLOCK_BYTES; }

        ret = ldg_io_file_rd(file, verify, CROSSTALK_GAME_SAVE_BLOCK_BYTES, &done);
        if (ret == LDG_ERR_AOK && done != span) { ret = LDG_ERR_IO_RD; }

        if (ret == LDG_ERR_AOK && src != 0x0)
        {
            ret = ldg_io_file_rd(src, block, CROSSTALK_GAME_SAVE_BLOCK_BYTES, &done);
            if (ret == LDG_ERR_AOK && done != span) { ret = LDG_ERR_IO_RD; }
        }

        if (ret == LDG_ERR_AOK && memcmp(verify, src != 0x0 ? block : frame + at, span) != 0) { ret = LDG_ERR_IO_FMT; }
    }

    ret = save_file_close(file, ret);
    if (ret != LDG_ERR_AOK && ldg_io_path_destroy(stage) != LDG_ERR_AOK) { LDG_ERRLOG_WARN("save: temporary file cleanup failed"); }

    return ret;
}

static uint32_t save_bkp(const char *path, uint8_t *block)
{
    ldg_io_file_t *src = 0x0;
    ldg_io_info_t info = LDG_STRUCT_ZERO_INIT;
    char bkp[LDG_IO_PATH_MAX] = LDG_ARR_ZERO_INIT;
    char stage[LDG_IO_PATH_MAX] = LDG_ARR_ZERO_INIT;
    uint64_t len = 0;
    uint8_t staged = LDG_TRUTH_FALSE;
    uint32_t ret = ldg_io_file_open(path, LDG_IO_RD_ONLY | LDG_IO_DIRECT, GAME_SAVE_FILE_MODE, &src);

    if (ret == LDG_ERR_IO_NOT_FOUND) { return LDG_ERR_AOK; }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = ldg_io_file_info_get(src, &info);
    if (ret == LDG_ERR_AOK && !info.is_file) { ret = LDG_ERR_IO_FMT; }

    if (ret == LDG_ERR_AOK) { ret = ldg_str_fmt(bkp, sizeof(bkp), &len, "%s" GAME_SAVE_BKP_SUFFIX, path); }

    if (ret == LDG_ERR_AOK)
    {
        ret = save_stage(bkp, 0x0, src, info.size, block, stage);
        if (ret == LDG_ERR_AOK) { staged = LDG_TRUTH_TRUE; }
    }

    ret = save_file_close(src, ret);
    if (ret == LDG_ERR_AOK) { ret = ldg_io_path_rename(stage, bkp); }

    if (ret != LDG_ERR_AOK && staged && ldg_io_path_destroy(stage) != LDG_ERR_AOK) { LDG_ERRLOG_WARN("save: temporary backup cleanup failed"); }

    return ret;
}

uint32_t crosstalk_game_save_publish(crosstalk_game_save_pending_t *pending, uint8_t *io_buff, const char *previous, uint8_t allow)
{
    char dir[LDG_IO_PATH_MAX] = LDG_ARR_ZERO_INIT;
    char lock_path[LDG_IO_PATH_MAX] = LDG_ARR_ZERO_INIT;
    char stage[LDG_IO_PATH_MAX] = LDG_ARR_ZERO_INIT;
    ldg_io_file_t *lock = 0x0;
    uint8_t *block = 0x0;
    uint8_t staged = LDG_TRUTH_FALSE;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(pending == 0x0 || pending->frame == 0x0 || io_buff == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    block = (uint8_t *)(((uintptr_t)io_buff + CROSSTALK_GAME_SAVE_BLOCK_BYTES - 1U) & ~(uintptr_t)(CROSSTALK_GAME_SAVE_BLOCK_BYTES - 1U));
    ret = ldg_io_path_parent_get(pending->path, dir, sizeof(dir));
    if (ret == LDG_ERR_AOK) { ret = ldg_io_path_join(dir, GAME_SAVE_LOCK_NAME, lock_path, sizeof(lock_path)); }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_open(lock_path, LDG_IO_DIRECT | LDG_IO_RD_WR | LDG_IO_CREATE, GAME_SAVE_FILE_MODE, &lock); }

    if (ret != LDG_ERR_AOK) { return ret; }

    ret = ldg_io_file_lock(lock);
    if (ret == LDG_ERR_AOK && previous != 0x0)
    {
        ldg_io_info_t info = LDG_STRUCT_ZERO_INIT;

        ret = ldg_io_path_info_get(pending->path, &info);
        if (ret == LDG_ERR_IO_NOT_FOUND && previous[0] != LDG_STR_TERM) { ret = ldg_io_path_info_get(previous, &info); }

        if (ret == LDG_ERR_IO_NOT_FOUND) { ret = LDG_ERR_AOK; }

        if (ret == LDG_ERR_AOK && (uint64_t)pending->len * GAME_SAVE_SHRINK_RATIO < info.size && (!allow || info.size != pending->previous_size))
        {
            pending->previous_size = info.size;
            ret = LDG_ERR_WOULD_BLOCK;
        }
    }

    if (ret == LDG_ERR_AOK)
    {
        ret = save_stage(pending->path, pending->frame, 0x0, pending->len, block, stage);
        if (ret == LDG_ERR_AOK) { staged = LDG_TRUTH_TRUE; }
    }

    if (ret == LDG_ERR_AOK) { ret = save_bkp(pending->path, block); }

    if (ret == LDG_ERR_AOK) { ret = ldg_io_path_rename(stage, pending->path); }

    if (ret != LDG_ERR_AOK && staged && ldg_io_path_destroy(stage) != LDG_ERR_AOK) { LDG_ERRLOG_WARN("save: temporary file cleanup failed"); }

    if (ldg_io_file_close(lock) != LDG_ERR_AOK) { LDG_ERRLOG_WARN("save: lock close failed"); }

    return ret;
}

static void save_sects_free(game_save_sect_t *sects, uint32_t sect_cunt)
{
    uint32_t idx = 0;

    for (idx = 0; idx < sect_cunt; idx++)
    {
        if (sects[idx].buff == 0x0 || sects[idx].borrowed) { continue; }

        ldg_mem_dealloc(sects[idx].buff);
        sects[idx].buff = 0x0;
    }
}

static uint32_t save_sects_encode(game_save_sect_t *sects, uint32_t sect_cunt, uint64_t author_steam_id, const char *author_name, uint64_t created_epoch_ms, uint64_t bench_ms_total, const char *path, crosstalk_game_save_pending_t *pending)
{
    uint64_t fmt_len = 0;
    game_save_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    ldg_byte_t *payload = 0x0;
    ldg_byte_t *frame = 0x0;
    const uint8_t *decoded = 0x0;
    uint32_t decoded_len = 0;
    uint64_t total = 0;
    uint32_t payload_len = 0;
    uint32_t idx = 0;
    ldg_dword_t frame_len = 0;
    ldg_dword_t checksum = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(sects == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(path == 0x0 || pending == 0x0))
    {
        save_sects_free(sects, sect_cunt);
        return LDG_ERR_FUNC_ARG_NULL;
    }

    hdr.magic[0] = 'X';
    hdr.magic[1] = 'T';
    hdr.magic[2] = 'L';
    hdr.magic[3] = 'K';
    hdr.revision = GAME_SAVE_REVISION;
    hdr.sect_cunt = sect_cunt;
    hdr.difficulty = GAME_SAVE_DIFFICULTY_NONE;
    if (ldg_str_fmt(hdr.author, (uint64_t)sizeof(hdr.author), &fmt_len, "%.63s", author_name != 0x0 ? author_name : "") != LDG_ERR_AOK) { *(hdr.author) = LDG_STR_TERM; }

    if (save_proj_name_get(path, hdr.proj_name, (uint64_t)sizeof(hdr.proj_name)) != LDG_ERR_AOK) { hdr.proj_name[0] = LDG_STR_TERM; }

    hdr.author_steam_id = author_steam_id;
    hdr.created_epoch_ms = created_epoch_ms;
    hdr.work_ms_total = bench_ms_total;
    total = sizeof(hdr) + sect_cunt * sizeof(game_save_sect_desc_t);
    for (idx = 0; idx < sect_cunt; idx++) { total += sects[idx].len; }
    if (LDG_UNLIKELY(total > LDG_EMIEMI_MAX_PAYLOAD))
    {
        save_sects_free(sects, sect_cunt);
        return LDG_ERR_RANGE;
    }

    hdr.sect_table_off = (uint32_t)sizeof(hdr);
    for (idx = 0; idx < sect_cunt; idx++) { hdr.sect_table_off = hdr.sect_table_off + sects[idx].len; }

    payload_len = hdr.sect_table_off + sect_cunt * (uint32_t)sizeof(game_save_sect_desc_t);
    ret = ldg_mem_alloc((uint64_t)payload_len, (void **)&payload);

    if (ret == LDG_ERR_AOK)
    {
        uint32_t at = (uint32_t)sizeof(hdr);
        uint32_t table_at = hdr.sect_table_off;
        memcpy(payload, &hdr, sizeof(hdr));
        for (idx = 0; idx < sect_cunt; idx++)
        {
            game_save_sect_desc_t desc = LDG_STRUCT_ZERO_INIT;
            uint64_t name_len = strlen(sects[idx].name);
            desc.off = at;
            desc.len = sects[idx].len;
            memcpy(desc.name, sects[idx].name, name_len);
            if (sects[idx].len > 0) { memcpy(payload + at, sects[idx].buff, sects[idx].len); }

            memcpy(payload + table_at, &desc, sizeof(desc));
            at = at + sects[idx].len;
            table_at = table_at + (uint32_t)sizeof(desc);
        }
    }

    save_sects_free(sects, sect_cunt);

    if (ret == LDG_ERR_AOK)
    {
        frame_len = ldg_emiemi_encoded_size_get(payload_len);
        ret = ldg_mem_alloc((uint64_t)frame_len, (void **)&frame);
    }

    if (ret == LDG_ERR_AOK) { ret = ldg_emiemi_encode(payload, payload_len, frame, frame_len, &checksum); }

    if (payload != 0x0)
    {
        ldg_mem_dealloc(payload);
        payload = 0x0;
    }

    if (ret == LDG_ERR_AOK) { ret = ldg_emiemi_decode(frame, frame_len, &decoded, &decoded_len, &checksum); }

    if (ret == LDG_ERR_AOK) { ret = save_hdr_parse(decoded, decoded_len, &hdr); }

    total = sizeof(hdr);
    for (idx = 0; ret == LDG_ERR_AOK && idx < hdr.sect_cunt; idx++)
    {
        game_save_sect_desc_t desc = LDG_STRUCT_ZERO_INIT;
        memcpy(&desc, decoded + hdr.sect_table_off + idx * sizeof(desc), sizeof(desc));
        if (desc.off != total || (uint64_t)desc.off + desc.len > hdr.sect_table_off) { ret = LDG_ERR_IO_FMT; }

        total += desc.len;
    }
    if (ret == LDG_ERR_AOK && total != hdr.sect_table_off) { ret = LDG_ERR_IO_FMT; }

    if (ret == LDG_ERR_AOK) { ret = ldg_str_rbrcpy(pending->path, path, sizeof(pending->path)); }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        if (frame != 0x0 && ldg_mem_dealloc(frame) != LDG_ERR_AOK) { LDG_ERRLOG_WARN("save: frame release failed"); }

        return ret;
    }

    pending->frame = frame;
    pending->len = frame_len;
    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_save_conf_wr(const crosstalk_game_settings_t *settings, uint8_t onboard, const char *path, uint8_t *io_buff)
{
    game_save_sect_t sects[GAME_SAVE_SECT_MAX] = LDG_ARR_ZERO_INIT;
    crosstalk_game_save_pending_t pending = LDG_STRUCT_ZERO_INIT;
    ldg_byte_t *settings_buff = 0x0;
    uint32_t settings_len = 0;
    uint32_t sect_cunt = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(settings == 0x0 || path == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    ret = crosstalk_game_settings_serialize(settings, 0x0, GAME_SAVE_SIZE_PROBE, &settings_len);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = ldg_mem_alloc((uint64_t)settings_len, (void **)&settings_buff);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = crosstalk_game_settings_serialize(settings, settings_buff, settings_len, &settings_len);
    if (ret == LDG_ERR_AOK) { ret = save_sect_add(sects, &sect_cunt, GAME_SAVE_SECT_SETTINGS, settings_buff, settings_len); }

    if (ret == LDG_ERR_AOK && onboard != 0)
    {
        sects[sect_cunt].borrowed = LDG_TRUTH_TRUE;
        ret = save_sect_add(sects, &sect_cunt, GAME_SAVE_SECT_ONBOARD, &onboard, (uint32_t)sizeof(onboard));
    }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_mem_dealloc(settings_buff);
        return ret;
    }

    ret = save_sects_encode(sects, sect_cunt, GAME_SAVE_CONF_STEAM_ID_NONE, 0x0, GAME_SAVE_CONF_CREATED_NONE, GAME_SAVE_CONF_WORK_MS_NONE, path, &pending);
    if (ret == LDG_ERR_AOK) { ret = crosstalk_game_save_publish(&pending, io_buff, 0x0, LDG_TRUTH_TRUE); }

    if (pending.frame != 0x0 && ldg_mem_dealloc(pending.frame) != LDG_ERR_AOK) { LDG_ERRLOG_WARN("save: settings frame release failed"); }

    return ret;
}

uint32_t crosstalk_game_save_prepare(const crosstalk_game_last_state_t *state, const crosstalk_game_credit_ctx_t *credit, uint64_t author_steam_id, const char *author_name, uint64_t created_epoch_ms, uint64_t bench_ms_total, uint64_t sim_ms_total, const crosstalk_game_save_editor_sect_t *editor_sects, uint32_t editor_sect_cunt, const char *path, crosstalk_game_save_pending_t *pending)
{
    game_save_sect_t sects[GAME_SAVE_SECT_MAX] = LDG_ARR_ZERO_INIT;
    uint32_t sect_cunt = 0;
    uint32_t idx = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(path == 0x0 || pending == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    {
        game_save_bench_stats_t bench = LDG_STRUCT_ZERO_INIT;
        ldg_byte_t *bench_buff = 0x0;

        bench.bench_ms = bench_ms_total;
        bench.sim_ms = sim_ms_total;

        ret = ldg_mem_alloc((uint64_t)sizeof(bench), (void **)&bench_buff);
        if (ret == LDG_ERR_AOK)
        {
            memcpy(bench_buff, &bench, sizeof(bench));
            ret = save_sect_add(sects, &sect_cunt, GAME_SAVE_SECT_BENCH, bench_buff, (uint32_t)sizeof(bench));
        }

        if (ret != LDG_ERR_AOK && bench_buff != 0x0) { ldg_mem_dealloc(bench_buff); }
    }

    if (ret == LDG_ERR_AOK && state != 0x0)
    {
        ldg_byte_t *state_buff = 0x0;
        uint32_t state_len = 0;
        ret = crosstalk_game_last_state_serialize(state, 0x0, GAME_SAVE_SIZE_PROBE, &state_len);
        if (ret == LDG_ERR_AOK && state_len > 0) { ret = ldg_mem_alloc((uint64_t)state_len, (void **)&state_buff); }

        if (ret == LDG_ERR_AOK && state_buff != 0x0) { ret = crosstalk_game_last_state_serialize(state, state_buff, state_len, &state_len); }

        if (ret == LDG_ERR_AOK && state_buff != 0x0) { ret = save_sect_add(sects, &sect_cunt, GAME_SAVE_SECT_LASTSTAT, state_buff, state_len); }

        if (ret != LDG_ERR_AOK && state_buff != 0x0) { ldg_mem_dealloc(state_buff); }
    }

    if (ret == LDG_ERR_AOK && credit != 0x0)
    {
        ldg_byte_t *credit_buff = 0x0;
        uint32_t credit_len = 0;
        ret = crosstalk_game_credit_serialize(credit, 0x0, GAME_SAVE_SIZE_PROBE, &credit_len);
        if (ret == LDG_ERR_AOK && credit_len > 0) { ret = ldg_mem_alloc((uint64_t)credit_len, (void **)&credit_buff); }

        if (ret == LDG_ERR_AOK && credit_buff != 0x0) { ret = crosstalk_game_credit_serialize(credit, credit_buff, credit_len, &credit_len); }

        if (ret == LDG_ERR_AOK && credit_buff != 0x0) { ret = save_sect_add(sects, &sect_cunt, GAME_SAVE_SECT_CREDIT, credit_buff, credit_len); }

        if (ret != LDG_ERR_AOK && credit_buff != 0x0) { ldg_mem_dealloc(credit_buff); }
    }

    if (ret == LDG_ERR_AOK && editor_sect_cunt != 0 && editor_sects == 0x0) { ret = LDG_ERR_FUNC_ARG_NULL; }

    if (ret == LDG_ERR_AOK && editor_sects != 0x0)
    {
        for (idx = 0; idx < editor_sect_cunt; idx++)
        {
            game_save_sect_stats_t stats = LDG_STRUCT_ZERO_INIT;
            ldg_byte_t *editor_buff = 0x0;
            uint32_t editor_len = 0;

            if (editor_sects[idx].blob_len == 0) { continue; }

            if (LDG_UNLIKELY(editor_sects[idx].blob == 0x0 || editor_sects[idx].name == 0x0)) { ret = LDG_ERR_FUNC_ARG_NULL; break; }

            stats.work_ms = editor_sects[idx].work_ms;
            stats.last_active_epoch_ms = ldg_time_epoch_ms_get();
            if (LDG_UNLIKELY(editor_sects[idx].blob_len > LDG_EMIEMI_MAX_PAYLOAD - sizeof(stats))) { ret = LDG_ERR_RANGE; break; }

            editor_len = (uint32_t)sizeof(stats) + editor_sects[idx].blob_len;
            ret = ldg_mem_alloc((uint64_t)editor_len, (void **)&editor_buff);
            if (ret == LDG_ERR_AOK)
            {
                memcpy(editor_buff, &stats, sizeof(stats));
                memcpy(editor_buff + sizeof(stats), editor_sects[idx].blob, editor_sects[idx].blob_len);
                ret = save_sect_add(sects, &sect_cunt, editor_sects[idx].name, editor_buff, editor_len);
            }

            if (ret != LDG_ERR_AOK)
            {
                if (editor_buff != 0x0) { ldg_mem_dealloc(editor_buff); }

                break;
            }
        }
    }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        save_sects_free(sects, sect_cunt);
        return ret;
    }

    return save_sects_encode(sects, sect_cunt, author_steam_id, author_name, created_epoch_ms, bench_ms_total, path, pending);
}

static uint32_t save_payload_sect_rd(const ldg_byte_t *payload, ldg_dword_t payload_len, crosstalk_game_settings_t *out_settings, uint8_t *out_settings_present, crosstalk_game_last_state_t *out_state, uint8_t *out_state_present, crosstalk_game_credit_ctx_t *out_credit, uint64_t *out_author_steam_id, char *out_author_name, uint32_t author_name_cap, uint64_t *out_created_epoch_ms, uint64_t *out_ld_ms_total, uint64_t *out_sim_ms_total)
{
    game_save_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    const ldg_byte_t *data = 0x0;
    uint32_t len = 0;
    uint8_t found = 0;
    uint32_t ret = 0;

    ret = save_hdr_parse(payload, payload_len, &hdr);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "crosstalk: save hdr rejected; err: %u32; payload_len: %u32", ret, payload_len);
        return ret;
    }

    if (out_author_steam_id != 0x0) { *out_author_steam_id = hdr.author_steam_id; }

    if (out_created_epoch_ms != 0x0) { *out_created_epoch_ms = hdr.created_epoch_ms; }

    if (out_author_name != 0x0 && author_name_cap > 0)
    {
        hdr.author[sizeof(hdr.author) - LDG_STR_TERM_SIZE] = LDG_STR_TERM;
        ret = ldg_str_rbrcpy(out_author_name, hdr.author, (uint64_t)author_name_cap);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_STR_TRUNC)) { return ret; }
    }

    ret = save_sect_find(payload, payload_len, GAME_SAVE_SECT_BENCH, &data, &len);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (LDG_UNLIKELY(len != (uint32_t)sizeof(game_save_bench_stats_t))) { return LDG_ERR_IO_FMT; }

    {
        game_save_bench_stats_t bench = LDG_STRUCT_ZERO_INIT;

        memcpy(&bench, data, sizeof(bench));
        if (out_ld_ms_total != 0x0) { *out_ld_ms_total = bench.bench_ms; }

        if (out_sim_ms_total != 0x0) { *out_sim_ms_total = bench.sim_ms; }
    }

    found = 0;
    ret = save_sect_find(payload, payload_len, GAME_SAVE_SECT_SETTINGS, &data, &len);
    if (ret == LDG_ERR_AOK) { found = LDG_TRUTH_TRUE; }
    else if (LDG_UNLIKELY(ret != LDG_ERR_NOT_FOUND)) { return ret; }

    if (found == LDG_TRUTH_TRUE && out_settings != 0x0 && out_settings_present != 0x0)
    {
        ret = crosstalk_game_settings_deserialize(out_settings, data, len);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

        *out_settings_present = LDG_TRUTH_TRUE;
    }

    found = 0;
    ret = save_sect_find(payload, payload_len, GAME_SAVE_SECT_LASTSTAT, &data, &len);
    if (ret == LDG_ERR_AOK) { found = LDG_TRUTH_TRUE; }
    else if (LDG_UNLIKELY(ret != LDG_ERR_NOT_FOUND)) { return ret; }

    if (found == LDG_TRUTH_TRUE && out_state != 0x0 && out_state_present != 0x0 && len > 0) { if (crosstalk_game_last_state_deserialize(out_state, data, len) == LDG_ERR_AOK) { *out_state_present = LDG_TRUTH_TRUE; } }

    if (out_credit != 0x0)
    {
        ret = crosstalk_game_credit_init(out_credit);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

        ret = save_sect_find(payload, payload_len, GAME_SAVE_SECT_CREDIT, &data, &len);
        if (ret == LDG_ERR_AOK && len > 0)
        {
            ret = crosstalk_game_credit_deserialize(out_credit, data, len);
            if (ret != LDG_ERR_AOK)
            {
                ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "crosstalk: save credit sect rejected; err: %u32; len: %u32", ret, len);
                ret = crosstalk_game_credit_init(out_credit);
                if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }
            }
        }
        else if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_NOT_FOUND)) { return ret; }
    }

    return LDG_ERR_AOK;
}

static uint8_t save_sect_name_eq_is(const char *desc_name, const char *name)
{
    char key[GAME_SAVE_SECT_NAME_CAP] = LDG_ARR_ZERO_INIT;
    uint64_t name_len = 0;

    if (LDG_UNLIKELY(desc_name == 0x0 || name == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    name_len = strlen(name);
    if (name_len > (uint64_t)sizeof(key)) { return LDG_TRUTH_FALSE; }

    memcpy(key, name, name_len);
    return memcmp(desc_name, key, sizeof(key)) == 0x0 ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
}

static uint32_t save_editors_append(char *out, uint32_t cap, const char *name)
{
    uint64_t used = 0;
    uint32_t at = 0;

    if (LDG_UNLIKELY(out == 0x0 || name == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(cap == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

    used = strlen(out);
    if (used > 0)
    {
        if (LDG_UNLIKELY(used + LDG_STR_TERM_SIZE >= (uint64_t)cap)) { return LDG_ERR_STR_TRUNC; }

        out[used] = ' ';
        used++;
        out[used] = LDG_STR_TERM;
    }

    for (at = 0; at < (uint32_t)GAME_SAVE_SECT_NAME_CAP && name[at] != LDG_STR_TERM; at++)
    {
        char low = name[at];

        if (low >= 'A' && low <= 'Z') { low = (char)(low + ('a' - 'A')); }

        if (LDG_UNLIKELY(used + LDG_STR_TERM_SIZE >= (uint64_t)cap)) { break; }

        out[used] = low;
        used++;
    }

    out[used] = LDG_STR_TERM;
    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_save_meta_rd(const char *path, char *out_author_name, uint32_t author_name_cap, uint64_t *out_created_epoch_ms, char *out_editors, uint32_t editors_cap)
{
    game_save_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    ldg_io_info_t st = LDG_STRUCT_ZERO_INIT;
    ldg_io_file_t *file = 0x0;
    uint64_t payload_len_disk = 0;
    uint64_t bytes_rd = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(path == 0x0 || out_author_name == 0x0 || out_created_epoch_ms == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(author_name_cap == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

    out_author_name[0] = LDG_STR_TERM;
    *out_created_epoch_ms = 0;

    if (out_editors != 0x0 && editors_cap > 0) { out_editors[0] = LDG_STR_TERM; }

    ret = ldg_io_path_info_get(path, &st);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (LDG_UNLIKELY(st.size < (uint64_t)LDG_EMIEMI_OVERHEAD + (uint64_t)sizeof(hdr))) { return LDG_ERR_IO_FMT; }

    payload_len_disk = st.size - (uint64_t)LDG_EMIEMI_OVERHEAD;

    ret = ldg_io_file_open(path, LDG_IO_RD_ONLY, GAME_SAVE_FILE_MODE, &file);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = ldg_io_file_seek(file, (uint64_t)LDG_EMIEMI_HDR_LEN, LDG_IO_SEEK_START);
    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_rd(file, &hdr, (uint64_t)sizeof(hdr), &bytes_rd); }

    if (ret == LDG_ERR_AOK && bytes_rd != (uint64_t)sizeof(hdr)) { ret = LDG_ERR_IO_RD; }

    if (ret == LDG_ERR_AOK && (hdr.magic[0] != 'X' || hdr.magic[1] != 'T' || hdr.magic[2] != 'L' || hdr.magic[3] != 'K')) { ret = LDG_ERR_INVALID; }

    if (ret == LDG_ERR_AOK && hdr.revision != GAME_SAVE_REVISION) { ret = LDG_ERR_UNSUPPORTED; }

    if (ret == LDG_ERR_AOK && (hdr.sect_cunt > GAME_SAVE_SECT_MAX || hdr.sect_table_off < (uint32_t)sizeof(hdr) || (uint64_t)hdr.sect_table_off + (uint64_t)hdr.sect_cunt * (uint64_t)sizeof(game_save_sect_desc_t) != payload_len_disk)) { ret = LDG_ERR_IO_FMT; }

    if (ret == LDG_ERR_AOK && out_editors != 0x0)
    {
        game_save_sect_desc_t descs[GAME_SAVE_SECT_MAX] = LDG_ARR_ZERO_INIT;
        uint64_t table_bytes = (uint64_t)hdr.sect_cunt * (uint64_t)sizeof(game_save_sect_desc_t);
        uint32_t idx = 0;

        ret = ldg_io_file_seek(file, (uint64_t)LDG_EMIEMI_HDR_LEN + (uint64_t)hdr.sect_table_off, LDG_IO_SEEK_START);
        if (ret == LDG_ERR_AOK) { ret = ldg_io_file_rd(file, descs, table_bytes, &bytes_rd); }

        if (ret == LDG_ERR_AOK && bytes_rd != table_bytes) { ret = LDG_ERR_IO_RD; }

        if (ret == LDG_ERR_AOK)
        {
            for (idx = 0; idx < hdr.sect_cunt; idx++)
            {
                uint8_t game_hit = LDG_TRUTH_FALSE;

                if (save_sect_name_eq_is(descs[idx].name, GAME_SAVE_SECT_BENCH) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_MUSIC) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_RE) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, GAME_SAVE_SECT_SETTINGS) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, GAME_SAVE_SECT_LASTSTAT) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, GAME_SAVE_SECT_CREDIT) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_LAYOUT) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_SCRIPT) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_CALC) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_TERM) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (save_sect_name_eq_is(descs[idx].name, CROSSTALK_GAME_SAVE_SECT_CRT) == LDG_TRUTH_TRUE) { game_hit = LDG_TRUTH_TRUE; }

                if (editors_cap > 0 && game_hit != LDG_TRUTH_TRUE && descs[idx].len > 0) { if (save_editors_append(out_editors, editors_cap, descs[idx].name) != LDG_ERR_AOK) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "save editors text truncated"); } }
            }
        }
    }

    if (ldg_io_file_close(file) != LDG_ERR_AOK) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "save meta close failed"); }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    hdr.author[sizeof(hdr.author) - LDG_STR_TERM_SIZE] = LDG_STR_TERM;
    *out_created_epoch_ms = hdr.created_epoch_ms;

    return ldg_str_rbrcpy(out_author_name, hdr.author, (uint64_t)author_name_cap);
}

uint32_t crosstalk_game_save_editor_sect_rd(const char *path, const char *name, uint8_t *buff, uint32_t cap, uint32_t *out_len)
{
    game_save_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    game_save_sect_desc_t descs[GAME_SAVE_SECT_MAX] = LDG_ARR_ZERO_INIT;
    char key[GAME_SAVE_SECT_NAME_CAP] = LDG_ARR_ZERO_INIT;
    ldg_io_info_t st = LDG_STRUCT_ZERO_INIT;
    ldg_io_file_t *file = 0x0;
    uint64_t payload_len_disk = 0;
    uint64_t table_bytes = 0;
    uint64_t name_len = 0;
    uint64_t bytes_rd = 0;
    uint32_t blob_len = 0;
    uint32_t blob_off = 0;
    uint32_t idx = 0;
    uint8_t found = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(path == 0x0 || name == 0x0 || out_len == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_len = 0;

    name_len = strlen(name);
    if (LDG_UNLIKELY(name_len > (uint64_t)sizeof(key))) { return LDG_ERR_FUNC_ARG_INVALID; }

    memcpy(key, name, name_len);

    ret = ldg_io_path_info_get(path, &st);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (LDG_UNLIKELY(st.size < (uint64_t)LDG_EMIEMI_OVERHEAD + (uint64_t)sizeof(hdr))) { return LDG_ERR_IO_FMT; }

    payload_len_disk = st.size - (uint64_t)LDG_EMIEMI_OVERHEAD;

    ret = ldg_io_file_open(path, LDG_IO_RD_ONLY, GAME_SAVE_FILE_MODE, &file);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = ldg_io_file_seek(file, (uint64_t)LDG_EMIEMI_HDR_LEN, LDG_IO_SEEK_START);
    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_rd(file, &hdr, (uint64_t)sizeof(hdr), &bytes_rd); }

    if (ret == LDG_ERR_AOK && bytes_rd != (uint64_t)sizeof(hdr)) { ret = LDG_ERR_IO_RD; }

    if (ret == LDG_ERR_AOK && (hdr.magic[0] != 'X' || hdr.magic[1] != 'T' || hdr.magic[2] != 'L' || hdr.magic[3] != 'K')) { ret = LDG_ERR_INVALID; }

    if (ret == LDG_ERR_AOK && hdr.revision != GAME_SAVE_REVISION) { ret = LDG_ERR_UNSUPPORTED; }

    if (ret == LDG_ERR_AOK && (hdr.sect_cunt > GAME_SAVE_SECT_MAX || hdr.sect_table_off < (uint32_t)sizeof(hdr) || (uint64_t)hdr.sect_table_off + (uint64_t)hdr.sect_cunt * (uint64_t)sizeof(game_save_sect_desc_t) != payload_len_disk)) { ret = LDG_ERR_IO_FMT; }

    if (ret == LDG_ERR_AOK)
    {
        table_bytes = (uint64_t)hdr.sect_cunt * (uint64_t)sizeof(game_save_sect_desc_t);
        ret = ldg_io_file_seek(file, (uint64_t)LDG_EMIEMI_HDR_LEN + (uint64_t)hdr.sect_table_off, LDG_IO_SEEK_START);
        if (ret == LDG_ERR_AOK) { ret = ldg_io_file_rd(file, descs, table_bytes, &bytes_rd); }

        if (ret == LDG_ERR_AOK && bytes_rd != table_bytes) { ret = LDG_ERR_IO_RD; }
    }

    if (ret == LDG_ERR_AOK)
    {
        for (idx = 0; idx < hdr.sect_cunt; idx++)
        {
            if (memcmp(descs[idx].name, key, sizeof(key)) != 0x0) { continue; }

            if (descs[idx].len < (uint32_t)sizeof(game_save_sect_stats_t))
            {
                ret = LDG_ERR_IO_FMT;
                break;
            }

            blob_len = descs[idx].len - (uint32_t)sizeof(game_save_sect_stats_t);
            blob_off = descs[idx].off + (uint32_t)sizeof(game_save_sect_stats_t);
            found = LDG_TRUTH_TRUE;
            break;
        }

        if (ret == LDG_ERR_AOK && found != LDG_TRUTH_TRUE) { ret = LDG_ERR_NOT_FOUND; }
    }

    if (ret == LDG_ERR_AOK && buff != 0x0 && blob_len > 0)
    {
        if (cap < blob_len) { ret = LDG_ERR_BOUNDS; }

        if (ret == LDG_ERR_AOK) { ret = ldg_io_file_seek(file, (uint64_t)LDG_EMIEMI_HDR_LEN + (uint64_t)blob_off, LDG_IO_SEEK_START); }

        if (ret == LDG_ERR_AOK) { ret = ldg_io_file_rd(file, buff, (uint64_t)blob_len, &bytes_rd); }

        if (ret == LDG_ERR_AOK && bytes_rd != (uint64_t)blob_len) { ret = LDG_ERR_IO_RD; }
    }

    if (ldg_io_file_close(file) != LDG_ERR_AOK) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "save editor sect close failed"); }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    *out_len = blob_len;
    return LDG_ERR_AOK;
}

uint32_t crosstalk_game_save_rd(const char *path, crosstalk_game_settings_t *out_settings, uint8_t *out_settings_present, crosstalk_game_last_state_t *out_state, uint8_t *out_state_present, crosstalk_game_credit_ctx_t *out_credit, uint64_t *out_author_steam_id, char *out_author_name, uint32_t author_name_cap, uint64_t *out_created_epoch_ms, uint64_t *out_ld_ms_total, uint64_t *out_sim_ms_total)
{
    ldg_io_info_t st = LDG_STRUCT_ZERO_INIT;
    ldg_io_file_t *file = 0x0;
    ldg_byte_t *frame = 0x0;
    const ldg_byte_t *payload = 0x0;
    uint64_t bytes_rd = 0;
    uint32_t frame_len = 0;
    ldg_dword_t payload_len = 0;
    ldg_dword_t checksum = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(path == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (out_settings_present != 0x0) { *out_settings_present = 0; }

    if (out_state_present != 0x0) { *out_state_present = 0; }

    ret = ldg_io_path_info_get(path, &st);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (LDG_UNLIKELY(st.size == 0)) { return LDG_ERR_IO_RD; }

    frame_len = (uint32_t)st.size;
    ret = ldg_mem_alloc((uint64_t)frame_len, (void **)&frame);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = ldg_io_file_open(path, LDG_IO_RD_ONLY, GAME_SAVE_FILE_MODE, &file);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_mem_dealloc(frame);
        return ret;
    }

    ret = ldg_io_file_rd(file, frame, (uint64_t)frame_len, &bytes_rd);
    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_close(file); }
    else { ldg_io_file_close(file); }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_mem_dealloc(frame);
        return ret;
    }

    if (LDG_UNLIKELY(bytes_rd != (uint64_t)frame_len))
    {
        ldg_mem_dealloc(frame);
        return LDG_ERR_IO_RD;
    }

    ret = ldg_emiemi_decode(frame, frame_len, &payload, &payload_len, &checksum);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "crosstalk: save frame decode failed; err: %u32; frame_len: %u32", ret, frame_len);
        ldg_mem_dealloc(frame);
        return ret;
    }

    ret = save_payload_sect_rd(payload, payload_len, out_settings, out_settings_present, out_state, out_state_present, out_credit, out_author_steam_id, out_author_name, author_name_cap, out_created_epoch_ms, out_ld_ms_total, out_sim_ms_total);
    ldg_mem_dealloc(frame);
    return ret;
}

uint32_t crosstalk_game_save_settings_rd(const char *path, crosstalk_game_settings_t *out_settings, uint8_t *out_present, uint8_t *out_onboard)
{
    ldg_io_info_t st = LDG_STRUCT_ZERO_INIT;
    ldg_io_file_t *file = 0x0;
    ldg_byte_t *frame = 0x0;
    const ldg_byte_t *payload = 0x0;
    uint64_t bytes_rd = 0;
    uint32_t frame_len = 0;
    ldg_dword_t payload_len = 0;
    ldg_dword_t checksum = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(path == 0x0 || out_settings == 0x0 || out_present == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_present = 0;
    if (out_onboard != 0x0) { *out_onboard = 0; }

    ret = ldg_io_path_info_get(path, &st);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    if (LDG_UNLIKELY(st.size == 0)) { return LDG_ERR_IO_RD; }

    frame_len = (uint32_t)st.size;
    ret = ldg_mem_alloc((uint64_t)frame_len, (void **)&frame);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { return ret; }

    ret = ldg_io_file_open(path, LDG_IO_RD_ONLY, GAME_SAVE_FILE_MODE, &file);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_mem_dealloc(frame);
        return ret;
    }

    ret = ldg_io_file_rd(file, frame, (uint64_t)frame_len, &bytes_rd);
    if (ret == LDG_ERR_AOK) { ret = ldg_io_file_close(file); }
    else { ldg_io_file_close(file); }

    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_mem_dealloc(frame);
        return ret;
    }

    if (LDG_UNLIKELY(bytes_rd != (uint64_t)frame_len))
    {
        ldg_mem_dealloc(frame);
        return LDG_ERR_IO_RD;
    }

    ret = ldg_emiemi_decode(frame, frame_len, &payload, &payload_len, &checksum);
    if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
    {
        ldg_mem_dealloc(frame);
        return ret;
    }

    {
        game_save_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
        const ldg_byte_t *data = 0x0;
        uint32_t len = 0;

        ret = save_hdr_parse(payload, payload_len, &hdr);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK))
        {
            ldg_mem_dealloc(frame);
            return ret;
        }

        if (out_onboard != 0x0)
        {
            ret = save_sect_find(payload, payload_len, GAME_SAVE_SECT_ONBOARD, &data, &len);
            if (ret == LDG_ERR_AOK) { if (LDG_UNLIKELY(len != sizeof(*out_onboard))) { ret = LDG_ERR_IO_FMT; }
                else { *out_onboard = *data; } }

            if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_NOT_FOUND))
            {
                ldg_mem_dealloc(frame);
                return ret;
            }
        }

        ret = save_sect_find(payload, payload_len, GAME_SAVE_SECT_SETTINGS, &data, &len);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_NOT_FOUND))
        {
            ldg_mem_dealloc(frame);
            return ret;
        }

        if (ret == LDG_ERR_AOK)
        {
            ret = crosstalk_game_settings_deserialize(out_settings, data, len);
            if (ret == LDG_ERR_AOK) { *out_present = LDG_TRUTH_TRUE; }
        }

        if (LDG_UNLIKELY(ret != LDG_ERR_AOK && ret != LDG_ERR_NOT_FOUND))
        {
            ldg_mem_dealloc(frame);
            return ret;
        }
    }

    ldg_mem_dealloc(frame);
    return LDG_ERR_AOK;
}
