#include <stdint.h>

#include <dangling/core/err.h>
#include <dangling/core/macros.h>
#include <dangling/io/hid.h>
#include <dangling/io/serial.h>
#include <dangling/logging/logging.h>
#include <dangling/mem/cpy.h>
#include <dangling/parse/parse.h>
#include <dangling/str/str.h>
#include <dangling/thread/sync.h>

#include "core/log.h"
#include "net/devreg/devreg.h"
#include "net/wire.h"

#define DEVREG_SCAN_PERIOD 1000
#define DEVREG_LIST_PERIOD 30000
#define DEVREG_SERVE_RD_MAX 32
#define DEVREG_DIR_RX 0
#define DEVREG_DIR_TX 1
#define DEVREG_TGT_ALL 0
#define DEVREG_REQ_NONE 0

typedef struct devreg_wire_list_hdr
{
    uint64_t tgt;
    uint32_t cunt;
    uint32_t pudding;
} devreg_wire_list_hdr_t;

typedef struct devreg_wire_open
{
    uint64_t tgt;
    uint32_t id;
    uint32_t link;
    uint32_t res;
    uint32_t pudding;
} devreg_wire_open_t;

typedef struct devreg_wire_data_hdr
{
    uint64_t tgt;
    uint32_t id;
    uint32_t link;
    uint32_t dir;
    uint32_t len;
} devreg_wire_data_hdr_t;

typedef struct devreg_wire_control_hdr
{
    uint64_t tgt;
    uint32_t id;
    uint32_t link;
    uint32_t req;
    uint32_t op;
    uint32_t res;
    uint32_t len;
} devreg_wire_control_hdr_t;

static uint32_t devreg_send(crosstalk_net_devreg_t *devreg, uint8_t kind, uint32_t len)
{
    uint32_t res = 0;

    res = crosstalk_net_wire_send(devreg->net, kind, devreg->wire_buff, len, CROSSTALK_NET_WIRE_RELIABLE);
    if (res == LDG_ERR_NOT_INIT) { return LDG_ERR_AOK; }

    return res;
}

static uint32_t devreg_open_send(crosstalk_net_devreg_t *devreg, uint8_t kind, uint64_t tgt, uint32_t id, uint32_t link, uint32_t res_val)
{
    devreg_wire_open_t msg = LDG_STRUCT_ZERO_INIT;
    uint32_t res = 0;

    msg.tgt = tgt;
    msg.id = id;
    msg.link = link;
    msg.res = res_val;

    res = ldg_mem_cpy(devreg->wire_buff, &msg, (uint64_t)sizeof(msg));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return devreg_send(devreg, kind, (uint32_t)sizeof(msg));
}

static uint32_t devreg_event_push(crosstalk_net_devreg_t *devreg, const crosstalk_net_devreg_info_t *info, uint64_t peer, uint32_t kind)
{
    crosstalk_net_devreg_event_t *event = 0x0;

    if (devreg->event_cunt >= (uint32_t)CROSSTALK_NET_DEVREG_EVENT_CAP) { return LDG_ERR_FULL; }

    event = &devreg->event[devreg->event_cunt];
    event->info = *info;
    event->peer = peer;
    event->kind = kind;
    devreg->event_cunt++;

    return LDG_ERR_AOK;
}

static uint8_t devreg_peer_present_is(const crosstalk_net_devreg_t *devreg, uint64_t peer)
{
    const crosstalk_net_libresteam_lobby_member_t *member = 0x0;
    uint32_t cunt = 0;
    uint32_t idx = 0;

    cunt = crosstalk_net_libresteam_lobby_member_cunt_get(devreg->net);

    for (idx = 0; idx < cunt; idx++)
    {
        member = crosstalk_net_libresteam_lobby_member_get(devreg->net, idx);
        if (member != 0x0 && member->user_id == peer) { return LDG_TRUTH_TRUE; }
    }

    return LDG_TRUTH_FALSE;
}

static uint32_t devreg_link_alloc(crosstalk_net_devreg_t *devreg, uint32_t *out)
{
    uint32_t idx = 0;
    uint32_t res = 0;

    *out = (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LINK_CAP; idx++)
    {
        if (devreg->link[idx].live == LDG_TRUTH_TRUE) { continue; }

        res = ldg_mem_zero(&devreg->link[idx], (uint64_t)sizeof(crosstalk_net_devreg_link_t));
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        devreg->link[idx].live = LDG_TRUTH_TRUE;
        devreg->link[idx].entry = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;
        devreg->link[idx].peer_link = (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE;
        *out = idx;

        return LDG_ERR_AOK;
    }

    return LDG_ERR_FULL;
}

static uint32_t devreg_local_find(const crosstalk_net_devreg_t *devreg, uint32_t id, uint32_t *out)
{
    uint32_t idx = 0;

    *out = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        if (devreg->local[idx].live != LDG_TRUTH_TRUE || devreg->local[idx].info.id != id) { continue; }

        *out = idx;

        return LDG_ERR_AOK;
    }

    return LDG_ERR_NOT_FOUND;
}

static uint32_t devreg_remote_find(const crosstalk_net_devreg_t *devreg, uint64_t owner, uint32_t id, uint32_t *out)
{
    uint32_t idx = 0;

    *out = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_REMOTE_CAP; idx++)
    {
        if (devreg->remote[idx].live != LDG_TRUTH_TRUE || devreg->remote[idx].info.owner != owner || devreg->remote[idx].info.id != id) { continue; }

        *out = idx;

        return LDG_ERR_AOK;
    }

    return LDG_ERR_NOT_FOUND;
}

static uint32_t devreg_served_find(const crosstalk_net_devreg_t *devreg, uint64_t peer, uint32_t id, uint32_t *out)
{
    uint32_t idx = 0;

    *out = (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LINK_CAP; idx++)
    {
        if (devreg->link[idx].live != LDG_TRUTH_TRUE || devreg->link[idx].served != LDG_TRUTH_TRUE || devreg->link[idx].peer != peer || devreg->link[idx].info.id != id) { continue; }

        *out = idx;

        return LDG_ERR_AOK;
    }

    return LDG_ERR_NOT_FOUND;
}

