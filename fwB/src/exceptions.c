/**
 ****************************************************************************************
 *
 * @file exceptions.c
 *
 * @brief HardFault and NMI Interrupt Handlers
 *
 * Copyright (C) 2019-2025 Renesas Electronics Corporation and/or its affiliates.
 * All rights reserved. Confidential Information.
 * Modifications for ESL-Panel, 2026: Copyright 2026 Huang22333.
 * NOT Apache-2.0: this file is derived from the Renesas SDK and the
 * modifications are distributed under the original Renesas terms above.
 * See THIRD_PARTY_NOTICES.md section 2.
 *
 * This software ("Software") is supplied by Renesas Electronics Corporation and/or its
 * affiliates ("Renesas"). Renesas grants you a personal, non-exclusive, non-transferable,
 * revocable, non-sub-licensable right and license to use the Software, solely if used in
 * or together with Renesas products. You may make copies of this Software, provided this
 * copyright notice and disclaimer ("Notice") is included in all such copies. Renesas
 * reserves the right to change or discontinue the Software at any time without notice.
 *
 * THE SOFTWARE IS PROVIDED "AS IS". RENESAS DISCLAIMS ALL WARRANTIES OF ANY KIND,
 * WHETHER EXPRESS, IMPLIED, OR STATUTORY, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT. TO THE
 * MAXIMUM EXTENT PERMITTED UNDER LAW, IN NO EVENT SHALL RENESAS BE LIABLE FOR ANY DIRECT,
 * INDIRECT, SPECIAL, INCIDENTAL OR CONSEQUENTIAL DAMAGES ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE, EVEN IF RENESAS HAS BEEN ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGES. USE OF THIS SOFTWARE MAY BE SUBJECT TO TERMS AND CONDITIONS CONTAINED IN
 * AN ADDITIONAL AGREEMENT BETWEEN YOU AND RENESAS. IN CASE OF CONFLICT BETWEEN THE TERMS
 * OF THIS NOTICE AND ANY SUCH ADDITIONAL LICENSE AGREEMENT, THE TERMS OF THE AGREEMENT
 * SHALL TAKE PRECEDENCE. BY CONTINUING TO USE THIS SOFTWARE, YOU AGREE TO THE TERMS OF
 * THIS NOTICE.IF YOU DO NOT AGREE TO THESE TERMS, YOU ARE NOT PERMITTED TO USE THIS
 * SOFTWARE.
 *
 ****************************************************************************************
 */

#include "compiler.h"
#include "arch_wdg.h"
#include "console.h"

extern uint8_t __StackLimit, __StackTop;

static void report_exception(const char *message, const unsigned long *frame)
{
    con_str(message);
    const uintptr_t sp = (uintptr_t)frame;
    if ((sp & 3U) == 0 && sp >= (uintptr_t)&__StackLimit &&
        sp <= (uintptr_t)&__StackTop - 8U * sizeof(*frame))
    {
        con_kv_hex("pc", frame[6]);
        con_kv_hex("lr", frame[5]);
    }
}

 /**
 ****************************************************************************************
  @brief HardFault_Handler
  ****************************************************************************************
 */
#if defined(__clang__) || defined(__GNUC__)
__USED void HardFault_HandlerC(unsigned long *hardfault_args)
#else
void HardFault_HandlerC(unsigned long *hardfault_args)
#endif
{
    report_exception("\r\n[fault] HardFault\r\n", hardfault_args);
    while (1) {}
}

 /**
 ****************************************************************************************
  @brief NMI_Handler
  ****************************************************************************************
 */
#if defined(__clang__) || defined(__GNUC__)
__USED void NMI_HandlerC(unsigned long *hardfault_args)
#else
void NMI_HandlerC(unsigned long *hardfault_args)
#endif
{
    const uint16_t watchdog = GetWord16(WATCHDOG_REG);
    report_exception("\r\n[fault] NMI (watchdog)\r\n", hardfault_args);
    con_kv_hex("watchdog", watchdog);
    /* 保留硬件自动复位行为。 */
    while (1) {}
}
