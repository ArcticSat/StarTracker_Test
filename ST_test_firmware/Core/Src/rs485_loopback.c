/*
 * rs485_loopback.c
 *
 * RS-422 loopback self-test: STM32 USART1 -> Pmod driver (Y/Z) -> loop wires
 * -> Pmod receiver (A/B) -> USART1 RX. Results are printed on the VCP
 * (USART2, 115200 8N1).
 *
 * Unlike the ST-16 path (which turns the receiver OFF while transmitting),
 * this test keeps the driver and receiver enabled together (DE=1, ~RE=0),
 * which is what full-duplex RS-422 loopback needs. It runs as the only
 * RS-485 task, so TX and RX never race each other.
 *
 * Tests:
 *   1. Byte-by-byte: every value 0x00..0xFF sent and read back one at a time.
 *   2. Burst: a 64-byte frame sent back-to-back at full baud, received by DMA
 *      (DMA1_Channel5), to catch framing/timing problems single bytes hide.
 *   3. Control-line checks (informational): DE low and ~RE high should each
 *      stop the echo. These depend on the transceiver's idle/fail-safe
 *      behaviour, so they are reported as INFO, not pass/fail.
 *   4. Interactive echo (runs forever after 1-3): type a line on the VCP,
 *      press Enter, see what came back over RS-422.
 */
#include "rs485_loopback.h"
#include "main.h"
#include "cmsis_os.h"
#include "nsp_slip.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

/* Whole module only exists in the loopback build (it defines an IRQ handler). */
#if RS485_LOOPBACK_TEST

extern UART_HandleTypeDef huart1; /* RS-422 via PmodRS485 */
extern UART_HandleTypeDef huart2; /* VCP: USB serial to your computer */

/*
 * VCP receive ring buffer, filled by USART2_IRQHandler. A serial monitor
 * sends a whole line at once (~87 us per byte at 115200), far faster than
 * a task polling once per 1 ms tick can keep up with, so RX must be
 * interrupt driven or USART2's single-byte register overruns.
 */
static volatile uint8_t s_vcp_rx[256];
static volatile uint8_t s_vcp_head; /* written by ISR  */
static volatile uint8_t s_vcp_tail; /* written by task */

void USART2_IRQHandler(void)
{
    uint32_t isr = USART2->ISR;

    if (isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) {
        USART2->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NCF;
    }
    if (isr & USART_ISR_RXNE) {
        uint8_t c = (uint8_t)USART2->RDR;
        uint8_t next = (uint8_t)(s_vcp_head + 1U);
        if (next != s_vcp_tail) { /* drop byte if buffer full */
            s_vcp_rx[s_vcp_head] = c;
            s_vcp_head = next;
        }
    }
}

static void prvVcpRxStart(void)
{
    s_vcp_head = s_vcp_tail = 0;
    USART2->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NCF;
    HAL_NVIC_SetPriority(USART2_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    SET_BIT(USART2->CR1, USART_CR1_RXNEIE);
}

static bool prvVcpGet(uint8_t *c)
{
    if (s_vcp_tail == s_vcp_head) {
        return false;
    }
    *c = s_vcp_rx[s_vcp_tail];
    s_vcp_tail = (uint8_t)(s_vcp_tail + 1U);
    return true;
}

/*
 * Pull PA10 (USART1 RX) up. If the Pmod's receiver output isn't actually
 * driving this pin (wrong wire, ~RE high, Pmod unpowered) a floating input
 * picks up noise/crosstalk and decodes "fake" bytes; with a pull-up it
 * idles high and simply reads nothing.
 */
static void prvRxPullUp(void)
{
    GPIO_InitTypeDef g = {0};
    g.Pin = GPIO_PIN_10;
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &g);
}

#define LB_BYTE_TIMEOUT_MS   5U
#define LB_BURST_LEN         64U
#define LB_BURST_TIMEOUT_MS  50U
#define LB_MAX_REPORTED_ERRS 8U
/* 1 = also run DC/byte/burst/control-line tests and interactive echo. */
#define LB_LINK_TESTS        0
#define LB_LINE_MAX          120U  /* same buffer size as Digilent's demo */

/*
 * CCM RAM (4 KB, otherwise unused) holds CPU-only buffers so the loopback
 * build fits the 12 KB SRAM. CCM is NOT zeroed at startup and DMA cannot
 * reach it on the F303: only put buffers here that are written before
 * being read and are never a DMA target.
 */