static uint32_t devreg_consumer_get(crosstalk_net_devreg_t *devreg, uint64_t owner, uint32_t id, uint32_t link_idx, crosstalk_net_devreg_link_t **out)
{
    crosstalk_net_devreg_link_t *link = 0x0;

    *out = 0x0;

    if (LDG_UNLIKELY(link_idx >= (uint32_t)CROSSTALK_NET_DEVREG_LINK_CAP)) { return LDG_ERR_BOUNDS; }

    link = &devreg->link[link_idx];

    if (LDG_UNLIKELY(link->live != LDG_TRUTH_TRUE || link->served == LDG_TRUTH_TRUE || link->info.owner != owner || link->info.id != id)) { return LDG_ERR_NOT_FOUND; }

    *out = link;

    return LDG_ERR_AOK;
}

static uint32_t devreg_ring_put(uint8_t *ring, uint32_t *wr, uint32_t rd, const uint8_t *src, uint64_t len, uint64_t *out_put)
{
    uint64_t room = (uint64_t)CROSSTALK_NET_DEVREG_RING_CAP - (uint64_t)(*wr - rd);
    uint64_t cunt = len < room ? len : room;
    uint64_t idx = 0;

    for (idx = 0; idx < cunt; idx++) { ring[(*wr + (uint32_t)idx) & (uint32_t)CROSSTALK_NET_DEVREG_RING_MASK] = src[idx]; }

    *wr = *wr + (uint32_t)cunt;
    *out_put = cunt;

    return LDG_ERR_AOK;
}

static uint32_t devreg_ring_take(const uint8_t *ring, uint32_t *rd, uint32_t wr, uint8_t *dst, uint64_t cap, uint64_t *out_got)
{
    uint64_t avail = (uint64_t)(wr - *rd);
    uint64_t cunt = cap < avail ? cap : avail;
    uint64_t idx = 0;

    for (idx = 0; idx < cunt; idx++) { dst[idx] = ring[(*rd + (uint32_t)idx) & (uint32_t)CROSSTALK_NET_DEVREG_RING_MASK]; }

    *rd = *rd + (uint32_t)cunt;
    *out_got = cunt;

    return LDG_ERR_AOK;
}

static uint32_t devreg_entry_close(crosstalk_net_devreg_t *devreg, uint32_t entry_idx, uint8_t notify)
{
    crosstalk_net_devreg_entry_t *entry = &devreg->local[entry_idx];
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;
    uint32_t ret = LDG_ERR_AOK;

    if (entry->link == (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE) { return LDG_ERR_AOK; }

    link = &devreg->link[entry->link];

    if (entry->handle != 0x0) { ret = entry->ops.close(entry->user, entry->handle); }

    entry->handle = 0x0;
    entry->link = (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE;

    if (link->served != LDG_TRUTH_TRUE)
    {
        link->busted = LDG_TRUTH_TRUE;
        link->close_res = LDG_ERR_CLOSED;
        link->entry = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

        return ret;
    }

    link->live = LDG_TRUTH_FALSE;

    ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_INFO, "devreg: served close; id: %u32; peer: %u64; err: %u32", entry->info.id, link->peer, ret);

    if (devreg_event_push(devreg, &entry->info, link->peer, (uint32_t)CROSSTALK_NET_DEVREG_EVENT_CLOSE) != LDG_ERR_AOK) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: event queue full"); }

    if (notify != LDG_TRUTH_TRUE) { return ret; }

    res = devreg_open_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CLOSE, link->peer, link->info.id, link->peer_link, LDG_ERR_CLOSED);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

static uint32_t devreg_local_add(crosstalk_net_devreg_t *devreg, uint32_t kind, const char *name, const char *path, uint32_t *out)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    uint32_t idx = 0;
    uint32_t res = 0;

    *out = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        if (devreg->local[idx].live == LDG_TRUTH_TRUE) { continue; }

        entry = &devreg->local[idx];

        res = ldg_mem_zero(entry, (uint64_t)sizeof(crosstalk_net_devreg_entry_t));
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        res = ldg_str_rbrcpy(entry->info.name, name, (uint64_t)sizeof(entry->info.name));
        if (LDG_UNLIKELY(res != LDG_ERR_AOK && res != LDG_ERR_STR_TRUNC)) { return res; }

        res = ldg_str_rbrcpy(entry->info.path, path, (uint64_t)sizeof(entry->info.path));
        if (LDG_UNLIKELY(res != LDG_ERR_AOK && res != LDG_ERR_STR_TRUNC)) { return res; }

        entry->info.owner = (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL;
        entry->info.id = devreg->id_next;
        entry->info.kind = kind;
        entry->link = (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE;
        entry->serial.handle = (uint64_t)LDG_IO_SERIAL_HANDLE_NONE;
        entry->hid.handle = (uint64_t)LDG_IO_HID_HANDLE_NONE;
        entry->user = entry;
        entry->live = LDG_TRUTH_TRUE;
        entry->seen = LDG_TRUTH_TRUE;
        devreg->id_next++;
        devreg->list_dirty = LDG_TRUTH_TRUE;
        *out = idx;

        ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_INFO, "devreg: local add; id: %u32; kind: %u32; name: %.63s", entry->info.id, kind, entry->info.name);

        return LDG_ERR_AOK;
    }

    return LDG_ERR_FULL;
}

static uint32_t devreg_path_find(const crosstalk_net_devreg_t *devreg, uint32_t kind, const char *path, uint32_t *out)
{
    uint32_t idx = 0;

    *out = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        if (devreg->local[idx].live != LDG_TRUTH_TRUE || devreg->local[idx].info.kind != kind) { continue; }

        if (ldg_parse_streq_is(devreg->local[idx].info.path, path) != LDG_TRUTH_TRUE) { continue; }

        *out = idx;

        return LDG_ERR_AOK;
    }

    return LDG_ERR_NOT_FOUND;
}

