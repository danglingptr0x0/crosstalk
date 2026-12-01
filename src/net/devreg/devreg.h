#ifndef CROSSTALK_NET_DEVREG_H
#define CROSSTALK_NET_DEVREG_H

#include <stdint.h>

#include <dangling/core/macros.h>
#include <dangling/io/hid.h>
#include <dangling/io/serial.h>
#include <dangling/thread/sync.h>

#include "net/libresteam.h"

#define CROSSTALK_NET_DEVREG_NAME_CAP 64
#define CROSSTALK_NET_DEVREG_PATH_CAP 256
#define CROSSTALK_NET_DEVREG_LOCAL_CAP 64
#define CROSSTALK_NET_DEVREG_REMOTE_CAP 256
#define CROSSTALK_NET_DEVREG_LINK_CAP 16
#define CROSSTALK_NET_DEVREG_RING_CAP 8192
#define CROSSTALK_NET_DEVREG_RING_MASK (CROSSTALK_NET_DEVREG_RING_CAP - 1)
#define CROSSTALK_NET_DEVREG_CONTROL_CAP 512
#define CROSSTALK_NET_DEVREG_CHUNK_CAP 512
#define CROSSTALK_NET_DEVREG_OWNER_LOCAL 0
#define CROSSTALK_NET_DEVREG_LINK_NONE UINT32_MAX
#define CROSSTALK_NET_DEVREG_ID_NONE UINT32_MAX

#define CROSSTALK_NET_DEVREG_CONTROL_SERIAL_CONF 0
#define CROSSTALK_NET_DEVREG_CONTROL_SERIAL_DTR 1
#define CROSSTALK_NET_DEVREG_CONTROL_SERIAL_RTS 2
#define CROSSTALK_NET_DEVREG_CONTROL_SERIAL_LINES 3
#define CROSSTALK_NET_DEVREG_CONTROL_HID_FEATURE_GET 4
#define CROSSTALK_NET_DEVREG_CONTROL_HID_FEATURE_SET 5
#define CROSSTALK_NET_DEVREG_CONTROL_EXTENSION_FIRST 256

#define CROSSTALK_NET_DEVREG_SERIAL_CONF_LEN 20
#define CROSSTALK_NET_DEVREG_SERIAL_LINES_LEN 2

typedef enum crosstalk_net_devreg_kind
{
    CROSSTALK_NET_DEVREG_KIND_SERIAL = 0,
    CROSSTALK_NET_DEVREG_KIND_HID,
    CROSSTALK_NET_DEVREG_KIND_EXTENSION
} crosstalk_net_devreg_kind_t;

typedef struct crosstalk_net_devreg_info
{
    uint64_t owner;
    uint32_t id;
    uint32_t kind;
    uint16_t vid;
    uint16_t pid;
    uint16_t usage_page;
    uint16_t usage;
    char name[CROSSTALK_NET_DEVREG_NAME_CAP];
    char path[CROSSTALK_NET_DEVREG_PATH_CAP];
} crosstalk_net_devreg_info_t;

#define CROSSTALK_NET_DEVREG_WIRE_HDR_CAP 64
#define CROSSTALK_NET_DEVREG_WIRE_CAP (CROSSTALK_NET_DEVREG_WIRE_HDR_CAP + CROSSTALK_NET_DEVREG_LOCAL_CAP * sizeof(crosstalk_net_devreg_info_t))

#define CROSSTALK_NET_DEVREG_EVENT_CAP 16

typedef enum crosstalk_net_devreg_event_kind
{
    CROSSTALK_NET_DEVREG_EVENT_OPEN = 0,
    CROSSTALK_NET_DEVREG_EVENT_CLOSE
} crosstalk_net_devreg_event_kind_t;

typedef struct crosstalk_net_devreg_event
{
    crosstalk_net_devreg_info_t info;
    uint64_t peer;
    uint32_t kind;
    uint32_t pudding;
} crosstalk_net_devreg_event_t;

typedef struct crosstalk_net_devreg_ops
{
    uint32_t (*open)(void *user, void **out_handle);
    uint32_t (*close)(void *user, void *handle);
    uint32_t (*wr)(void *user, void *handle, const uint8_t *buff, uint64_t len, uint64_t *out_sent);
    uint32_t (*rd)(void *user, void *handle, uint8_t *buff, uint64_t cap, uint64_t *out_got);
    uint32_t (*control)(void *user, void *handle, uint32_t op, const uint8_t *in, uint64_t in_len, uint8_t *out, uint64_t cap, uint64_t *out_len);
} crosstalk_net_devreg_ops_t;

typedef struct crosstalk_net_devreg_entry
{
    crosstalk_net_devreg_info_t info;
    crosstalk_net_devreg_ops_t ops;
    ldg_io_serial_t serial;
    ldg_io_hid_t hid;
    void *user;
    void *handle;
    uint32_t link;
    uint8_t live;
    uint8_t seen;
    uint8_t pudding[2];
} crosstalk_net_devreg_entry_t;

typedef struct crosstalk_net_devreg_remote
{
    crosstalk_net_devreg_info_t info;
    uint64_t seen_at;
    uint8_t live;
    uint8_t pudding[7];
} crosstalk_net_devreg_remote_t;