#define LB_CCM __attribute__((section(".ccmram")))

LB_CCM static uint8_t s_burst_tx[LB_BURST_LEN];
static uint8_t s_burst_rx[LB_BURST_LEN];

static void prvSetLines(bool de, bool n_re)
{
    HAL_GPIO_WritePin(RS485_DE_GPIO_Port, RS485_DE_Pin,
                      de ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(RS485_nRE_GPIO_Port, RS485_nRE_Pin,
                      n_re ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* Drop anything stale in the RX data register and clear error flags. */
static void prvFlushRx(void)
{
    uint8_t dummy;
    __HAL_UART_CLEAR_FLAG(&huart1, UART_CLEAR_OREF | UART_CLEAR_FEF |
                                   UART_CLEAR_NEF | UART_CLEAR_PEF);
    while (HAL_UART_Receive(&huart1, &dummy, 1, 0) == HAL_OK) {
    }
    __HAL_UART_CLEAR_FLAG(&huart1, UART_CLEAR_OREF | UART_CLEAR_FEF |
                                   UART_CLEAR_NEF | UART_CLEAR_PEF);
}

/*
 * DC path check, no UART involved. PA9 (TX) becomes a plain GPIO output and
 * PA10 (RX) a GPIO input with a PULL-DOWN, so we can tell "Pmod receiver is
 * actively driving RX" from "RX wire is open / Pmod unpowered".
 */
static void prvPinMode(uint32_t pin, uint32_t mode, uint32_t pull)
{
    GPIO_InitTypeDef g = {0};
    g.Pin = pin;
    g.Mode = mode;
    g.Pull = pull;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &g);
}

static int prvDcCase(bool de, bool n_re, bool tx)
{
    prvSetLines(de, n_re);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_9, tx ? GPIO_PIN_SET : GPIO_PIN_RESET);
    vTaskDelay(pdMS_TO_TICKS(2));
    return HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_10) == GPIO_PIN_SET ? 1 : 0;
}

