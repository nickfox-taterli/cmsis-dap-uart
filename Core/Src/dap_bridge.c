#include "dap_bridge.h"

#include <stdbool.h>
#include <string.h>

#include "init.h"
#include "swd.h"
#include "stm32l0xx_ll_utils.h"

#define MAGIC0 0xa5U
#define MAGIC1 0x5aU
#define DAP_PACKET_SIZE 64U

#define ID_DAP_INFO 0x00U
#define ID_DAP_LED 0x01U
#define ID_DAP_CONNECT 0x02U
#define ID_DAP_DISCONNECT 0x03U
#define ID_DAP_TRANSFER_CONFIGURE 0x04U
#define ID_DAP_TRANSFER 0x05U
#define ID_DAP_TRANSFER_BLOCK 0x06U
#define ID_DAP_TRANSFER_ABORT 0x07U
#define ID_DAP_WRITE_ABORT 0x08U
#define ID_DAP_DELAY 0x09U
#define ID_DAP_RESET_TARGET 0x0aU
#define ID_DAP_SWJ_PINS 0x10U
#define ID_DAP_SWJ_CLOCK 0x11U
#define ID_DAP_SWJ_SEQUENCE 0x12U
#define ID_DAP_SWD_CONFIGURE 0x13U
#define ID_DAP_JTAG_SEQUENCE 0x14U
#define ID_DAP_JTAG_CONFIGURE 0x15U
#define ID_DAP_JTAG_IDCODE 0x16U
#define ID_DAP_SWO_TRANSPORT 0x17U
#define ID_DAP_SWO_MODE 0x18U
#define ID_DAP_SWO_BAUDRATE 0x19U
#define ID_DAP_SWO_CONTROL 0x1aU
#define ID_DAP_SWO_STATUS 0x1bU
#define ID_DAP_SWO_DATA 0x1cU
#define ID_DAP_SWD_SEQUENCE 0x1dU
#define ID_DAP_SWO_EXTENDED_STATUS 0x1eU
#define ID_DAP_UART_TRANSPORT 0x1fU
#define ID_DAP_UART_CONFIGURE 0x20U
#define ID_DAP_UART_TRANSFER 0x21U
#define ID_DAP_UART_CONTROL 0x22U
#define ID_DAP_UART_STATUS 0x23U
#define ID_DAP_QUEUE_COMMANDS 0x7eU
#define ID_DAP_EXECUTE_COMMANDS 0x7fU

#define DAP_ID_VENDOR 0x01U
#define DAP_ID_PRODUCT 0x02U
#define DAP_ID_SER_NUM 0x03U
#define DAP_ID_FW_VER 0x04U
#define DAP_ID_CAPABILITIES 0xf0U
#define DAP_ID_PACKET_COUNT 0xfeU
#define DAP_ID_PACKET_SIZE 0xffU

#define DAP_OK 0x00U
#define DAP_ERROR 0xffU
#define DAP_PORT_SWD 0x01U

#define DAP_TRANSFER_APNDP (1U << 0)
#define DAP_TRANSFER_RNW   (1U << 1)
#define DAP_TRANSFER_A2    (1U << 2)
#define DAP_TRANSFER_A3    (1U << 3)
#define DAP_TRANSFER_MATCH_VALUE (1U << 4)
#define DAP_TRANSFER_MATCH_MASK  (1U << 5)

#define DP_RDBUFF_REQ (DAP_TRANSFER_RNW | DAP_TRANSFER_A2 | DAP_TRANSFER_A3)

static uint8_t rx_packet[DAP_PACKET_SIZE];
static uint8_t tx_packet[DAP_PACKET_SIZE];
static uint8_t transfer_idle_cycles = 0U;
static uint16_t transfer_retry = 64U;
static uint16_t match_retry = 64U;
static uint32_t match_mask = 0xffffffffU;

