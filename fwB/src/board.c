/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file board.c
 * @brief 板级初始化：GPIO、延时
 ****************************************************************************************
 */

#include "board.h"
#include "datasheet.h"
#if defined(ESL_BLE_CENTRAL) || defined(ESL_BLE_PERIPHERAL)
#include "system_library.h"
#include "console.h"
#endif

/* 独占 SysTick，按 SDK 配置的 16 MHz 内核时钟计时。不启用中断。 */
void delay_ms(uint32_t ms)
{
    if (ms == 0) return;

    SysTick->LOAD = SystemCoreClock / 1000U - 1U;
    SysTick->VAL = 0;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    while (ms != 0)
    {
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0) {}
        ms--;
    }
    SysTick->CTRL = 0;
}

void board_init(void)
{
    /* --- 屏幕控制脚：先输出安全电平 --- */
    GPIO_ConfigurePin(TFT_CS_PORT,  TFT_CS_PIN,  OUTPUT, PID_GPIO, true);   /* CS 高 = 未选中 */
    GPIO_ConfigurePin(TFT_DC_PORT,  TFT_DC_PIN,  OUTPUT, PID_GPIO, true);
    GPIO_ConfigurePin(TFT_RST_PORT, TFT_RST_PIN, OUTPUT, PID_GPIO, true);   /* RST 高 = 不复位 */

#ifdef ESL_PANEL_CONTROLS
    /* Keep the backlight off until the capped PWM is ready. */
    GPIO_ConfigurePin(TFT_BL_PORT, TFT_BL_PIN, OUTPUT, PID_GPIO, false);
#else
    /* P2_3 必须是高，否则整屏黑 */
    GPIO_ConfigurePin(TFT_BL_PORT,  TFT_BL_PIN,  OUTPUT, PID_GPIO, true);
#endif

    /* --- RGB 指示灯：共阳，输出高 = 灭 --- */
    GPIO_ConfigurePin(LED_RED_PORT,   LED_RED_PIN,   OUTPUT, PID_GPIO, true);
    GPIO_ConfigurePin(LED_GREEN_PORT, LED_GREEN_PIN, OUTPUT, PID_GPIO, true);
    GPIO_ConfigurePin(LED_BLUE_PORT,  LED_BLUE_PIN,  OUTPUT, PID_GPIO, true);

    /* --- 调试串口 --- */
    GPIO_ConfigurePin(DBG_UART_TX_PORT, DBG_UART_TX_PIN, OUTPUT, PID_UART2_TX, false);
    GPIO_ConfigurePin(DBG_UART_RX_PORT, DBG_UART_RX_PIN, INPUT,  PID_UART2_RX, false);
}

/* arch_system.c 会调用 periph_init() 做外设初始化 */
void periph_init(void)
{
#if defined(ESL_BLE_CENTRAL) || defined(ESL_BLE_PERIPHERAL)
    SetBits16(PMU_CTRL_REG, PERIPH_SLEEP, 0);
    while (!(GetWord16(SYS_STAT_REG) & PER_IS_UP)) {}
    SetBits16(CLK_16M_REG, XTAL16_BIAS_SH_ENABLE, 1);
    patch_func();
#endif
    board_init();
#if defined(ESL_BLE_CENTRAL) || defined(ESL_BLE_PERIPHERAL)
    GPIO_set_pad_latch_en(true);
    con_init();
#endif
}

/* ------------------------------------------------------------------
 * GPIO_reservations()
 *
 * SDK 的 gpio.c 在初始化末尾会调用它，用来"占位"某些引脚，
 * 防止被其它外设复用。需要我们自己实现（模板工程里也有同名函数）。
 *
 * 这里把板子上实际用到的引脚都登记一下：
 *   - 屏幕的 6 个控制脚
 *   - RGB 指示灯 3 个脚
 *   - 调试串口 2 个脚
 *   ⚠️ 屏幕的 SCK/MOSI 走硬件 SPI，由 st7789.c 用 PID_SPI_CLK/PID_SPI_DO 配置，
 *    这里不重复 reserve（避免和 SPI 驱动抢）。
 * ------------------------------------------------------------------ */
void GPIO_reservations(void)
{
    /* 屏幕控制脚 */
    RESERVE_GPIO(TFT_RST, TFT_RST_PORT, TFT_RST_PIN, PID_GPIO);
    RESERVE_GPIO(TFT_DC,  TFT_DC_PORT,  TFT_DC_PIN,  PID_GPIO);
    RESERVE_GPIO(TFT_CS,  TFT_CS_PORT,  TFT_CS_PIN,  PID_GPIO);
    RESERVE_GPIO(TFT_BL,  TFT_BL_PORT,  TFT_BL_PIN,  PID_GPIO);

    /* RGB 指示灯 */
    RESERVE_GPIO(LED_RED,   LED_RED_PORT,   LED_RED_PIN,   PID_GPIO);
    RESERVE_GPIO(LED_GREEN, LED_GREEN_PORT, LED_GREEN_PIN, PID_GPIO);
    RESERVE_GPIO(LED_BLUE,  LED_BLUE_PORT,  LED_BLUE_PIN,  PID_GPIO);

    /* 屏幕 SPI 信号线 —— 必须 reserve！
       SDK 的 gpio.c 在 DEVELOPMENT_DEBUG=1 时，GPIO_ConfigurePin/SetActive/
       SetInactive 都会检查 GPIO_status，未 reserve 直接执行 __BKPT(0)。
       Cortex-M0 无调试器时 BKPT → HardFault → HardFault_HandlerC 死循环。 */
    RESERVE_GPIO(TFT_SCK,  TFT_SCK_PORT,  TFT_SCK_PIN,  PID_SPI_CLK);
    RESERVE_GPIO(TFT_MOSI, TFT_MOSI_PORT, TFT_MOSI_PIN, PID_SPI_DO);

    /* 调试串口 */
    RESERVE_GPIO(UART2_TX, DBG_UART_TX_PORT, DBG_UART_TX_PIN, PID_UART2_TX);
    RESERVE_GPIO(UART2_RX, DBG_UART_RX_PORT, DBG_UART_RX_PIN, PID_UART2_RX);
#ifdef ESL_BLE_PERIPHERAL
    RESERVE_GPIO(FLASH_SCK, GPIO_PORT_0, GPIO_PIN_0, PID_GPIO);
    RESERVE_GPIO(FLASH_CS, GPIO_PORT_0, GPIO_PIN_3, PID_GPIO);
    RESERVE_GPIO(FLASH_MOSI, GPIO_PORT_0, GPIO_PIN_6, PID_GPIO);
#endif
}
