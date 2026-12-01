#include <stdint.h>

#include <dangling/core/err.h>
#include <dangling/core/macros.h>
#include <dangling/io/serial.h>
#include <dangling/mem/cpy.h>

#include "net/devreg/devreg.h"

#define DEVREG_SERIAL_CONF_BAUD_AT 0
#define DEVREG_SERIAL_CONF_DATA_AT 1
#define DEVREG_SERIAL_CONF_PARITY_AT 2
#define DEVREG_SERIAL_CONF_STOP_AT 3
#define DEVREG_SERIAL_CONF_FLOW_AT 4
#define DEVREG_SERIAL_LEVEL_AT 0
#define DEVREG_SERIAL_CTS_AT 0
#define DEVREG_SERIAL_DSR_AT 1

static uint32_t devreg_serial_dword_get(const uint8_t *in, uint32_t at, uint32_t *out)
{
    *out = 0;

    return ldg_mem_cpy(out, &in[(uint64_t)at * (uint64_t)sizeof(uint32_t)], (uint64_t)sizeof(uint32_t));
}

static uint32_t devreg_serial_conf_decode(const uint8_t *in, ldg_io_serial_conf_t *out)
{
    uint32_t val = 0;
    uint32_t res = 0;

    res = devreg_serial_dword_get(in, (uint32_t)DEVREG_SERIAL_CONF_BAUD_AT, &val);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    out->baud = (ldg_io_serial_baud_t)val;

    res = devreg_serial_dword_get(in, (uint32_t)DEVREG_SERIAL_CONF_DATA_AT, &val);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    out->data = (ldg_io_serial_data_t)val;

    res = devreg_serial_dword_get(in, (uint32_t)DEVREG_SERIAL_CONF_PARITY_AT, &val);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    out->parity = (ldg_io_serial_parity_t)val;

    res = devreg_serial_dword_get(in, (uint32_t)DEVREG_SERIAL_CONF_STOP_AT, &val);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    out->stop = (ldg_io_serial_stop_t)val;

    res = devreg_serial_dword_get(in, (uint32_t)DEVREG_SERIAL_CONF_FLOW_AT, &val);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    out->flow = (ldg_io_serial_flow_t)val;

    return LDG_ERR_AOK;
}

