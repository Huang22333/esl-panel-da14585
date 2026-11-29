/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file user_periph_setup.h
 * @brief SDK 要求的工程级外设配置头
 *
 * arch_system.c 会 include 这个文件，需要 UART2 参数、USER_WDG_CFG、periph_init()。
 ****************************************************************************************
 */

#ifndef _USER_PERIPH_SETUP_H_
#define _USER_PERIPH_SETUP_H_

#include "uart.h"
#include "gpio.h"
#include "board.h"

/* 0 允许软件冻结，CFG_WDOG 仍控制是否启用看门狗。 */
#ifndef USER_WDG_CFG
#define USER_WDG_CFG                (0)
#endif

/* UART2 —— 与 board.h 保持一致 */
#define UART2_TX_PORT               DBG_UART_TX_PORT
#define UART2_TX_PIN                DBG_UART_TX_PIN
#define UART2_RX_PORT               DBG_UART_RX_PORT
#define UART2_RX_PIN                DBG_UART_RX_PIN

#define UART2_BAUDRATE              DBG_UART_BAUDRATE
#define UART2_DATABITS              UART_DATABITS_8
#define UART2_PARITY                UART_PARITY_NONE
#define UART2_STOPBITS              UART_STOPBITS_1
#define UART2_AFCE                  UART_AFCE_DIS
#define UART2_FIFO                  UART_FIFO_EN
#define UART2_TX_FIFO_LEVEL         UART_TX_FIFO_LEVEL_0
#define UART2_RX_FIFO_LEVEL         UART_RX_FIFO_LEVEL_0

void periph_init(void);

#endif /* _USER_PERIPH_SETUP_H_ */