static bool prvTestDcPath(void)
{
    prvPinMode(GPIO_PIN_9, GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
    prvPinMode(GPIO_PIN_10, GPIO_MODE_INPUT, GPIO_PULLDOWN);

    int a = prvDcCase(true, false, true);   /* drive 1, listen  -> expect 1 */
    int b = prvDcCase(true, false, false);  /* drive 0, listen  -> expect 0 */
    int c = prvDcCase(true, true, true);    /* drive 1, RX off  -> expect 0 */
    int d = prvDcCase(false, false, false); /* driver off       -> fail-safe */

    /* Back to UART mode: TX idle-high AF, RX AF with pull-up. */
    prvPinMode(GPIO_PIN_9, GPIO_MODE_AF_PP, GPIO_NOPULL);
    prvPinMode(GPIO_PIN_10, GPIO_MODE_AF_PP, GPIO_PULLUP);
    prvSetLines(true, false);

    printf("[LB] Test 0 DC path (RX pulled DOWN; 1 = Pmod driving RX high):\r\n"
           "[LB]   TX=1 DE=1 ~RE=0 -> RX=%d (expect 1)\r\n"
           "[LB]   TX=0 DE=1 ~RE=0 -> RX=%d (expect 0)\r\n"
           "[LB]   TX=1 DE=1 ~RE=1 -> RX=%d (expect 0: receiver off)\r\n"
           "[LB]   TX=0 DE=0 ~RE=0 -> RX=%d (info: bus idle fail-safe)\r\n",
           a, b, c, d);

    bool pass = (a == 1) && (b == 0);
    if (a == 0 && b == 0 && d == 0) {
        printf("[LB]   RX never driven: Pmod pin 3 (RXD) -> D0 not connected,\r\n"
               "[LB]   Pmod unpowered (pin 6 3.3V / pin 5 GND), or ~RE (pin 1) not low.\r\n");
    } else if (a == 1 && b == 1) {
        printf("[LB]   RX stuck high: receiver works but sees no data from the\r\n"
               "[LB]   driver: Pmod pin 2 (TXD) <- D1, DE (pin 4) <- A2, or Y->A/Z->B loop.\r\n");
    } else if (a == 0 && b == 1) {
        printf("[LB]   RX inverted: one loop pair is crossed (Y->B / Z->A).\r\n");
    }
    if (pass && c == 1) {
        printf("[LB]   Note: ~RE high did not release RX (pin 1 wiring?).\r\n");
    }
    printf("[LB] Test 0 DC path -> %s\r\n", pass ? "PASS" : "FAIL");
    return pass;
}

/* Send one byte, try to read one back. Returns true if a byte arrived. */
static bool prvEcho(uint8_t tx, uint8_t *rx)
{
    prvFlushRx();
    if (HAL_UART_Transmit(&huart1, &tx, 1, 10) != HAL_OK) {
        return false;
    }
    return HAL_UART_Receive(&huart1, rx, 1, LB_BYTE_TIMEOUT_MS) == HAL_OK;
}

static bool prvTestBytes(void)
{
    unsigned ok = 0, wrong = 0, missing = 0, reported = 0;

    for (unsigned v = 0; v < 256U; v++) {
        uint8_t rx = 0;
        if (!prvEcho((uint8_t)v, &rx)) {
            missing++;
            if (reported++ < LB_MAX_REPORTED_ERRS) {
                printf("  sent 0x%02X -> no echo\r\n", v);
            }
        } else if (rx != (uint8_t)v) {
            wrong++;
            if (reported++ < LB_MAX_REPORTED_ERRS) {
                printf("  sent 0x%02X -> got 0x%02X\r\n", v, rx);
            }
        } else {
            ok++;
        }
    }

    printf("[LB] Test 1 byte-by-byte: %u ok, %u wrong, %u missing -> %s\r\n",
           ok, wrong, missing, (ok == 256U) ? "PASS" : "FAIL");

    if (missing == 256U) {
        printf("[LB]   Nothing came back at all: check Y->A / Z->B loop wires,\r\n"
               "[LB]   Pmod J1 pins 2/3 <-> D0/D1 (try swapping them), DE->A2,\r\n"
               "[LB]   ~RE->A3, and Pmod 3.3V/GND.\r\n");
    } else if (ok > 0U && missing > 0U) {
        printf("[LB]   Intermittent: suspect a floating/loose RX wire, TX/RX swapped\r\n"
               "[LB]   at Pmod pins 2/3, or the Pmod not powered from its VCC pin.\r\n");
    } else if (wrong > 0U && (wrong + missing) == 256U) {
        printf("[LB]   Every byte corrupted: check for A/B or Y/Z swapped\r\n"
               "[LB]   (inverted data), or a baud mismatch.\r\n");
    }
    return ok == 256U;
}

static bool prvTestBurst(void)
{
    for (unsigned i = 0; i < LB_BURST_LEN; i++) {
        /* Mix of edge patterns plus SLIP END/ESC bytes used by NSP. */
        static const uint8_t pat[] = { 0x55, 0xAA, 0x00, 0xFF, 0xC0, 0xDB };
        s_burst_tx[i] = (i < sizeof(pat)) ? pat[i] : (uint8_t)(i * 37U + 11U);
    }
    memset(s_burst_rx, 0, sizeof(s_burst_rx));

    prvFlushRx();
    if (HAL_UART_Receive_DMA(&huart1, s_burst_rx, LB_BURST_LEN) != HAL_OK) {
        printf("[LB] Test 2 burst: could not start DMA RX -> FAIL\r\n");
        return false;
    }
    (void)HAL_UART_Transmit(&huart1, s_burst_tx, LB_BURST_LEN, 100);

    uint32_t start = HAL_GetTick();
    while (huart1.RxState != HAL_UART_STATE_READY &&
           (HAL_GetTick() - start) < LB_BURST_TIMEOUT_MS) {
        vTaskDelay(1);
    }

    unsigned received = LB_BURST_LEN - __HAL_DMA_GET_COUNTER(huart1.hdmarx);
    if (huart1.RxState != HAL_UART_STATE_READY) {
        (void)HAL_UART_AbortReceive(&huart1);
    }

    unsigned mismatches = 0, first_bad = LB_BURST_LEN;
    for (unsigned i = 0; i < received; i++) {
        if (s_burst_rx[i] != s_burst_tx[i]) {
            if (mismatches++ == 0U) {
                first_bad = i;
            }
        }
    }

    bool pass = (received == LB_BURST_LEN) && (mismatches == 0U);
    printf("[LB] Test 2 burst %u B: %u received, %u mismatched -> %s\r\n",
           LB_BURST_LEN, received, mismatches, pass ? "PASS" : "FAIL");
    if (first_bad < LB_BURST_LEN) {
        printf("[LB]   first mismatch at [%u]: sent 0x%02X got 0x%02X\r\n",
               first_bad, s_burst_tx[first_bad], s_burst_rx[first_bad]);
    }
    return pass;
}

static void prvTestControlLines(void)
{
    uint8_t rx;

    prvSetLines(false, false); /* driver off, receiver on */
    bool echo_de_off = prvEcho(0x5A, &rx);
    printf("[LB] INFO DE low  (driver off):   %s\r\n",
           echo_de_off ? "echo seen (DE may not be wired/controlling)"
                       : "no echo (expected)");

    prvSetLines(true, true); /* driver on, receiver off */
    bool echo_re_off = prvEcho(0x5A, &rx);
    printf("[LB] INFO ~RE high (receiver off): %s\r\n",
           echo_re_off ? "echo seen (~RE may not be wired/controlling)"
                       : "no echo (expected)");
}

/*
 * Test 3: NSP/SLIP framing over the loop, using the project's real encoder
 * (nsp_slip_send) and decoder (nsp_slip_process_bytes). Each frame is
 * captured by DMA while it is sent, then decoded and compared field by
 * field. A copy with one byte flipped is also fed in: the CRC must reject it.
 */
#define LB_NSP_MAX_DATA  200U
#define LB_NSP_RX_SIZE   (2U * (5U + LB_NSP_MAX_DATA) + 8U)

static uint8_t s_nsp_rx[LB_NSP_RX_SIZE];
static unsigned s_nsp_rx_len;
LB_CCM static nsp_slip_decoder_t s_nsp_dec;
LB_CCM static uint8_t s_nsp_exp_data[LB_NSP_MAX_DATA];
static uint8_t s_nsp_exp_dest, s_nsp_exp_src, s_nsp_exp_ctrl;
static uint16_t s_nsp_exp_len;
static unsigned s_nsp_frames, s_nsp_matches;

/* Hex dump, 16 bytes per line, SLIP FEND/FESC bytes marked with brackets. */
static void prvHexDump(const char *label, const uint8_t *buf, unsigned len)
{
    printf("[LB]   %s (%u B):", label, len);
    for (unsigned i = 0; i < len; i++) {
        if ((i % 16U) == 0U) {
            printf("\r\n[LB]     %04X:", i);
        }
        if (buf[i] == SLIP_FEND || buf[i] == SLIP_FESC) {
            printf("[%02X]", buf[i]);
        } else {
            printf(" %02X ", buf[i]);
        }
    }
    printf("\r\n");
}

/* send_func for nsp_slip_send(): capture the echo by DMA while sending. */
static void prvNspSendCapture(const uint8_t *buf, size_t len)
{
    s_nsp_rx_len = 0;
    if (len > LB_NSP_RX_SIZE) {
        printf("[LB]   frame %u B too big for capture buffer\r\n", (unsigned)len);
        return;
    }
    prvFlushRx();
    if (HAL_UART_Receive_DMA(&huart1, s_nsp_rx, LB_NSP_RX_SIZE) != HAL_OK) {
        return;
    }
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)len, 200);

    /* Wait until the line has been quiet for 3 ms, then stop DMA. */
    unsigned last = 0;
    for (int quiet = 0; quiet < 3; ) {
        vTaskDelay(1);
        unsigned now = LB_NSP_RX_SIZE - __HAL_DMA_GET_COUNTER(huart1.hdmarx);
        quiet = (now == last) ? quiet + 1 : 0;
        last = now;
    }
    s_nsp_rx_len = last;
    (void)HAL_UART_AbortReceive(&huart1);

    prvHexDump("TX SLIP frame", buf, (unsigned)len);
    prvHexDump("RX echo      ", s_nsp_rx, s_nsp_rx_len);
}