static bool recv_frame(uint8_t *seq, uint8_t *payload, uint16_t *len);
static void send_frame(uint8_t seq, const uint8_t *payload, uint16_t len);
static uint16_t crc16_update(uint16_t crc, uint8_t data);
static uint16_t crc16(const uint8_t *data, uint16_t len);
static uint16_t dap_execute(const uint8_t *req, uint16_t req_len, uint8_t *resp);
static uint16_t dap_info(uint8_t id, uint8_t *resp);
static uint16_t dap_todo_empty(uint8_t *resp);
static uint16_t dap_transfer(const uint8_t *req, uint16_t req_len, uint8_t *resp);
static uint16_t dap_transfer_block(const uint8_t *req, uint16_t req_len, uint8_t *resp);
static uint8_t swd_transfer_retry(uint8_t request, uint32_t *data);
static void transfer_idle(void);
static void put_u32(uint8_t *p, uint32_t v);
static uint32_t get_u32(const uint8_t *p);

void dap_bridge_init(void)
{
    swd_init();
}

void dap_bridge_poll(void)
{
    uint8_t seq;
    uint16_t len;

    if (!recv_frame(&seq, rx_packet, &len)) return;

    uint16_t tx_len = dap_execute(rx_packet, len, tx_packet);
    send_frame(seq, tx_packet, tx_len);
}

static bool recv_frame(uint8_t *seq, uint8_t *payload, uint16_t *len)
{
    uint8_t b;

    do {
        b = board_uart_getc_blocking();
    } while (b != MAGIC0);

    if (board_uart_getc_blocking() != MAGIC1) return false;

    uint8_t hdr[5];
    hdr[0] = MAGIC0;
    hdr[1] = MAGIC1;
    hdr[2] = board_uart_getc_blocking();
    hdr[3] = board_uart_getc_blocking();
    hdr[4] = board_uart_getc_blocking();

    uint16_t payload_len = (uint16_t)hdr[3] | ((uint16_t)hdr[4] << 8);
    if (payload_len > DAP_PACKET_SIZE) return false;

    for (uint16_t i = 0; i < payload_len; ++i) payload[i] = board_uart_getc_blocking();
    uint16_t got_crc = (uint16_t)board_uart_getc_blocking();
    got_crc |= (uint16_t)board_uart_getc_blocking() << 8;

    uint16_t calc = crc16(hdr, sizeof(hdr));
    for (uint16_t i = 0; i < payload_len; ++i) calc = crc16_update(calc, payload[i]);
    if (calc != got_crc) return false;

    *seq = hdr[2];
    *len = payload_len;
    return true;
}

static void send_frame(uint8_t seq, const uint8_t *payload, uint16_t len)
{
    uint8_t hdr[5] = { MAGIC0, MAGIC1, seq, (uint8_t)len, (uint8_t)(len >> 8) };
    uint16_t calc = crc16(hdr, sizeof(hdr));

    for (uint32_t i = 0; i < sizeof(hdr); ++i) board_uart_putc(hdr[i]);
    for (uint16_t i = 0; i < len; ++i) {
        calc = crc16_update(calc, payload[i]);
        board_uart_putc(payload[i]);
    }
    board_uart_putc((uint8_t)calc);
    board_uart_putc((uint8_t)(calc >> 8));
}

