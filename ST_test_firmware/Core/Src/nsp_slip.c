//-------------------------------------------------------------------------------------------------------------------------------------------------------------
// File Description:
//  Functions for NSP SLIP protocol used by Rocket Lab ST16
//
// History
// 2026-08-06 Riley Sweeney
// - Created
//-------------------------------------------------------------------------------------------------------------------------------------------------------------


#include "nsp_slip.h"
#include <string.h>

/* ---------------------------------------------------------------
   CRC-16 as specified in Section 6.3.7 (same polynomial, LSB first)
   --------------------------------------------------------------- */
#define POLY 0x8408  /* bits reversed for LSB first */

uint16_t nsp_crc16(const uint8_t *buf, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        uint8_t ch = buf[i];
        for (int j = 0; j < 8; j++) {
            if ((ch ^ crc) & 0x01)
                crc = (crc >> 1) ^ POLY;
            else
                crc >>= 1;
            ch >>= 1;
        }
    }
    return crc;
}

/* ---------------------------------------------------------------
   SLIP decoder
   --------------------------------------------------------------- */
void nsp_slip_decoder_init(nsp_slip_decoder_t *dec)
{
    dec->idx = 0;
    dec->escape = false;
}

/* File-scope receive message buffer.
 *
 * A full nsp_message_t is 518 bytes — far too large for the RX task
 * stack. Safe as a static: the decoder is driven by a single RX task
 * (st16_test.c vTaskST16Rx), and the reply callback copies the message
 * out synchronously (xQueueSend) before this buffer is reused.
 */
static nsp_message_t s_rx_msg;

static void nsp_slip_decode_byte(nsp_slip_decoder_t *dec, uint8_t b,
                                 void (*callback)(const nsp_message_t *msg))
{
    if (b == SLIP_FEND) {
        /* End of frame: if we collected at least 5 bytes, check CRC */
        if (dec->idx >= 5) {
            uint16_t received_crc = (dec->buf[dec->idx - 1] << 8) |
                                    dec->buf[dec->idx - 2];
            uint16_t computed_crc = nsp_crc16(dec->buf, dec->idx - 2);
            if (received_crc == computed_crc) {
                /* Build a message struct and call callback */
                s_rx_msg.dest    = dec->buf[0];
                s_rx_msg.src     = dec->buf[1];
                s_rx_msg.control = dec->buf[2];
                s_rx_msg.data_len = dec->idx - 5;  /* bytes before CRC */
                if (s_rx_msg.data_len <= NSP_MAX_DATA_APP) {
                    memcpy(s_rx_msg.data, &dec->buf[3], s_rx_msg.data_len);
                    callback(&s_rx_msg);
                }
            }
        }
        /* Reset for next frame */
        dec->idx = 0;
        dec->escape = false;
        return;
    }

    if (dec->escape) {
        /* Translate escaped byte */
        if (b == SLIP_TFEND)      b = SLIP_FEND;
        else if (b == SLIP_TFESC) b = SLIP_FESC;
        dec->escape = false;
    } else if (b == SLIP_FESC) {
        dec->escape = true;
        return;
    }

    /* Store byte if room */
    if (dec->idx < sizeof(dec->buf)) {
        dec->buf[dec->idx++] = b;
    }
    /* else overflow – frame is too long, ignore until next FEND */
}

void nsp_slip_process_bytes(nsp_slip_decoder_t *dec,
                            const uint8_t *data, size_t len,
                            void (*callback)(const nsp_message_t *msg))
{
    for (size_t i = 0; i < len; i++) {
        nsp_slip_decode_byte(dec, data[i], callback);
    }
}

/* ---------------------------------------------------------------
   SLIP encoder & sender
   --------------------------------------------------------------- */

/* File-scope TX buffers — kept off the task stack because a full-size
 * NSP frame (517 B raw, 1036 B worst-case SLIP) plus the caller's
 * frames overflowed the 2 KB ST16Test stack. Safe as statics:
 * nsp_slip_send is only reached from the single ST16Test task through
 * the s_tx_mutex-guarded send wrapper (st16_test.c prvRs485Send). */
static uint8_t s_tx_raw[NSP_MAX_MSG_APP];
static uint8_t s_tx_frame[2 * NSP_MAX_MSG_APP + 2];

void nsp_slip_send(uint8_t dest, uint8_t src, uint8_t control,
                   const uint8_t *data, uint16_t data_len,
                   void (*send_func)(const uint8_t *buf, size_t len))
{
    /* Build plain NSP message in the file-scope TX buffer */
    size_t raw_len = 0;

    s_tx_raw[raw_len++] = dest;
    s_tx_raw[raw_len++] = src;
    s_tx_raw[raw_len++] = control;
    if (data_len > NSP_MAX_DATA_APP) data_len = NSP_MAX_DATA_APP; // clip
    if (data_len > 0) {
        memcpy(&s_tx_raw[raw_len], data, data_len);
        raw_len += data_len;
    }
    /* Append CRC (little endian) */
    uint16_t crc = nsp_crc16(s_tx_raw, raw_len);
    s_tx_raw[raw_len++] = crc & 0xFF;
    s_tx_raw[raw_len++] = (crc >> 8) & 0xFF;

    /* SLIP encode and transmit in 256-byte chunks (for typical UART drivers) */
    size_t tx_idx = 0;

    s_tx_frame[tx_idx++] = SLIP_FEND;
    for (size_t i = 0; i < raw_len; i++) {
        uint8_t b = s_tx_raw[i];
        if (b == SLIP_FEND) {
            s_tx_frame[tx_idx++] = SLIP_FESC;
            s_tx_frame[tx_idx++] = SLIP_TFEND;
        } else if (b == SLIP_FESC) {
            s_tx_frame[tx_idx++] = SLIP_FESC;
            s_tx_frame[tx_idx++] = SLIP_TFESC;
        } else {
            s_tx_frame[tx_idx++] = b;
        }
    }
    s_tx_frame[tx_idx++] = SLIP_FEND;

    send_func(s_tx_frame, tx_idx);
}