static bool s_nsp_print_decoded;

LB_CCM static uint8_t s_nsp_crc_buf[3U + NSP_MAX_DATA_APP];

static void prvNspCallback(const nsp_message_t *m)
{
    s_nsp_frames++;
    if (s_nsp_print_decoded) {
        printf("[LB]   Decoded NSP: dest=0x%02X src=0x%02X ctrl=0x%02X "
               "(PF=%u B=%u ACK=%u cmd=0x%02X) data_len=%u\r\n",
               m->dest, m->src, m->control,
               (m->control >> 7) & 1U, (m->control >> 6) & 1U,
               (m->control >> 5) & 1U, m->control & 0x1FU, m->data_len);

        /* CRC over dest..data (ICD 6.3.7), sent LSB first (ICD 6.3.8).
         * The decoder only calls back when the received CRC matched, so
         * this is also the CRC that came over the wire. */
        s_nsp_crc_buf[0] = m->dest;
        s_nsp_crc_buf[1] = m->src;
        s_nsp_crc_buf[2] = m->control;
        memcpy(&s_nsp_crc_buf[3], m->data, m->data_len);
        uint16_t crc = nsp_crc16(s_nsp_crc_buf, 3U + m->data_len);
        printf("[LB]   CRC-16 = 0x%04X (on wire LSB first: %02X %02X) -> match\r\n",
               crc, crc & 0xFFU, (crc >> 8) & 0xFFU);
    }
    if (m->dest == s_nsp_exp_dest && m->src == s_nsp_exp_src &&
        m->control == s_nsp_exp_ctrl && m->data_len == s_nsp_exp_len &&
        memcmp(m->data, s_nsp_exp_data, s_nsp_exp_len) == 0) {
        s_nsp_matches++;
    } else {
        printf("[LB]   decoded dest=0x%02X src=0x%02X ctrl=0x%02X len=%u (fields differ)\r\n",
               m->dest, m->src, m->control, m->data_len);
    }
}

