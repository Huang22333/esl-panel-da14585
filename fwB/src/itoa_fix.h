/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file itoa_fix.h
 * @brief 解决 SDK 的 itoa 与 C99 标准库 itoa 冲突
 *
 * SDK 的 uart_utils.c 定义了 void itoa(int, char[])，而 newlib 的 stdlib.h
 * 声明了 char *itoa(int, char *, int) —— 同名不同签名，GCC 下会报
 * "conflicting types for 'itoa'"（Keil 的 ARM 库没有这个函数，所以 SDK 没遇到）。
 *
 * 解法：在包含 uart_utils.c 之前把 SDK 的 itoa 改名。
 ****************************************************************************************
 */
#ifndef _ITOA_FIX_H_
#define _ITOA_FIX_H_

/* newlib 的 stdlib.h 里已有 itoa，把 SDK 的改名即可 */
#define itoa sdk_itoa

#endif /* _ITOA_FIX_H_ */