static uint32_t devreg_serial_scan(crosstalk_net_devreg_t *devreg)
{
    uint64_t cunt = 0;
    uint64_t idx = 0;
    uint32_t at = 0;
    uint32_t res = 0;

    res = ldg_io_serial_port_list(devreg->serial_port, (uint64_t)LDG_IO_SERIAL_PORT_MAX, &cunt);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (cunt > (uint64_t)LDG_IO_SERIAL_PORT_MAX) { cunt = (uint64_t)LDG_IO_SERIAL_PORT_MAX; }

    for (idx = 0; idx < cunt; idx++)
    {
        res = devreg_path_find(devreg, (uint32_t)CROSSTALK_NET_DEVREG_KIND_SERIAL, devreg->serial_port[idx].path, &at);
        if (res == LDG_ERR_AOK)
        {
            devreg->local[at].seen = LDG_TRUTH_TRUE;
            continue;
        }

        res = devreg_local_add(devreg, (uint32_t)CROSSTALK_NET_DEVREG_KIND_SERIAL, devreg->serial_port[idx].path, devreg->serial_port[idx].path, &at);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        res = crosstalk_net_devreg_serial_ops_get(&devreg->local[at].ops);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_hid_scan(crosstalk_net_devreg_t *devreg)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    uint32_t cunt = 0;
    uint32_t idx = 0;
    uint32_t at = 0;
    uint32_t res = 0;

    res = ldg_io_hid_list(devreg->hid_info, (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP, &cunt);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK && res != LDG_ERR_FULL)) { return res; }

    if (cunt > (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP) { cunt = (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; }

    for (idx = 0; idx < cunt; idx++)
    {
        res = devreg_path_find(devreg, (uint32_t)CROSSTALK_NET_DEVREG_KIND_HID, devreg->hid_info[idx].path, &at);
        if (res == LDG_ERR_AOK)
        {
            devreg->local[at].seen = LDG_TRUTH_TRUE;
            continue;
        }

        res = devreg_local_add(devreg, (uint32_t)CROSSTALK_NET_DEVREG_KIND_HID, devreg->hid_info[idx].name, devreg->hid_info[idx].path, &at);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        entry = &devreg->local[at];
        entry->info.vid = devreg->hid_info[idx].vid;
        entry->info.pid = devreg->hid_info[idx].pid;
        entry->info.usage_page = devreg->hid_info[idx].usage_page;
        entry->info.usage = devreg->hid_info[idx].usage;

        res = crosstalk_net_devreg_hid_ops_get(&entry->ops);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_scan(crosstalk_net_devreg_t *devreg)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    uint32_t idx = 0;
    uint32_t res = 0;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++) { if (devreg->local[idx].info.kind != (uint32_t)CROSSTALK_NET_DEVREG_KIND_EXTENSION) { devreg->local[idx].seen = LDG_TRUTH_FALSE; } }

    res = devreg_serial_scan(devreg);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: serial scan failed; err: %u32", res); }

    res = devreg_hid_scan(devreg);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: hid scan failed; err: %u32", res); }

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        entry = &devreg->local[idx];
        if (entry->live != LDG_TRUTH_TRUE || entry->info.kind == (uint32_t)CROSSTALK_NET_DEVREG_KIND_EXTENSION || entry->seen == LDG_TRUTH_TRUE) { continue; }

        res = devreg_entry_close(devreg, idx, LDG_TRUTH_TRUE);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: departed close; id: %u32; err: %u32", entry->info.id, res); }

        entry->live = LDG_TRUTH_FALSE;
        devreg->list_dirty = LDG_TRUTH_TRUE;

        ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_INFO, "devreg: local depart; id: %u32; name: %.63s", entry->info.id, entry->info.name);
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_list_send(crosstalk_net_devreg_t *devreg)
{
    devreg_wire_list_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    uint64_t at = (uint64_t)sizeof(hdr);
    uint32_t idx = 0;
    uint32_t res = 0;

    hdr.tgt = (uint64_t)DEVREG_TGT_ALL;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        if (devreg->local[idx].live != LDG_TRUTH_TRUE) { continue; }

        res = ldg_mem_cpy(&devreg->wire_buff[at], &devreg->local[idx].info, (uint64_t)sizeof(crosstalk_net_devreg_info_t));
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        at = at + (uint64_t)sizeof(crosstalk_net_devreg_info_t);
        hdr.cunt++;
    }

    res = ldg_mem_cpy(devreg->wire_buff, &hdr, (uint64_t)sizeof(hdr));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return devreg_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_LIST, (uint32_t)at);
}

static uint32_t devreg_data_send(crosstalk_net_devreg_t *devreg, uint64_t tgt, uint32_t id, uint32_t link, uint32_t dir, uint32_t len)
{
    devreg_wire_data_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    uint32_t res = 0;

    hdr.tgt = tgt;
    hdr.id = id;
    hdr.link = link;
    hdr.dir = dir;
    hdr.len = len;

    res = ldg_mem_cpy(devreg->wire_buff, &hdr, (uint64_t)sizeof(hdr));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return devreg_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_DATA, (uint32_t)sizeof(hdr) + len);
}

