/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file uart_proto.c
 * @brief NAS -> 屏 的像素流协议（占位实现，等硬件确认后补全）
 *
 * 协议设计（草案）：
 *   帧头 | 命令 | 参数 | 数据
 *   因为 DA14585 只有 96KB RAM，而一帧 240*320*2=150KB 装不下，
 *   所以必须分块传输：一次发一个矩形块，屏直接写进对应窗口，不需要帧缓冲。
 ****************************************************************************************
 */

#include "board.h"
#include "uart.h"

/* 协议常量 —— 待定稿 */
#define PROTO_HDR0      0xA5
#define PROTO_HDR1      0x5A

void uart_proto_init(void)
{
    /* TODO: 初始化 UART2，接 DBG_UART_BAUDRATE */
}

void uart_proto_poll(void)
{
    /* TODO: 收帧 -> 解析 -> st7789_set_window + st7789_write_pixels */
}
