/**
 * @file    uart_console.c
 * @brief   Interrupt-driven UART console (communication layer).
 */
#include "app/uart_console.h"
#include "app/ring_buffer.h"
#include "app/diag.h"
#include <string.h>

static UART_HandleTypeDef  *s_huart;
static ring_buffer_t        s_rx_rb;
static uint8_t              s_rx_byte;           /* 1-byte buffer for HAL IT */
static char                 s_line[CONSOLE_LINE_MAX];
static size_t               s_line_len;
static uart_console_stats_t s_stats;

void uart_console_init(UART_HandleTypeDef *huart)
{
    s_huart = huart;
    rb_init(&s_rx_rb);
    s_line_len = 0;
    /* Arm the receive interrupt for the first byte. */
    HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
}

void uart_console_rx_isr(const UART_HandleTypeDef *huart)
{
    if (huart != s_huart) {
        return;
    }
    s_stats.rx_bytes++;
    if (!rb_push(&s_rx_rb, s_rx_byte)) {       /* keep the ISR short   */
        s_stats.rx_dropped++;
    }
    HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1); /* re-arm for next byte */
}

void uart_console_error_isr(const UART_HandleTypeDef *huart)
{
    if (huart != s_huart) {
        return;
    }
    s_stats.errors++;
    s_stats.last_error_code = huart->ErrorCode;
    if (huart->ErrorCode & HAL_UART_ERROR_ORE) {
        s_stats.overruns++;
    }
    /* After an error the HAL has already aborted the Receive_IT transfer.
     * Not re-arming here is the bug that lab 4 reproduces on purpose. */
    if (!g_diag_uart_no_rearm) {
        HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
    }
}

bool uart_console_rx_dead(void)
{
    return s_huart != NULL && s_huart->RxState == HAL_UART_STATE_READY;
}

void uart_console_rearm(void)
{
    if (uart_console_rx_dead()) {
        s_stats.rearms++;
        HAL_UART_Receive_IT(s_huart, &s_rx_byte, 1);
    }
}

void uart_console_write(const char *s, size_t len)
{
    if (s_huart != NULL && len > 0u) {
        HAL_UART_Transmit(s_huart, (const uint8_t *)s, (uint16_t)len, 100);
    }
}

const uart_console_stats_t *uart_console_stats(void)
{
    return &s_stats;
}

bool uart_console_get_line(char *line, size_t maxlen)
{
    uint8_t c;
    while (rb_pop(&s_rx_rb, &c)) {
        if (c == '\r' || c == '\n') {
            if (s_line_len == 0) {
                continue; /* ignore empty lines / CRLF pairs */
            }
            s_line[s_line_len] = '\0';
            strncpy(line, s_line, maxlen - 1);
            line[maxlen - 1] = '\0';
            s_line_len = 0;
            uart_console_write("\r\n", 2);
            return true;
        }
        if ((c == 0x08 || c == 0x7F) && s_line_len > 0) { /* backspace */
            s_line_len--;
            uart_console_write("\b \b", 3);
            continue;
        }
        if (c >= 0x20 && c < 0x7F && s_line_len < CONSOLE_LINE_MAX - 1) {
            s_line[s_line_len++] = (char)c;
            uart_console_write((const char *)&c, 1); /* local echo */
        }
    }
    return false;
}

/* ------------------------------------------------------------------------
 * printf() retargeting. newlib's printf ends up calling _write(); the
 * STM32CubeIDE syscalls.c defines _write() as a weak function, so this
 * strong definition replaces it.
 * ------------------------------------------------------------------------ */
int _write(int file, char *ptr, int len)
{
    (void)file;
    if (s_huart == NULL) {
        return len;
    }
    HAL_UART_Transmit(s_huart, (uint8_t *)ptr, (uint16_t)len, 100);
    return len;
}