static bool prvNspCase(const char *name, uint8_t ctrl, uint16_t len)
{
    /* ICD 6.3.3/Table 9: host 0x11 -> supervisor 0x0A (RS485-0 half duplex) */
    s_nsp_exp_dest = 0x0A;
    s_nsp_exp_src  = 0x11;
    s_nsp_exp_ctrl = ctrl;
    s_nsp_exp_len  = len;

    nsp_slip_send(s_nsp_exp_dest, s_nsp_exp_src, ctrl,
                  s_nsp_exp_data, len, prvNspSendCapture);

    /* 1) Decode the echoed frame: expect exactly one matching message. */
    s_nsp_frames = s_nsp_matches = 0;
    nsp_slip_decoder_init(&s_nsp_dec);
    s_nsp_print_decoded = true;
    nsp_slip_process_bytes(&s_nsp_dec, s_nsp_rx, s_nsp_rx_len, prvNspCallback);
    s_nsp_print_decoded = false;
    bool ok = (s_nsp_frames == 1U) && (s_nsp_matches == 1U);

    /* 2) Corrupt one non-SLIP byte mid-frame: CRC must reject it. */
    bool crc_ok = true;
    if (ok && s_nsp_rx_len > 4U) {
        unsigned i = s_nsp_rx_len / 2U;
        while (i < s_nsp_rx_len - 1U &&
               (s_nsp_rx[i] == SLIP_FEND || s_nsp_rx[i] == SLIP_FESC ||
                s_nsp_rx[i - 1U] == SLIP_FESC)) {
            i++;
        }
        s_nsp_rx[i] ^= 0x01U;
        s_nsp_frames = s_nsp_matches = 0;
        nsp_slip_decoder_init(&s_nsp_dec);
        nsp_slip_process_bytes(&s_nsp_dec, s_nsp_rx, s_nsp_rx_len, prvNspCallback);
        crc_ok = (s_nsp_frames == 0U);
    }

    printf("[LB]   %-22s %3u B data, %3u B on wire: %s%s\r\n",
           name, len, s_nsp_rx_len,
           ok ? "decoded OK" : (s_nsp_rx_len == 0U ? "nothing came back" : "DECODE FAIL"),
           ok ? (crc_ok ? ", bad-CRC rejected" : ", BAD CRC ACCEPTED") : "");
    return ok && crc_ok;
}

static bool prvTestNsp(void)
{
    bool pass = true;

    /* Empty payload (like a PING command). */
    pass = prvNspCase("empty (PING-like)", 0x80U | 0x00U, 0) && pass;

    /* Every SLIP special byte, alone and back-to-back, to exercise escaping. */
    static const uint8_t esc[] = { SLIP_FEND, SLIP_FESC, SLIP_TFEND, SLIP_TFESC,
                                   SLIP_FESC, SLIP_FEND, SLIP_FEND, SLIP_FESC,
                                   0x00, 0xFF, SLIP_FESC, SLIP_TFEND };
    memcpy(s_nsp_exp_data, esc, sizeof(esc));
    pass = prvNspCase("SLIP escape bytes", 0x80U | 0x02U, sizeof(esc)) && pass;

    /* Longer payload, all byte values mixed in. */
    for (unsigned i = 0; i < LB_NSP_MAX_DATA; i++) {
        s_nsp_exp_data[i] = (uint8_t)(i * 73U + 5U);
    }
    pass = prvNspCase("200 B mixed payload", 0x80U | 0x01U, LB_NSP_MAX_DATA) && pass;

    printf("[LB] Test 3 NSP/SLIP framing -> %s\r\n", pass ? "PASS" : "FAIL");
    return pass;
}

