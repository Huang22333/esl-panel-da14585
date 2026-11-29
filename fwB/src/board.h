/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file board.h
 * @brief 板级定义 —— 引脚、屏幕参数
 *
 * ⚠️ 引脚来自用户提供的 gpio定义.txt（群友整理），只在一种 PCB 上验证过。
 *    另一版 PCB（灯在中间 / 灯在侧边）引脚可能不同，到货后必须实测确认。
 *    实测方法：读 GPIO MODE 寄存器 0x50003000 + port*0x20 + 0x06 + pin*2，
 *    bit0~4 = PID，bit8~9 = 方向（0x000 输入 / 0x100 上拉 / 0x200 下拉 / 0x300 输出）。
 ****************************************************************************************
 */

#ifndef _BOARD_H_
#define _BOARD_H_

#include <stdint.h>
#include "gpio.h"

/* ---------------- 屏幕（ST7789，240x320） ---------------- */
#define LCD_WIDTH               240
#define LCD_HEIGHT              320

#define TFT_RST_PORT            GPIO_PORT_1
#define TFT_RST_PIN             GPIO_PIN_0

#define TFT_DC_PORT             GPIO_PORT_0
#define TFT_DC_PIN              GPIO_PIN_7

#define TFT_CS_PORT             GPIO_PORT_2
#define TFT_CS_PIN              GPIO_PIN_1

#define TFT_SCK_PORT            GPIO_PORT_0
#define TFT_SCK_PIN             GPIO_PIN_1

#define TFT_MOSI_PORT           GPIO_PORT_2
#define TFT_MOSI_PIN            GPIO_PIN_0

/* ⚠️ P2_3 有歧义：用户资料标 TFT_BL（背光），
   网上同款网表实测标"面板电源/使能，拉低整屏黑"。
   两种情况都要求它输出高电平，所以这里统一按"必须为高"处理。 */
#define TFT_BL_PORT             GPIO_PORT_2
#define TFT_BL_PIN              GPIO_PIN_3

/* ---------------- RGB 指示灯（5050 共阳，低电平点亮） ---------------- */
#define LED_RED_PORT            GPIO_PORT_0
#define LED_RED_PIN             GPIO_PIN_2

#define LED_GREEN_PORT          GPIO_PORT_2
#define LED_GREEN_PIN           GPIO_PIN_5

#define LED_BLUE_PORT           GPIO_PORT_2
#define LED_BLUE_PIN            GPIO_PIN_9

/* ---------------- 与 NAS 通信的 UART ----------------
   注意：P0_4/P0_5 是 DA14585 的 UART2 默认脚，也可能是 SWD 的测试点，
   到货后要确认这两个脚有没有引出来、能不能用。 */
#define DBG_UART                UART2
#define DBG_UART_TX_PORT        GPIO_PORT_0
#define DBG_UART_TX_PIN         GPIO_PIN_4
#define DBG_UART_RX_PORT        GPIO_PORT_0
#define DBG_UART_RX_PIN         GPIO_PIN_5
#define DBG_UART_BAUDRATE       UART_BAUDRATE_115200

/* ---------------- 接口 ---------------- */
void board_init(void);
void delay_ms(uint32_t ms);

/* 屏幕 */
void st7789_init(void);
void st7789_shared_flash_read(uint32_t addr, uint8_t *out, unsigned len);
void st7789_fill(uint16_t color);
void st7789_refresh_benchmark(void);
void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void st7789_test_pattern(void);
void st7789_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
void st7789_write_pixels(const uint16_t *pix, uint32_t count);
void st7789_write_be(const uint8_t *pixels, uint32_t length);
void st7789_write_indexed4(const uint8_t *palette_and_indices, uint32_t count);
void st7789_write_mono(const uint8_t *mask, uint32_t count, uint16_t bg, uint16_t fg);

#endif /* _BOARD_H_ */
