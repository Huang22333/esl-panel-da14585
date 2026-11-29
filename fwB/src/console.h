/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 * @file dbg.h
 * @brief 调试串口输出（UART2, P0_4 TX / P0_5 RX, 115200 8N1）
 *
 * 用途：屏幕上看不到日志，这是唯一的诊断窗口。
 *
 * ⚠️ P0_5 同时是外挂 SPI Flash 的 MISO。
 *   - **烧录时**会冲突：SST 用 P0_4/P0_5 和芯片里的 flash_programmer 通信，
 *     此时应用没在跑，不影响。
 *   - **运行时**不冲突：固件已被 bootloader 拷进 RAM，不读 flash，P0_5 空闲。
 *   - 将来若要读 flash 存字库，需把其中一方改到别的脚（P1_2/P1_3 空闲）。
 */
#ifndef _CONSOLE_H_
#define _CONSOLE_H_

#include <stdint.h>

void con_init(void);

/* 简单的输出函数（不依赖 printf，省 flash） */
void con_str(const char *s);
void con_hex(uint32_t v, uint8_t digits);
void con_dec(uint32_t v);
void con_nl(void);

void con_kv(const char *key, uint32_t val);          /* key = 0x1234ABCD */
void con_kv_hex(const char *key, uint32_t val);
void con_kv_dec(const char *key, uint32_t val);

#endif /* _CONSOLE_H_ */
