/**
 * @file    uart_console.h
 * @brief   Communication layer: interrupt-driven UART console over the
 *          ST-LINK virtual COM port (USART2, 115200 8N1).
 *
 * - printf() is redirected to USART2 (see _write() in uart_console.c).
 * - Received characters are collected by the RX interrupt into a ring
 *   buffer; uart_console_get_line() assembles them into command lines.
 * - Errors (overrun, framing, noise) are counted, and reception is re-armed:
 *   the HAL stops interrupt reception after an error, so without this the
 *   console goes silently deaf (see README, lab 4).
 */
#ifndef APP_UART_CONSOLE_H
#define APP_UART_CONSOLE_H

#include "stm32f4xx_hal.h"
#include <stdbool.h>
#include <stddef.h>

#define CONSOLE_LINE_MAX 48u

typedef struct {
    uint32_t rx_bytes;
    uint32_t rx_dropped;      /* ring buffer full                        */
    uint32_t errors;          /* HAL_UART_ErrorCallback invocations       */
    uint32_t overruns;        /* ORE: byte arrived before the last was read */
    uint32_t rearms;          /* times the main loop had to revive RX     */
    uint32_t last_error_code; /* huart->ErrorCode                         */
} uart_console_stats_t;

void uart_console_init(UART_HandleTypeDef *huart);

/** Returns true when a full line (terminated by Enter) is available. */
bool uart_console_get_line(char *line, size_t maxlen);

/** Call from HAL_UART_RxCpltCallback(). */
void uart_console_rx_isr(const UART_HandleTypeDef *huart);

/** Call from HAL_UART_ErrorCallback() (e.g. overrun) to re-arm reception. */
void uart_console_error_isr(const UART_HandleTypeDef *huart);

/** True if interrupt reception is not running (console is deaf). */
bool uart_console_rx_dead(void);

/** Restart interrupt reception (used by the main-loop self-check and B1). */
void uart_console_rearm(void);

/** Write raw bytes (blocking). */
void uart_console_write(const char *s, size_t len);

const uart_console_stats_t *uart_console_stats(void);

#endif /* APP_UART_CONSOLE_H */