static uint32_t devreg_control_send(crosstalk_net_devreg_t *devreg, uint8_t kind, const devreg_wire_control_hdr_t *hdr, const uint8_t *bytes)
{
    uint32_t res = 0;

    res = ldg_mem_cpy(devreg->wire_buff, hdr, (uint64_t)sizeof(devreg_wire_control_hdr_t));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (hdr->len != 0)
    {
        res = ldg_mem_cpy(&devreg->wire_buff[sizeof(devreg_wire_control_hdr_t)], bytes, (uint64_t)hdr->len);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    return devreg_send(devreg, kind, (uint32_t)sizeof(devreg_wire_control_hdr_t) + hdr->len);
}

static uint32_t devreg_served_pump(crosstalk_net_devreg_t *devreg, uint32_t link_idx)
{
    crosstalk_net_devreg_link_t *link = &devreg->link[link_idx];
    crosstalk_net_devreg_entry_t *entry = &devreg->local[link->entry];
    uint64_t got = 0;
    uint32_t round = 0;
    uint32_t res = 0;

    if (devreg_peer_present_is(devreg, link->peer) != LDG_TRUTH_TRUE) { return devreg_entry_close(devreg, link->entry, LDG_TRUTH_FALSE); }

    for (round = 0; round < (uint32_t)DEVREG_SERVE_RD_MAX; round++)
    {
        got = 0;

        res = entry->ops.rd(entry->user, entry->handle, &devreg->wire_buff[sizeof(devreg_wire_data_hdr_t)], (uint64_t)CROSSTALK_NET_DEVREG_CHUNK_CAP, &got);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return devreg_entry_close(devreg, link->entry, LDG_TRUTH_TRUE); }

        if (got == 0) { return LDG_ERR_AOK; }

        res = devreg_data_send(devreg, link->peer, link->info.id, link->peer_link, (uint32_t)DEVREG_DIR_RX, (uint32_t)got);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_consumer_pump(crosstalk_net_devreg_t *devreg, uint32_t link_idx)
{
    crosstalk_net_devreg_link_t *link = &devreg->link[link_idx];
    devreg_wire_control_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    uint64_t got = 0;
    uint32_t res = 0;

    if (link->close_send == LDG_TRUTH_TRUE)
    {
        link->live = LDG_TRUTH_FALSE;

        if (link->busted == LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

        return devreg_open_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CLOSE, link->info.owner, link->info.id, link_idx, LDG_ERR_AOK);
    }

    if (link->busted == LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    if (devreg_peer_present_is(devreg, link->info.owner) != LDG_TRUTH_TRUE)
    {
        link->busted = LDG_TRUTH_TRUE;
        link->close_res = LDG_ERR_CLOSED;

        return LDG_ERR_AOK;
    }

    if (link->open_send == LDG_TRUTH_TRUE)
    {
        link->open_send = LDG_TRUTH_FALSE;

        res = devreg_open_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_OPEN, link->info.owner, link->info.id, link_idx, LDG_ERR_AOK);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    if (link->open_pending == LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    while (link->tx_wr != link->tx_rd)
    {
        res = devreg_ring_take(link->tx, &link->tx_rd, link->tx_wr, &devreg->wire_buff[sizeof(devreg_wire_data_hdr_t)], (uint64_t)CROSSTALK_NET_DEVREG_CHUNK_CAP, &got);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        res = devreg_data_send(devreg, link->info.owner, link->info.id, link_idx, (uint32_t)DEVREG_DIR_TX, (uint32_t)got);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    if (link->req_send != LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    link->req_send = LDG_TRUTH_FALSE;
    hdr.tgt = link->info.owner;
    hdr.id = link->info.id;
    hdr.link = link_idx;
    hdr.req = link->req;
    hdr.op = link->req_op;
    hdr.len = link->req_len;

    return devreg_control_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CONTROL, &hdr, link->req_in);
}

static uint32_t devreg_remote_prune(crosstalk_net_devreg_t *devreg)
{
    uint32_t idx = 0;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_REMOTE_CAP; idx++)
    {
        if (devreg->remote[idx].live != LDG_TRUTH_TRUE) { continue; }

        if (devreg_peer_present_is(devreg, devreg->remote[idx].info.owner) == LDG_TRUTH_TRUE) { continue; }

        devreg->remote[idx].live = LDG_TRUTH_FALSE;
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_tick_run(crosstalk_net_devreg_t *devreg, uint64_t now)
{
    uint32_t idx = 0;
    uint32_t res = 0;

    devreg->now = now;

    if (now - devreg->scan_at >= (uint64_t)DEVREG_SCAN_PERIOD)
    {
        devreg->scan_at = now;

        res = devreg_scan(devreg);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        res = devreg_remote_prune(devreg);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        if (crosstalk_net_libresteam_lobby_member_cunt_get(devreg->net) != devreg->member_cunt)
        {
            devreg->member_cunt = crosstalk_net_libresteam_lobby_member_cunt_get(devreg->net);
            devreg->list_dirty = LDG_TRUTH_TRUE;
        }
    }

    if (devreg->list_dirty == LDG_TRUTH_TRUE || now - devreg->list_at >= (uint64_t)DEVREG_LIST_PERIOD)
    {
        devreg->list_at = now;

        res = devreg_list_send(devreg);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        devreg->list_dirty = LDG_TRUTH_FALSE;
    }

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LINK_CAP; idx++)
    {
        if (devreg->link[idx].live != LDG_TRUTH_TRUE) { continue; }

        res = LDG_ERR_AOK;

        if (devreg->link[idx].served == LDG_TRUTH_TRUE) { res = devreg_served_pump(devreg, idx); }
        else if (devreg->link[idx].info.owner != (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL) { res = devreg_consumer_pump(devreg, idx); }

        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: pump failed; link: %u32; err: %u32", idx, res); }
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_list_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const uint8_t *payload, uint32_t len)
{
    devreg_wire_list_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    crosstalk_net_devreg_remote_t *remote = 0x0;
    uint64_t at = (uint64_t)sizeof(hdr);
    uint32_t idx = 0;
    uint32_t slot = 0;
    uint32_t res = 0;

    if (LDG_UNLIKELY(len < (uint32_t)sizeof(hdr))) { return LDG_ERR_FUNC_ARG_INVALID; }

    res = ldg_mem_cpy(&hdr, payload, (uint64_t)sizeof(hdr));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY((uint64_t)len != (uint64_t)sizeof(hdr) + (uint64_t)hdr.cunt * (uint64_t)sizeof(crosstalk_net_devreg_info_t))) { return LDG_ERR_BOUNDS; }

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_REMOTE_CAP; idx++) { if (devreg->remote[idx].info.owner == sender) { devreg->remote[idx].live = LDG_TRUTH_FALSE; } }

    for (idx = 0; idx < hdr.cunt; idx++)
    {
        for (slot = 0; slot < (uint32_t)CROSSTALK_NET_DEVREG_REMOTE_CAP && devreg->remote[slot].live == LDG_TRUTH_TRUE; slot++) {}

        if (LDG_UNLIKELY(slot == (uint32_t)CROSSTALK_NET_DEVREG_REMOTE_CAP)) { return LDG_ERR_FULL; }

        remote = &devreg->remote[slot];

        res = ldg_mem_cpy(&remote->info, &payload[at], (uint64_t)sizeof(crosstalk_net_devreg_info_t));
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        remote->info.name[CROSSTALK_NET_DEVREG_NAME_CAP - LDG_STR_TERM_SIZE] = LDG_STR_TERM;
        remote->info.path[CROSSTALK_NET_DEVREG_PATH_CAP - LDG_STR_TERM_SIZE] = LDG_STR_TERM;
        remote->info.owner = sender;
        remote->seen_at = devreg->now;
        remote->live = LDG_TRUTH_TRUE;
        at = at + (uint64_t)sizeof(crosstalk_net_devreg_info_t);
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_open_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const devreg_wire_open_t *msg)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t entry_idx = 0;
    uint32_t link_idx = 0;
    uint32_t ret = 0;

    ret = devreg_local_find(devreg, msg->id, &entry_idx);
    if (ret == LDG_ERR_AOK && devreg->local[entry_idx].link != (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE) { ret = LDG_ERR_BUSY; }

    if (ret == LDG_ERR_AOK) { ret = devreg_link_alloc(devreg, &link_idx); }

    if (ret == LDG_ERR_AOK)
    {
        entry = &devreg->local[entry_idx];
        link = &devreg->link[link_idx];
        link->info = entry->info;
        link->served = LDG_TRUTH_TRUE;
        link->peer = sender;
        link->peer_link = msg->link;
        link->entry = entry_idx;

        ret = entry->ops.open(entry->user, &entry->handle);
        if (ret == LDG_ERR_AOK) { entry->link = link_idx; }
        else { link->live = LDG_TRUTH_FALSE; }

        if (ret == LDG_ERR_AOK && devreg_event_push(devreg, &entry->info, sender, (uint32_t)CROSSTALK_NET_DEVREG_EVENT_OPEN) != LDG_ERR_AOK) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: event queue full"); }
    }

    ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_INFO, "devreg: served open; id: %u32; peer: %u64; err: %u32", msg->id, sender, ret);

    return devreg_open_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_OPEN_RESP, sender, msg->id, msg->link, ret);
}

static uint32_t devreg_open_resp_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const devreg_wire_open_t *msg)
{
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    res = devreg_consumer_get(devreg, sender, msg->id, msg->link, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    link->open_pending = LDG_TRUTH_FALSE;

    if (msg->res == LDG_ERR_AOK) { return LDG_ERR_AOK; }

    link->busted = LDG_TRUTH_TRUE;
    link->close_res = msg->res;

    return LDG_ERR_AOK;
}

static uint32_t devreg_close_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const devreg_wire_open_t *msg)
{
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t link_idx = 0;
    uint32_t res = 0;

    res = devreg_served_find(devreg, sender, msg->id, &link_idx);
    if (res == LDG_ERR_AOK) { return devreg_entry_close(devreg, devreg->link[link_idx].entry, LDG_TRUTH_FALSE); }

    res = devreg_consumer_get(devreg, sender, msg->id, msg->link, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    link->busted = LDG_TRUTH_TRUE;
    link->close_res = LDG_ERR_CLOSED;

    return LDG_ERR_AOK;
}

static uint32_t devreg_data_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const uint8_t *payload, uint32_t len)
{
    devreg_wire_data_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    const uint8_t *bytes = &payload[sizeof(hdr)];
    uint64_t done = 0;
    uint64_t sent = 0;
    uint32_t link_idx = 0;
    uint32_t res = 0;

    if (LDG_UNLIKELY(len < (uint32_t)sizeof(hdr))) { return LDG_ERR_FUNC_ARG_INVALID; }

    res = ldg_mem_cpy(&hdr, payload, (uint64_t)sizeof(hdr));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(hdr.len > (uint32_t)CROSSTALK_NET_DEVREG_CHUNK_CAP || len != (uint32_t)sizeof(hdr) + hdr.len)) { return LDG_ERR_BOUNDS; }

    if (hdr.dir == (uint32_t)DEVREG_DIR_RX)
    {
        res = devreg_consumer_get(devreg, sender, hdr.id, hdr.link, &link);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        return devreg_ring_put(link->rx, &link->rx_wr, link->rx_rd, bytes, (uint64_t)hdr.len, &sent);
    }

    res = devreg_served_find(devreg, sender, hdr.id, &link_idx);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    entry = &devreg->local[devreg->link[link_idx].entry];

    while (done < (uint64_t)hdr.len)
    {
        sent = 0;

        res = entry->ops.wr(entry->user, entry->handle, &bytes[done], (uint64_t)hdr.len - done, &sent);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return devreg_entry_close(devreg, devreg->link[link_idx].entry, LDG_TRUTH_TRUE); }

        if (sent == 0) { return LDG_ERR_AOK; }

        done = done + sent;
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_control_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const uint8_t *payload, uint32_t len)
{
    devreg_wire_control_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint64_t out_len = 0;
    uint32_t link_idx = 0;
    uint32_t res = 0;

    if (LDG_UNLIKELY(len < (uint32_t)sizeof(hdr))) { return LDG_ERR_FUNC_ARG_INVALID; }

    res = ldg_mem_cpy(&hdr, payload, (uint64_t)sizeof(hdr));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(hdr.len > (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_CAP || len != (uint32_t)sizeof(hdr) + hdr.len)) { return LDG_ERR_BOUNDS; }

    res = devreg_served_find(devreg, sender, hdr.id, &link_idx);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    link = &devreg->link[link_idx];
    entry = &devreg->local[link->entry];

    hdr.res = entry->ops.control(entry->user, entry->handle, hdr.op, &payload[sizeof(hdr)], (uint64_t)hdr.len, link->res_out, (uint64_t)CROSSTALK_NET_DEVREG_CONTROL_CAP, &out_len);
    if (out_len > (uint64_t)CROSSTALK_NET_DEVREG_CONTROL_CAP) { out_len = (uint64_t)CROSSTALK_NET_DEVREG_CONTROL_CAP; }

    hdr.tgt = sender;
    hdr.len = (uint32_t)out_len;

    return devreg_control_send(devreg, (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CONTROL_RESP, &hdr, link->res_out);
}

static uint32_t devreg_control_resp_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, const uint8_t *payload, uint32_t len)
{
    devreg_wire_control_hdr_t hdr = LDG_STRUCT_ZERO_INIT;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    if (LDG_UNLIKELY(len < (uint32_t)sizeof(hdr))) { return LDG_ERR_FUNC_ARG_INVALID; }

    res = ldg_mem_cpy(&hdr, payload, (uint64_t)sizeof(hdr));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(hdr.len > (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_CAP || len != (uint32_t)sizeof(hdr) + hdr.len)) { return LDG_ERR_BOUNDS; }

    res = devreg_consumer_get(devreg, sender, hdr.id, hdr.link, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(hdr.req != link->req)) { return LDG_ERR_NOT_FOUND; }

    if (hdr.len != 0)
    {
        res = ldg_mem_cpy(link->res_out, &payload[sizeof(hdr)], (uint64_t)hdr.len);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    link->res = hdr.res;
    link->res_len = (uint64_t)hdr.len;
    link->res_rdy = LDG_TRUTH_TRUE;

    return LDG_ERR_AOK;
}

static uint32_t devreg_wire_run(crosstalk_net_devreg_t *devreg, uint64_t sender, uint8_t kind, const uint8_t *payload, uint32_t len)
{
    devreg_wire_open_t msg = LDG_STRUCT_ZERO_INIT;
    uint64_t self = crosstalk_net_libresteam_local_steam_id_get(devreg->net);
    uint64_t tgt = 0;
    uint32_t res = 0;

    if (LDG_UNLIKELY(len < (uint32_t)sizeof(tgt))) { return LDG_ERR_FUNC_ARG_INVALID; }

    res = ldg_mem_cpy(&tgt, payload, (uint64_t)sizeof(tgt));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_LIST) { return devreg_list_recv(devreg, sender, payload, len); }

    if (tgt != self) { return LDG_ERR_AOK; }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_DATA) { return devreg_data_recv(devreg, sender, payload, len); }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CONTROL) { return devreg_control_recv(devreg, sender, payload, len); }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CONTROL_RESP) { return devreg_control_resp_recv(devreg, sender, payload, len); }

    if (LDG_UNLIKELY(len != (uint32_t)sizeof(msg))) { return LDG_ERR_FUNC_ARG_INVALID; }

    res = ldg_mem_cpy(&msg, payload, (uint64_t)sizeof(msg));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_OPEN) { return devreg_open_recv(devreg, sender, &msg); }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_OPEN_RESP) { return devreg_open_resp_recv(devreg, sender, &msg); }

    if (kind == (uint8_t)CROSSTALK_NET_WIRE_KIND_DEV_CLOSE) { return devreg_close_recv(devreg, sender, &msg); }

    return LDG_ERR_UNSUPPORTED;
}