typedef struct crosstalk_net_devreg_link
{
    crosstalk_net_devreg_info_t info;
    uint64_t peer;
    uint64_t res_len;
    uint32_t entry;
    uint32_t peer_link;
    uint32_t rx_rd;
    uint32_t rx_wr;
    uint32_t tx_rd;
    uint32_t tx_wr;
    uint32_t req_next;
    uint32_t req;
    uint32_t req_op;
    uint32_t req_len;
    uint32_t res;
    uint32_t close_res;
    uint8_t rx[CROSSTALK_NET_DEVREG_RING_CAP];
    uint8_t tx[CROSSTALK_NET_DEVREG_RING_CAP];
    uint8_t req_in[CROSSTALK_NET_DEVREG_CONTROL_CAP];
    uint8_t res_out[CROSSTALK_NET_DEVREG_CONTROL_CAP];
    uint8_t live;
    uint8_t served;
    uint8_t open_pending;
    uint8_t open_send;
    uint8_t close_send;
    uint8_t req_send;
    uint8_t res_rdy;
    uint8_t busted;
} crosstalk_net_devreg_link_t;

typedef struct crosstalk_net_devreg
{
    ldg_mut_t mut;
    crosstalk_net_libresteam_ctx_t *net;
    crosstalk_net_devreg_entry_t local[CROSSTALK_NET_DEVREG_LOCAL_CAP];
    crosstalk_net_devreg_remote_t remote[CROSSTALK_NET_DEVREG_REMOTE_CAP];
    crosstalk_net_devreg_link_t link[CROSSTALK_NET_DEVREG_LINK_CAP];
    ldg_io_serial_port_t serial_port[LDG_IO_SERIAL_PORT_MAX];
    ldg_io_hid_info_t hid_info[CROSSTALK_NET_DEVREG_LOCAL_CAP];
    uint8_t wire_buff[CROSSTALK_NET_DEVREG_WIRE_CAP];
    crosstalk_net_devreg_event_t event[CROSSTALK_NET_DEVREG_EVENT_CAP];
    uint64_t scan_at;
    uint64_t list_at;
    uint64_t now;
    uint32_t id_next;
    uint32_t member_cunt;
    uint32_t event_cunt;
    uint8_t list_dirty;
    uint8_t mut_ok;
    uint8_t ok;
    uint8_t pudding[1];
} crosstalk_net_devreg_t;

uint32_t crosstalk_net_devreg_init(crosstalk_net_devreg_t *devreg, crosstalk_net_libresteam_ctx_t *net);
uint32_t crosstalk_net_devreg_shutdown(crosstalk_net_devreg_t *devreg);
uint32_t crosstalk_net_devreg_tick(crosstalk_net_devreg_t *devreg, uint64_t now);
uint32_t crosstalk_net_devreg_wire_recv(crosstalk_net_devreg_t *devreg, uint64_t sender, uint8_t kind, const uint8_t *payload, uint32_t len);
uint32_t crosstalk_net_devreg_event_pop(crosstalk_net_devreg_t *devreg, crosstalk_net_devreg_event_t *out);
uint32_t crosstalk_net_devreg_serial_ops_get(crosstalk_net_devreg_ops_t *out);
uint32_t crosstalk_net_devreg_hid_ops_get(crosstalk_net_devreg_ops_t *out);

LDG_EXPORT uint32_t crosstalk_net_devreg_list(crosstalk_net_devreg_t *devreg, crosstalk_net_devreg_info_t *out, uint32_t cap, uint32_t *out_cunt);
LDG_EXPORT uint32_t crosstalk_net_devreg_local_find(crosstalk_net_devreg_t *devreg, uint32_t kind, const char *path, uint32_t *out_id);
LDG_EXPORT uint32_t crosstalk_net_devreg_open(crosstalk_net_devreg_t *devreg, uint64_t owner, uint32_t id, uint32_t *out_link);
LDG_EXPORT uint32_t crosstalk_net_devreg_close(crosstalk_net_devreg_t *devreg, uint32_t link);
LDG_EXPORT uint32_t crosstalk_net_devreg_wr(crosstalk_net_devreg_t *devreg, uint32_t link, const uint8_t *buff, uint64_t len, uint64_t *out_sent);
LDG_EXPORT uint32_t crosstalk_net_devreg_rd(crosstalk_net_devreg_t *devreg, uint32_t link, uint8_t *buff, uint64_t cap, uint64_t *out_got);
LDG_EXPORT uint32_t crosstalk_net_devreg_control(crosstalk_net_devreg_t *devreg, uint32_t link, uint32_t op, const uint8_t *in, uint64_t in_len, uint32_t *out_req);
LDG_EXPORT uint32_t crosstalk_net_devreg_control_res_get(crosstalk_net_devreg_t *devreg, uint32_t link, uint32_t req, uint8_t *out, uint64_t cap, uint64_t *out_len, uint32_t *out_res);
LDG_EXPORT uint32_t crosstalk_net_devreg_extension_reg(crosstalk_net_devreg_t *devreg, const char *name, const crosstalk_net_devreg_ops_t *ops, void *user, uint32_t *out_id);
LDG_EXPORT uint32_t crosstalk_net_devreg_extension_unreg(crosstalk_net_devreg_t *devreg, uint32_t id);

#endif