static uint16_t dap_execute(const uint8_t *req, uint16_t req_len, uint8_t *resp)
{
    if (req_len == 0U) {
        resp[0] = DAP_ERROR;
        return 1U;
    }

    resp[0] = req[0];
    switch (req[0]) {
    case ID_DAP_INFO:
        if (req_len < 2U) break;
        return dap_info(req[1], resp);

    case ID_DAP_LED:
        resp[1] = DAP_OK;
        return 2U;

    case ID_DAP_DELAY:
        if (req_len >= 3U) {
            uint32_t delay_us = (uint32_t)req[1] | ((uint32_t)req[2] << 8);
            LL_mDelay((delay_us + 999U) / 1000U);
        }
        resp[1] = DAP_OK;
        return 2U;

    case ID_DAP_CONNECT:
        resp[1] = (req_len >= 2U && (req[1] == 0U || req[1] == DAP_PORT_SWD)) ? DAP_PORT_SWD : 0U;
        return 2U;

    case ID_DAP_DISCONNECT:
        resp[1] = DAP_OK;
        return 2U;

    case ID_DAP_SWJ_CLOCK: {
        uint32_t hz = req_len >= 5U ? get_u32(&req[1]) : 100000U;
        if (hz == 0U) hz = 100000U;
        uint32_t delay = (hz >= 500000U) ? 2U : (32000000U / (hz * 4U));
        swd_set_clock_delay(delay);
        resp[1] = DAP_OK;
        return 2U;
    }

    case ID_DAP_SWJ_PINS:
        if (req_len >= 7U) {
            swd_set_pins(req[1], req[2]);
            uint32_t wait_us = get_u32(&req[3]);
            LL_mDelay((wait_us + 999U) / 1000U);
        }
        resp[1] = swd_get_pins();
        return 2U;

    case ID_DAP_SWJ_SEQUENCE: {
        if (req_len < 2U) break;
        uint32_t nbits = req[1] ? req[1] : 64U;
        uint32_t nbytes = (nbits + 7U) / 8U;
        if (req_len < 2U + nbytes) break;
        for (uint32_t i = 0; i < nbytes; ++i) {
            uint32_t chunk = nbits > 8U ? 8U : nbits;
            swd_write_bits(req[2U + i], chunk);
            nbits -= chunk;
        }
        resp[1] = DAP_OK;
        return 2U;
    }

    case ID_DAP_SWD_SEQUENCE: {
        if (req_len < 2U) break;
        uint8_t count = req[1];
        uint16_t in = 2U;
        uint16_t out = 2U;
        resp[1] = DAP_OK;
        for (uint8_t i = 0; i < count; ++i) {
            if (in >= req_len) break;
            uint8_t info = req[in++];
            uint32_t nbits = info & 0x3fU;
            if (nbits == 0U) nbits = 64U;
            uint32_t nbytes = (nbits + 7U) / 8U;
            if (info & 0x80U) {
                uint64_t data = swd_read_bits(nbits);
                for (uint32_t b = 0; b < nbytes; ++b) resp[out++] = (uint8_t)(data >> (8U * b));
            } else {
                uint64_t data = 0;
                if (in + nbytes > req_len) break;
                for (uint32_t b = 0; b < nbytes; ++b) data |= (uint64_t)req[in++] << (8U * b);
                swd_write_bits(data, nbits);
            }
        }
        return out;
    }

    case ID_DAP_SWD_CONFIGURE:
        if (req_len < 2U) break;
        swd_set_turnaround((uint8_t)((req[1] & 0x03U) + 1U));
        swd_set_data_phase((req[1] & 0x04U) ? 1U : 0U);
        resp[1] = DAP_OK;
        return 2U;

    case ID_DAP_TRANSFER_CONFIGURE:
        if (req_len < 6U) break;
        transfer_idle_cycles = req[1];
        transfer_retry = (uint16_t)req[2] | ((uint16_t)req[3] << 8);
        match_retry = (uint16_t)req[4] | ((uint16_t)req[5] << 8);
        if (transfer_retry == 0U) transfer_retry = 1U;
        resp[1] = DAP_OK;
        return 2U;

    case ID_DAP_TRANSFER:
        return dap_transfer(req, req_len, resp);

    case ID_DAP_TRANSFER_BLOCK:
        return dap_transfer_block(req, req_len, resp);

    case ID_DAP_TRANSFER_ABORT:
        return dap_todo_empty(resp);

    case ID_DAP_WRITE_ABORT: {
        uint32_t data = req_len >= 6U ? get_u32(&req[2]) : 0x1eU;
        (void)swd_transfer_retry(0U, &data);
        resp[1] = DAP_OK;
        return 2U;
    }

    case ID_DAP_RESET_TARGET:
        swd_reset_target(10000U);
        resp[1] = DAP_OK;
        resp[2] = 0U;
        return 3U;

    case ID_DAP_JTAG_SEQUENCE:
    case ID_DAP_JTAG_CONFIGURE:
    case ID_DAP_JTAG_IDCODE:
        return dap_todo_empty(resp);

    case ID_DAP_SWO_TRANSPORT:
    case ID_DAP_SWO_MODE:
    case ID_DAP_SWO_BAUDRATE:
    case ID_DAP_SWO_CONTROL:
    case ID_DAP_SWO_STATUS:
    case ID_DAP_SWO_DATA:
    case ID_DAP_SWO_EXTENDED_STATUS:
        return dap_todo_empty(resp);

    case ID_DAP_UART_TRANSPORT:
    case ID_DAP_UART_CONFIGURE:
    case ID_DAP_UART_TRANSFER:
    case ID_DAP_UART_CONTROL:
    case ID_DAP_UART_STATUS:
        return dap_todo_empty(resp);

    case ID_DAP_QUEUE_COMMANDS:
    case ID_DAP_EXECUTE_COMMANDS:
        return dap_todo_empty(resp);

    default:
        resp[1] = DAP_ERROR;
        return 2U;
    }

    resp[0] = DAP_ERROR;
    return 1U;
}