static uint32_t devreg_link_get(crosstalk_net_devreg_t *devreg, uint32_t link_idx, crosstalk_net_devreg_link_t **out)
{
    crosstalk_net_devreg_link_t *link = 0x0;

    *out = 0x0;

    if (LDG_UNLIKELY(link_idx >= (uint32_t)CROSSTALK_NET_DEVREG_LINK_CAP)) { return LDG_ERR_BOUNDS; }

    link = &devreg->link[link_idx];

    if (LDG_UNLIKELY(link->live != LDG_TRUTH_TRUE || link->served == LDG_TRUTH_TRUE || link->close_send == LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_FOUND; }

    *out = link;

    return LDG_ERR_AOK;
}

static uint32_t devreg_open_run(crosstalk_net_devreg_t *devreg, uint64_t owner, uint32_t id, uint32_t *out_link)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t idx = 0;
    uint32_t link_idx = 0;
    uint32_t res = 0;

    if (owner == crosstalk_net_libresteam_local_steam_id_get(devreg->net)) { owner = (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL; }

    if (owner != (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL)
    {
        res = devreg_remote_find(devreg, owner, id, &idx);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        res = devreg_link_alloc(devreg, &link_idx);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        link = &devreg->link[link_idx];
        link->info = devreg->remote[idx].info;
        link->open_pending = LDG_TRUTH_TRUE;
        link->open_send = LDG_TRUTH_TRUE;
        *out_link = link_idx;

        return LDG_ERR_AOK;
    }

    res = devreg_local_find(devreg, id, &idx);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    entry = &devreg->local[idx];
    if (LDG_UNLIKELY(entry->link != (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE)) { return LDG_ERR_BUSY; }

    res = devreg_link_alloc(devreg, &link_idx);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    link = &devreg->link[link_idx];
    link->info = entry->info;
    link->entry = idx;

    res = entry->ops.open(entry->user, &entry->handle);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK))
    {
        link->live = LDG_TRUTH_FALSE;
        return res;
    }

    entry->link = link_idx;
    *out_link = link_idx;

    return LDG_ERR_AOK;
}

static uint32_t devreg_close_run(crosstalk_net_devreg_t *devreg, uint32_t link_idx)
{
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    res = devreg_link_get(devreg, link_idx, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (link->info.owner != (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL)
    {
        link->close_send = LDG_TRUTH_TRUE;
        return LDG_ERR_AOK;
    }

    if (link->entry != (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE)
    {
        res = devreg_entry_close(devreg, link->entry, LDG_TRUTH_FALSE);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    link->live = LDG_TRUTH_FALSE;

    return LDG_ERR_AOK;
}

static uint32_t devreg_wr_run(crosstalk_net_devreg_t *devreg, uint32_t link_idx, const uint8_t *buff, uint64_t len, uint64_t *out_sent)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    res = devreg_link_get(devreg, link_idx, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(link->busted == LDG_TRUTH_TRUE)) { return link->close_res; }

    if (link->info.owner != (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL) { return devreg_ring_put(link->tx, &link->tx_wr, link->tx_rd, buff, len, out_sent); }

    entry = &devreg->local[link->entry];

    return entry->ops.wr(entry->user, entry->handle, buff, len, out_sent);
}

static uint32_t devreg_rd_run(crosstalk_net_devreg_t *devreg, uint32_t link_idx, uint8_t *buff, uint64_t cap, uint64_t *out_got)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    res = devreg_link_get(devreg, link_idx, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (link->info.owner != (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL)
    {
        res = devreg_ring_take(link->rx, &link->rx_rd, link->rx_wr, buff, cap, out_got);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        if (*out_got == 0 && link->busted == LDG_TRUTH_TRUE) { return link->close_res; }

        return LDG_ERR_AOK;
    }

    if (LDG_UNLIKELY(link->busted == LDG_TRUTH_TRUE)) { return link->close_res; }

    entry = &devreg->local[link->entry];

    return entry->ops.rd(entry->user, entry->handle, buff, cap, out_got);
}

static uint32_t devreg_control_run(crosstalk_net_devreg_t *devreg, uint32_t link_idx, uint32_t op, const uint8_t *in, uint64_t in_len, uint32_t *out_req)
{
    crosstalk_net_devreg_entry_t *entry = 0x0;
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    res = devreg_link_get(devreg, link_idx, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(link->busted == LDG_TRUTH_TRUE)) { return link->close_res; }

    if (LDG_UNLIKELY(link->req != (uint32_t)DEVREG_REQ_NONE && link->res_rdy != LDG_TRUTH_TRUE)) { return LDG_ERR_BUSY; }

    if (in_len != 0)
    {
        res = ldg_mem_cpy(link->req_in, in, in_len);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    link->req_next++;
    if (link->req_next == (uint32_t)DEVREG_REQ_NONE) { link->req_next++; }

    link->req = link->req_next;
    link->req_op = op;
    link->req_len = (uint32_t)in_len;
    link->res_rdy = LDG_TRUTH_FALSE;
    link->res_len = 0;
    *out_req = link->req;

    if (link->info.owner != (uint64_t)CROSSTALK_NET_DEVREG_OWNER_LOCAL)
    {
        link->req_send = LDG_TRUTH_TRUE;
        return LDG_ERR_AOK;
    }

    entry = &devreg->local[link->entry];

    link->res = entry->ops.control(entry->user, entry->handle, op, link->req_in, in_len, link->res_out, (uint64_t)CROSSTALK_NET_DEVREG_CONTROL_CAP, &link->res_len);
    link->res_rdy = LDG_TRUTH_TRUE;

    return LDG_ERR_AOK;
}

static uint32_t devreg_control_res_run(crosstalk_net_devreg_t *devreg, uint32_t link_idx, uint32_t req, uint8_t *out, uint64_t cap, uint64_t *out_len, uint32_t *out_res)
{
    crosstalk_net_devreg_link_t *link = 0x0;
    uint32_t res = 0;

    res = devreg_link_get(devreg, link_idx, &link);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(req == (uint32_t)DEVREG_REQ_NONE || req != link->req)) { return LDG_ERR_NOT_FOUND; }

    if (link->res_rdy != LDG_TRUTH_TRUE)
    {
        if (link->busted == LDG_TRUTH_TRUE) { return link->close_res; }

        return LDG_ERR_AGAIN;
    }

    if (LDG_UNLIKELY(link->res_len > cap)) { return LDG_ERR_FULL; }

    if (link->res_len != 0)
    {
        res = ldg_mem_cpy(out, link->res_out, link->res_len);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }
    }

    *out_len = link->res_len;
    *out_res = link->res;

    return LDG_ERR_AOK;
}

static uint32_t devreg_list_run(const crosstalk_net_devreg_t *devreg, crosstalk_net_devreg_info_t *out, uint32_t cap, uint32_t *out_cunt)
{
    uint32_t idx = 0;

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        if (devreg->local[idx].live != LDG_TRUTH_TRUE) { continue; }

        if (LDG_UNLIKELY(*out_cunt == cap)) { return LDG_ERR_FULL; }

        out[*out_cunt] = devreg->local[idx].info;
        (*out_cunt)++;
    }

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_REMOTE_CAP; idx++)
    {
        if (devreg->remote[idx].live != LDG_TRUTH_TRUE) { continue; }

        if (LDG_UNLIKELY(*out_cunt == cap)) { return LDG_ERR_FULL; }

        out[*out_cunt] = devreg->remote[idx].info;
        (*out_cunt)++;
    }

    return LDG_ERR_AOK;
}

static uint32_t devreg_extension_reg_run(crosstalk_net_devreg_t *devreg, const char *name, const crosstalk_net_devreg_ops_t *ops, void *user, uint32_t *out_id)
{
    uint32_t idx = 0;
    uint32_t res = 0;

    res = devreg_local_add(devreg, (uint32_t)CROSSTALK_NET_DEVREG_KIND_EXTENSION, name, name, &idx);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    devreg->local[idx].ops = *ops;
    devreg->local[idx].user = user;
    *out_id = devreg->local[idx].info.id;

    return LDG_ERR_AOK;
}

static uint32_t devreg_extension_unreg_run(crosstalk_net_devreg_t *devreg, uint32_t id)
{
    uint32_t idx = 0;
    uint32_t res = 0;

    res = devreg_local_find(devreg, id, &idx);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (LDG_UNLIKELY(devreg->local[idx].info.kind != (uint32_t)CROSSTALK_NET_DEVREG_KIND_EXTENSION)) { return LDG_ERR_DENIED; }

    res = devreg_entry_close(devreg, idx, LDG_TRUTH_TRUE);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    devreg->local[idx].live = LDG_TRUTH_FALSE;
    devreg->list_dirty = LDG_TRUTH_TRUE;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_net_devreg_init(crosstalk_net_devreg_t *devreg, crosstalk_net_libresteam_ctx_t *net)
{
    uint32_t res = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || net == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    res = ldg_mem_zero(devreg, (uint64_t)sizeof(crosstalk_net_devreg_t));
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    devreg->net = net;

    res = ldg_mut_init(&devreg->mut, LDG_TRUTH_FALSE);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    devreg->mut_ok = LDG_TRUTH_TRUE;
    devreg->list_dirty = LDG_TRUTH_TRUE;
    devreg->ok = LDG_TRUTH_TRUE;

    return LDG_ERR_AOK;
}

uint32_t crosstalk_net_devreg_shutdown(crosstalk_net_devreg_t *devreg)
{
    uint32_t idx = 0;
    uint32_t res = 0;

    if (LDG_UNLIKELY(devreg == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (devreg->mut_ok != LDG_TRUTH_TRUE) { return LDG_ERR_AOK; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    for (idx = 0; idx < (uint32_t)CROSSTALK_NET_DEVREG_LOCAL_CAP; idx++)
    {
        if (devreg->local[idx].live != LDG_TRUTH_TRUE) { continue; }

        res = devreg_entry_close(devreg, idx, LDG_TRUTH_TRUE);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_WARN, "devreg: shutdown close; id: %u32; err: %u32", devreg->local[idx].info.id, res); }
    }

    devreg->ok = LDG_TRUTH_FALSE;

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    devreg->mut_ok = LDG_TRUTH_FALSE;

    return ldg_mut_destroy(&devreg->mut);
}

uint32_t crosstalk_net_devreg_tick(crosstalk_net_devreg_t *devreg, uint64_t now)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_tick_run(devreg, now);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_wire_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, uint8_t kind, const uint8_t *payload, uint32_t len)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || payload == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_wire_run(devreg, sender, kind, payload, len);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_event_pop(crosstalk_net_devreg_t *devreg, crosstalk_net_devreg_event_t *out)
{
    uint32_t idx = 0;
    uint32_t res = 0;
    uint32_t ret = LDG_ERR_EMPTY;

    if (LDG_UNLIKELY(devreg == 0x0 || out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (devreg->event_cunt != 0)
    {
        *out = devreg->event[0];
        devreg->event_cunt--;

        for (idx = 0; idx < devreg->event_cunt; idx++) { devreg->event[idx] = devreg->event[idx + 1]; }

        ret = LDG_ERR_AOK;
    }

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_list(crosstalk_net_devreg_t *devreg, crosstalk_net_devreg_info_t *out, uint32_t cap, uint32_t *out_cunt)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || out == 0x0 || out_cunt == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_cunt = 0;

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_list_run(devreg, out, cap, out_cunt);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_local_find(crosstalk_net_devreg_t *devreg, uint32_t kind, const char *path, uint32_t *out_id)
{
    uint32_t idx = 0;
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || path == 0x0 || out_id == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_id = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    if (kind == (uint32_t)CROSSTALK_NET_DEVREG_KIND_SERIAL)
    {
        ret = devreg_serial_scan(devreg);
        if (LDG_UNLIKELY(ret != LDG_ERR_AOK)) { ldg_logging_ln_wr(CROSSTALK_CORE_LOG_PATH, LDG_LOGGING_LVL_DEBUG, "devreg: serial scan failed; err: %u32", ret); }
    }

    ret = devreg_path_find(devreg, kind, path, &idx);
    if (ret == LDG_ERR_AOK) { *out_id = devreg->local[idx].info.id; }

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_open(crosstalk_net_devreg_t *devreg, uint64_t owner, uint32_t id, uint32_t *out_link)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || out_link == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_link = (uint32_t)CROSSTALK_NET_DEVREG_LINK_NONE;

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_open_run(devreg, owner, id, out_link);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_close(crosstalk_net_devreg_t *devreg, uint32_t link)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_close_run(devreg, link);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_wr(crosstalk_net_devreg_t *devreg, uint32_t link, const uint8_t *buff, uint64_t len, uint64_t *out_sent)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || buff == 0x0 || out_sent == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_sent = 0;

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_wr_run(devreg, link, buff, len, out_sent);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_rd(crosstalk_net_devreg_t *devreg, uint32_t link, uint8_t *buff, uint64_t cap, uint64_t *out_got)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || buff == 0x0 || out_got == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_got = 0;

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_rd_run(devreg, link, buff, cap, out_got);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_control(crosstalk_net_devreg_t *devreg, uint32_t link, uint32_t op, const uint8_t *in, uint64_t in_len, uint32_t *out_req)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || out_req == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_req = (uint32_t)DEVREG_REQ_NONE;

    if (LDG_UNLIKELY(in_len != 0 && in == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(in_len > (uint64_t)CROSSTALK_NET_DEVREG_CONTROL_CAP)) { return LDG_ERR_FUNC_ARG_INVALID; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_control_run(devreg, link, op, in, in_len, out_req);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_control_res_get(crosstalk_net_devreg_t *devreg, uint32_t link, uint32_t req, uint8_t *out, uint64_t cap, uint64_t *out_len, uint32_t *out_res)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || out_len == 0x0 || out_res == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_len = 0;
    *out_res = LDG_ERR_AOK;

    if (LDG_UNLIKELY(cap != 0 && out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_control_res_run(devreg, link, req, out, cap, out_len, out_res);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_extension_reg(crosstalk_net_devreg_t *devreg, const char *name, const crosstalk_net_devreg_ops_t *ops, void *user, uint32_t *out_id)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0 || name == 0x0 || ops == 0x0 || out_id == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_id = (uint32_t)CROSSTALK_NET_DEVREG_ID_NONE;

    if (LDG_UNLIKELY(ops->open == 0x0 || ops->close == 0x0 || ops->wr == 0x0 || ops->rd == 0x0 || ops->control == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_extension_reg_run(devreg, name, ops, user, out_id);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

uint32_t crosstalk_net_devreg_extension_unreg(crosstalk_net_devreg_t *devreg, uint32_t id)
{
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(devreg == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    if (LDG_UNLIKELY(devreg->ok != LDG_TRUTH_TRUE)) { return LDG_ERR_NOT_INIT; }

    res = ldg_mut_lock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = devreg_extension_unreg_run(devreg, id);

    res = ldg_mut_unlock(&devreg->mut);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}
