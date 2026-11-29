/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file crt0.c
 * @brief 最小 C 启动入口
 *
 * 为什么需要这个文件：
 *   SDK 的 startup_DA14585_586.S 里 Reset_Handler 已经完成了
 *   copy table（.data 从 flash 搬到 RAM）和 zero table（.bss 清零），
 *   最后 `bl _start`。而 _start 是 newlib crt0 提供的，
 *   我们链接时用了 -nostartfiles（避免和 Keil 风格的启动文件冲突），
 *   所以自己补一个最小的。
 *
 *   ⚠️ 不要再在这里做数据搬运/清零 —— Reset_Handler 已经做了，重复会清掉已初始化的数据。
 ****************************************************************************************
 */

extern int main(void);
#include <stdint.h>

/* SDK 的 ldscript 写的是 KEEP(*(stack))（少了点号），而 startup.S 定义的段名
   是 .stack → 匹配不上，整个 .stack 被丢弃，__StackTop 退化成 __bss_end__，
   栈大小 = 0（栈会向下压进 .bss/.data）。这里补一个名为 stack 的段。 */
#ifndef __STACK_SIZE
#define __STACK_SIZE 0x600
#endif
__attribute__((section("stack"), aligned(8), used))
static uint8_t __stack_area[__STACK_SIZE];

void _start(void)
{
    main();

    /* main 不应该返回 */
    while (1)
    {
        __asm volatile ("nop");
    }
}