static uint16_t dap_info(uint8_t id, uint8_t *resp)
{
    const char *s = "";

    switch (id) {
    case DAP_ID_VENDOR: s = "ProbePoC"; break;
    case DAP_ID_PRODUCT: s = "UART CMSIS-DAP"; break;
    case DAP_ID_SER_NUM: s = "L053-F407-001"; break;
    case DAP_ID_FW_VER: s = "0.1"; break;
    case DAP_ID_CAPABILITIES:
        resp[1] = 1U;
        resp[2] = 0x01U;
        return 3U;
    case DAP_ID_PACKET_COUNT:
        resp[1] = 1U;
        resp[2] = 1U;
        return 3U;
    case DAP_ID_PACKET_SIZE:
        resp[1] = 2U;
        resp[2] = DAP_PACKET_SIZE & 0xffU;
        resp[3] = DAP_PACKET_SIZE >> 8;
        return 4U;
    default:
        resp[1] = 0U;
        return 2U;
    }

    uint8_t n = (uint8_t)strlen(s);
    resp[1] = n + 1U;
    memcpy(&resp[2], s, n + 1U);
    return (uint16_t)(2U + n + 1U);
}

static uint16_t dap_todo_empty(uint8_t *resp)
{
    resp[1] = DAP_ERROR;
    return 2U;
}

static uint16_t dap_transfer(const uint8_t *req, uint16_t req_len, uint8_t *resp)
{
    if (req_len < 3U) {
        resp[1] = 0U;
        resp[2] = 0x8U;
        return 3U;
    }

    uint8_t count = req[2];
    uint16_t in = 3U;
    uint16_t out = 3U;
    uint8_t done = 0U;
    uint8_t status = SWD_ACK_OK;
    bool posted_ap_read = false;
    uint32_t posted_data = 0;

    for (uint8_t i = 0; i < count; ++i) {
        if (in >= req_len) { status = 0x8U; break; }
        uint8_t r = req[in++];
        uint32_t data = 0;

        if (r & DAP_TRANSFER_MATCH_MASK) {
            if (in + 4U > req_len) { status = 0x8U; break; }
            match_mask = get_u32(&req[in]);
            in += 4U;
            done++;
            continue;
        }

        if ((r & DAP_TRANSFER_RNW) == 0U) {
            if (in + 4U > req_len) { status = 0x8U; break; }
            data = get_u32(&req[in]);
            in += 4U;
            if (posted_ap_read) {
                status = swd_transfer_retry(DP_RDBUFF_REQ, &data);
                if (status != SWD_ACK_OK) break;
                put_u32(&resp[out], data);
                out += 4U;
                posted_ap_read = false;
            }
            status = swd_transfer_retry(r & 0x0fU, &data);
            if (status != SWD_ACK_OK) break;
            done++;
            continue;
        }

        if (posted_ap_read && ((r & (DAP_TRANSFER_APNDP | DAP_TRANSFER_MATCH_VALUE)) != DAP_TRANSFER_APNDP)) {
            status = swd_transfer_retry(DP_RDBUFF_REQ, &data);
            if (status != SWD_ACK_OK) break;
            put_u32(&resp[out], data);
            out += 4U;
            posted_ap_read = false;
        }

        if (r & DAP_TRANSFER_MATCH_VALUE) {
            if (in + 4U > req_len) { status = 0x8U; break; }
            uint32_t match = get_u32(&req[in]);
            in += 4U;
            if (r & DAP_TRANSFER_APNDP) {
                status = swd_transfer_retry(r & 0x0fU, NULL);
                if (status != SWD_ACK_OK) break;
            }
            for (uint16_t retry = 0; retry <= match_retry; ++retry) {
                status = swd_transfer_retry(r & 0x0fU, &data);
                if (status != SWD_ACK_OK) break;
                if ((data & match_mask) == match) break;
            }
            if ((data & match_mask) != match) status = 0x10U;
            if (status != SWD_ACK_OK) break;
            done++;
            continue;
        }

        if (r & DAP_TRANSFER_APNDP) {
            if (posted_ap_read) {
                status = swd_transfer_retry(r & 0x0fU, &posted_data);
                if (status != SWD_ACK_OK) break;
                put_u32(&resp[out], posted_data);
                out += 4U;
            } else {
                status = swd_transfer_retry(r & 0x0fU, &data);
                if (status != SWD_ACK_OK) break;
                posted_ap_read = true;
            }
        } else {
            if (posted_ap_read) {
                status = swd_transfer_retry(DP_RDBUFF_REQ, &data);
                if (status != SWD_ACK_OK) break;
                put_u32(&resp[out], data);
                out += 4U;
                posted_ap_read = false;
            }
            status = swd_transfer_retry(r & 0x0fU, &data);
            if (status != SWD_ACK_OK) break;
            put_u32(&resp[out], data);
            out += 4U;
        }
        done++;
    }

    if (status == SWD_ACK_OK && posted_ap_read) {
        uint32_t data = 0;
        status = swd_transfer_retry(DP_RDBUFF_REQ, &data);
        if (status == SWD_ACK_OK) {
            put_u32(&resp[out], data);
            out += 4U;
        }
    }

    resp[1] = done;
    resp[2] = status;
    return out;
}

