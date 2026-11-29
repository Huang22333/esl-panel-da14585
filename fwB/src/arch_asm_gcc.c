/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file arch_asm_gcc.c
 * @brief 补上 SDK 只在 ARM/IAR 汇编里提供的两个函数
 *
 * 背景：sdk/platform/arch/asm/ 下只有 ARM（Keil）和 IAR 的 arch_asm.s，
 *       没有 GCC 版本。用 GCC 编译时会缺 arch_asm_delay_us。
 *       这里用 C 实现等价功能，逻辑照抄 ARM 版汇编。
 ****************************************************************************************
 */

#include <stdint.h>
#include "datasheet.h"

/**
 * @brief 微秒级忙等，按 16MHz 校准
 *
 * 对应 ARM 版汇编：每次循环 10 个 nop + 减法，共 nof_us 次。
 * 16MHz 下 10 个 nop ≈ 0.625us，加上循环开销约 1us。
 * 注意：这是粗延时，只用于 OTP/SPI 的时序等待，不要求精确。
 */
void arch_asm_delay_us(int nof_us)
{
    while (nof_us-- > 0)
    {
        __NOP(); __NOP(); __NOP(); __NOP(); __NOP();
        __NOP(); __NOP(); __NOP(); __NOP(); __NOP();
    }
}