static uint32_t devreg_serial_open(void *user, void **out_handle)
{
    crosstalk_net_devreg_entry_t *entry = (crosstalk_net_devreg_entry_t *)user;
    ldg_io_serial_conf_t conf = LDG_STRUCT_ZERO_INIT;
    uint32_t res = 0;
    uint32_t ret = 0;

    if (LDG_UNLIKELY(entry == 0x0 || out_handle == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_handle = 0x0;

    res = ldg_io_serial_conf_default_get(&conf);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    res = ldg_io_serial_open(entry->info.path, &conf, &entry->serial);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    ret = ldg_io_serial_dtr_set(&entry->serial, LDG_TRUTH_TRUE);
    if (LDG_LIKELY(ret == LDG_ERR_AOK)) { ret = ldg_io_serial_rts_set(&entry->serial, LDG_TRUTH_TRUE); }

    if (LDG_LIKELY(ret == LDG_ERR_AOK))
    {
        *out_handle = &entry->serial;
        return LDG_ERR_AOK;
    }

    res = ldg_io_serial_close(&entry->serial);
    if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

    return ret;
}

static uint32_t devreg_serial_close(void *user, void *handle)
{
    if (LDG_UNLIKELY(user == 0x0 || handle == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    return ldg_io_serial_close((ldg_io_serial_t *)handle);
}

static uint32_t devreg_serial_wr(void *user, void *handle, const uint8_t *buff, uint64_t len, uint64_t *out_sent)
{
    uint32_t res = 0;

    if (LDG_UNLIKELY(user == 0x0 || handle == 0x0 || buff == 0x0 || out_sent == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_sent = 0;

    res = ldg_io_serial_wr((ldg_io_serial_t *)handle, buff, len, out_sent);
    if (res == LDG_ERR_WOULD_BLOCK || res == LDG_ERR_AGAIN)
    {
        *out_sent = 0;
        return LDG_ERR_AOK;
    }

    return res;
}

static uint32_t devreg_serial_rd(void *user, void *handle, uint8_t *buff, uint64_t cap, uint64_t *out_got)
{
    uint32_t res = 0;

    if (LDG_UNLIKELY(user == 0x0 || handle == 0x0 || buff == 0x0 || out_got == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_got = 0;

    res = ldg_io_serial_rd((ldg_io_serial_t *)handle, buff, cap, out_got);
    if (res == LDG_ERR_WOULD_BLOCK || res == LDG_ERR_AGAIN)
    {
        *out_got = 0;
        return LDG_ERR_AOK;
    }

    return res;
}

static uint32_t devreg_serial_control(void *user, void *handle, uint32_t op, const uint8_t *in, uint64_t in_len, uint8_t *out, uint64_t cap, uint64_t *out_len)
{
    ldg_io_serial_t *serial = (ldg_io_serial_t *)handle;
    ldg_io_serial_conf_t conf = LDG_STRUCT_ZERO_INIT;
    uint32_t res = 0;

    if (LDG_UNLIKELY(user == 0x0 || serial == 0x0 || out_len == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    *out_len = 0;

    if (op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_SERIAL_CONF)
    {
        if (LDG_UNLIKELY(in == 0x0 || in_len != (uint64_t)CROSSTALK_NET_DEVREG_SERIAL_CONF_LEN)) { return LDG_ERR_FUNC_ARG_INVALID; }

        res = devreg_serial_conf_decode(in, &conf);
        if (LDG_UNLIKELY(res != LDG_ERR_AOK)) { return res; }

        return ldg_io_serial_conf_set(serial, &conf);
    }

    if (op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_SERIAL_DTR || op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_SERIAL_RTS)
    {
        if (LDG_UNLIKELY(in == 0x0 || in_len != (uint64_t)sizeof(uint8_t))) { return LDG_ERR_FUNC_ARG_INVALID; }

        if (op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_SERIAL_DTR) { return ldg_io_serial_dtr_set(serial, in[DEVREG_SERIAL_LEVEL_AT]); }

        return ldg_io_serial_rts_set(serial, in[DEVREG_SERIAL_LEVEL_AT]);
    }

    if (op == (uint32_t)CROSSTALK_NET_DEVREG_CONTROL_SERIAL_LINES)
    {
        if (LDG_UNLIKELY(out == 0x0 || cap < (uint64_t)CROSSTALK_NET_DEVREG_SERIAL_LINES_LEN)) { return LDG_ERR_FUNC_ARG_INVALID; }

        out[DEVREG_SERIAL_CTS_AT] = ldg_io_serial_cts_is(serial) == LDG_TRUTH_TRUE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
        out[DEVREG_SERIAL_DSR_AT] = ldg_io_serial_dsr_is(serial) == LDG_TRUTH_TRUE ? LDG_TRUTH_TRUE : LDG_TRUTH_FALSE;
        *out_len = (uint64_t)CROSSTALK_NET_DEVREG_SERIAL_LINES_LEN;

        return LDG_ERR_AOK;
    }

    return LDG_ERR_UNSUPPORTED;
}

uint32_t crosstalk_net_devreg_serial_ops_get(crosstalk_net_devreg_ops_t *out)
{
    if (LDG_UNLIKELY(out == 0x0)) { return LDG_ERR_FUNC_ARG_NULL; }

    out->open = devreg_serial_open;
    out->close = devreg_serial_close;
    out->wr = devreg_serial_wr;
    out->rd = devreg_serial_rd;
    out->control = devreg_serial_control;

    return LDG_ERR_AOK;
}
