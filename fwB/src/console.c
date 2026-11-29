/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 * @file console.c
 * @brief 调试串口实现 —— 直接用 SDK 的 uart 驱动，不引 printf
 */
#include "console.h"
#include "board.h"
#include "uart.h"
#include "gpio.h"

static bool s_ready = false;

/* UART 时钟异常时放弃该字节，异常处理和主循环都不无限等待 TX。 */
static bool con_putchar(uint8_t c)
{
    for (unsigned tries = 0; tries < 4096U; tries++)
    {
        if (uart_txfifo_not_full_getf(UART2))
        {
            uart_thr_setf(UART2, c);
            return true;
        }
    }
    return false;
}

void con_init(void)
{
    /* P0_4 = UART2_TX, P0_5 = UART2_RX（见 board.h） */
    GPIO_ConfigurePin(DBG_UART_TX_PORT, DBG_UART_TX_PIN, OUTPUT, PID_UART2_TX, false);
    GPIO_ConfigurePin(DBG_UART_RX_PORT, DBG_UART_RX_PIN, INPUT,  PID_UART2_RX, false);

    static const uart_cfg_t cfg = {
        .baud_rate        = UART_BAUDRATE_115200,
        .data_bits        = UART_DATABITS_8,
        .parity           = UART_PARITY_NONE,
        .stop_bits        = UART_STOPBITS_1,
        .auto_flow_control= UART_AFCE_DIS,
        .use_fifo         = UART_FIFO_EN,
        .tx_fifo_tr_lvl   = UART_TX_FIFO_LEVEL_0,
        .rx_fifo_tr_lvl   = UART_RX_FIFO_LEVEL_0,
    };
    uart_initialize(UART2, &cfg);
    s_ready = true;
}

void con_str(const char *s)
{
    if (!s_ready) return;
    while (*s && con_putchar((uint8_t)*s)) s++;
}

static const char HEX[] = "0123456789ABCDEF";

void con_hex(uint32_t v, uint8_t digits)
{
    if (!s_ready) return;
    con_str("0x");
    for (int8_t i = digits - 1; i >= 0; i--)
    {
        if (!con_putchar((uint8_t)HEX[(v >> (i * 4)) & 0xF])) return;
    }
}

void con_dec(uint32_t v)
{
    if (!s_ready) return;
    char buf[11];
    uint8_t n = 0;
    do {
        buf[n++] = '0' + (v % 10);
        v /= 10;
    } while (v);
    while (n && con_putchar((uint8_t)buf[n - 1])) n--;
}

void con_nl(void)
{
    if (!s_ready) return;
    con_str("\r\n");
}

void con_kv(const char *key, uint32_t val)
{
    con_str(key);
    con_str(" = ");
    con_dec(val);
    con_nl();
}

void con_kv_hex(const char *key, uint32_t val)
{
    con_str(key);
    con_str(" = ");
    con_hex(val, 8);
    con_nl();
}

void con_kv_dec(const char *key, uint32_t val)
{
    con_kv(key, val);
}
