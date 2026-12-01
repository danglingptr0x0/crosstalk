#include <stdint.h>

#include <dangling/core/err.h>
#include <dangling/core/macros.h>
#include <dangling/io/hid.h>

#include "net/devreg/devreg.h"

#define DEVREG_HID_RD_WAIT_NONE 0

static uint32_t devreg_hid_open(void *user, void **out_handle)
{
    crosstalk_net_devreg_entry_t *entry = (crosstalk_net_devreg_entry_t *)user;
    uint32_t res = 0;

    if (LDG_UNLIKELY(entry == 0x0 || out_handle == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_handle = 0x0;

    res = ldg_io_hid_open(entry->info.path, &entry->hid);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    *out_handle = &entry->hid;

    return LDG_ERR_AOK;
}

static uint32_t devreg_hid_close(void *user, void *handle)
{
    if (LDG_UNLIKELY(user == 0x0 || handle == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return ldg_io_hid_close((ldg_io_hid_t *)handle);
}

static uint32_t devreg_hid_wr(void *user, void *handle, const uint8_t *buff, uint64_t len, uint64_t *out_sent)
{
    if (LDG_UNLIKELY(user == 0x0 || handle == 0x0 || buff == 0x0 || out_sent == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_sent = 0;

    return ldg_io_hid_wr((ldg_io_hid_t *)handle, buff, len, out_sent);
}

static uint32_t devreg_hid_rd(void *user, void *handle, uint8_t *buff, uint64_t cap, uint64_t *out_got)
{
    uint32_t res = 0;

    if (LDG_UNLIKELY(user == 0x0 || handle == 0x0 || buff == 0x0 || out_got == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_got = 0;

    res = ldg_io_hid_rd((ldg_io_hid_t *)handle, buff, cap, (uint64_t)DEVREG_HID_RD_WAIT_NONE, out_got);
    if (res == LDG_ERR_TIMEOUT)
    {
        *out_got = 0;
        return LDG_ERR_AOK;
    }

    return res;
}

static uint32_t devreg_hid_control(void *user, void *handle, uint32_t op, const uint8_t *in, uint64_t in_len, uint8_t *out, uint64_t cap, uint64_t *out_len)
{
    ldg_io_hid_t *hid = (ldg_io_hid_t *)handle;

    if (LDG_UNLIKELY(user == 0x0 || hid == 0x0 || out_len == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_len = 0;

    if (op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_HID_FEATURE_SET)
    {
        if (LDG_UNLIKELY(in == 0x0 || in_len == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

        return ldg_io_hid_feature_set(hid, in, in_len);
    }

    if (op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_HID_FEATURE_GET)
    {
        if (LDG_UNLIKELY(out == 0x0 || cap == 0)) { return LDG_ERR_FUNC_ARG_INVALID; }

        if (in != 0x0 && in_len != 0 && in_len <= cap) { out[0] = in[0]; }

        return ldg_io_hid_feature_get(hid, out, cap, out_len);
    }

    return LDG_ERR_UNSUPPORTED;
}

uint32_t crosstalk_net_devreg_hid_ops_get(crosstalk_net_devreg_ops_t *out)
{
    if (LDG_UNLIKELY(out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    out->open = devreg_hid_open;
    out->close = devreg_hid_close;
    out->wr = devreg_hid_wr;
    out->rd = devreg_hid_rd;
    out->control = devreg_hid_control;

    return LDG_ERR_AOK;
}