/* Print a buffer as text, with non-printable bytes shown as <XX>. */
static void prvPrintEscaped(const uint8_t *buf, unsigned len)
{
    for (unsigned i = 0; i < len; i++) {
        if (buf[i] >= 0x20U && buf[i] < 0x7FU) {
            putchar(buf[i]);
        } else {
            printf("<%02X>", buf[i]);
        }
    }
}

/*
 * Interactive echo, like Digilent's PmodRS485 demo: type a line on the VCP
 * (USART2), press Enter, and it goes out over RS-422 and back. Bytes are
 * sent one at a time and each echo is read before the next, so nothing
 * overruns USART1's single-byte receive register.
 */
static void prvInteractive(void)
{
    LB_CCM static uint8_t line[LB_LINE_MAX];
    LB_CCM static uint8_t echo[LB_LINE_MAX];
    unsigned len = 0;

    prvSetLines(true, false); /* driver + receiver on */
    prvVcpRxStart();
    printf("\r\n[LB] Interactive mode: type a line and press Enter.\r\n"
           "[LB] It is sent over RS-422 and the loopback echo is printed.\r\n"
           "[LB] Press the Nucleo reset button to rerun the automatic tests.\r\n> ");
    fflush(stdout);

    for (;;) {
        uint8_t c;
        if (!prvVcpGet(&c)) {
            vTaskDelay(1); /* ISR buffers anything that arrives meanwhile */
            continue;
        }

        if (c == '\r' || c == '\n') {
            if (len == 0U) {
                continue; /* ignore the \n of a \r\n pair, and empty lines */
            }
            unsigned got = 0;
            for (unsigned i = 0; i < len; i++) {
                uint8_t rx;
                if (prvEcho(line[i], &rx)) {
                    echo[got++] = rx;
                }
            }
            bool match = (got == len) && (memcmp(line, echo, len) == 0);

            printf("\r\n  You typed: ");
            prvPrintEscaped(line, len);
            printf("\r\n  Echo back: ");
            prvPrintEscaped(echo, got);
            printf("\r\n  %u/%u bytes back -> %s\r\n> ",
                   got, len, match ? "MATCH" : "MISMATCH");
            fflush(stdout);
            len = 0;
        } else if (c == 0x08U || c == 0x7FU) { /* backspace / delete */
            if (len > 0U) {
                len--;
                printf("\b \b");
                fflush(stdout);
            }
        } else if (len < LB_LINE_MAX) {
            line[len++] = c;
            putchar(c); /* local echo so you can see what you type */
            fflush(stdout);
        }
    }
}

void vTaskRs485Loopback(void *pvParameters)
{
    (void)pvParameters;

    vTaskDelay(pdMS_TO_TICKS(100));

    prvRxPullUp();
    prvSetLines(true, false); /* full duplex: driver + receiver both on */
    vTaskDelay(pdMS_TO_TICKS(2));

    if (LB_LINK_TESTS) {
        /* Link-level tests (DC path, bytes, burst, control lines) and the
         * interactive echo. Off by default: set LB_LINK_TESTS to 1. */
        printf("\r\n[LB] RS-422 loopback test, USART1 %lu baud\r\n",
               (unsigned long)huart1.Init.BaudRate);
        bool pass = prvTestDcPath();
        pass = prvTestBytes() && pass;
        pass = prvTestBurst() && pass;
        prvTestControlLines();
        printf("[LB] Link tests: %s\r\n", pass ? "PASS" : "FAIL");
    }

    printf("\r\n[LB] NSP/SLIP framing over loopback:\r\n");
    (void)prvTestNsp();

    if (LB_LINK_TESTS) {
        prvInteractive(); /* never returns */
    }
    vTaskDelete(NULL);
}

#endif /* RS485_LOOPBACK_TEST */