static uint16_t dap_transfer_block(const uint8_t *req, uint16_t req_len, uint8_t *resp)
{
    if (req_len < 5U) {
        resp[1] = 0U;
        resp[2] = 0U;
        resp[3] = 0x8U;
        return 4U;
    }

    uint16_t count = (uint16_t)req[2] | ((uint16_t)req[3] << 8);
    uint8_t request = req[4] & 0x0fU;
    uint16_t done = 0U;
    uint16_t in = 5U;
    uint16_t out = 4U;
    uint8_t status = SWD_ACK_OK;
    uint32_t data = 0;

    if (count == 0U) {
        resp[1] = 0U;
        resp[2] = 0U;
        resp[3] = 0U;
        return 4U;
    }

    if (request & DAP_TRANSFER_RNW) {
        if (request & DAP_TRANSFER_APNDP) {
            status = swd_transfer_retry(request, NULL);
            if (status != SWD_ACK_OK) goto end;
        }

        while (done < count) {
            uint8_t this_request = request;
            if ((request & DAP_TRANSFER_APNDP) && (done + 1U == count)) {
                this_request = DP_RDBUFF_REQ;
            }

            status = swd_transfer_retry(this_request, &data);
            if (status != SWD_ACK_OK) break;
            if (out + 4U > DAP_PACKET_SIZE) {
                status = 0x8U;
                break;
            }
            put_u32(&resp[out], data);
            out += 4U;
            done++;
        }
    } else {
        while (done < count) {
            if (in + 4U > req_len) {
                status = 0x8U;
                break;
            }
            data = get_u32(&req[in]);
            in += 4U;
            status = swd_transfer_retry(request, &data);
            if (status != SWD_ACK_OK) break;
            done++;
        }
        if (status == SWD_ACK_OK) (void)swd_transfer_retry(DP_RDBUFF_REQ, NULL);
    }

end:
    resp[1] = (uint8_t)done;
    resp[2] = (uint8_t)(done >> 8);
    resp[3] = status;
    return out;
}

static uint8_t swd_transfer_retry(uint8_t request, uint32_t *data)
{
    uint8_t ack = SWD_ACK_WAIT;

    for (uint16_t i = 0; i <= transfer_retry; ++i) {
        ack = swd_transfer(request, data);
        if (ack != SWD_ACK_WAIT) break;
        swd_idle_cycles(8U);
    }
    transfer_idle();
    return ack;
}

static void transfer_idle(void)
{
    if (transfer_idle_cycles) swd_idle_cycles(transfer_idle_cycles);
}

static uint16_t crc16_update(uint16_t crc, uint8_t data)
{
    crc ^= data;
    for (uint8_t i = 0; i < 8U; ++i) crc = (crc & 1U) ? (crc >> 1) ^ 0xa001U : crc >> 1;
    return crc;
}

static uint16_t crc16(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xffffU;
    for (uint16_t i = 0; i < len; ++i) crc = crc16_update(crc, data[i]);
    return crc;
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
