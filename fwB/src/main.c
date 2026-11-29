/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file main.c
 * @brief NAS 监控副屏 —— 固件入口
 *
 * 当前阶段：硬件验证（第 3 步）
 *   1. 初始化调试串口，打印启动信息
 *   2. 初始化屏幕，画测试图
 *   3. 主循环喂狗 + 周期性打心跳
 *
 * 测试图能一次性验证：RGB 顺序、画面方向、是否反色、分辨率
 ****************************************************************************************
 */

#include <stdint.h>
#include "datasheet.h"
#include "gpio.h"
#include "arch_system.h"
#include "arch_wdg.h"

#include "board.h"
#include "console.h"

#define BOOT_COUNT_MAGIC 0x45534C33U
#define HEARTBEAT_SLICE_MS 100U
#define HEARTBEAT_SLICES 10U

/* GCC 链接脚本的 RET_DATA_UNINIT (NOLOAD)，不参与清零或 bootloader 镜像加载。 */
static struct {
    uint32_t magic;
    uint32_t count;
} g_boot __attribute__((section("retention_mem_area_uninit")));

int main(void)
{
    /* ---- 1. 系统初始化 ---- */
    system_init();

    wdg_reload(WATCHDOG_DEFAULT_PERIOD);
    con_init();

    if (g_boot.magic != BOOT_COUNT_MAGIC)
    {
        g_boot.count = 0;
        g_boot.magic = BOOT_COUNT_MAGIC;
    }
    g_boot.count++;

    con_str("\r\nESL NAS Monitor (stage 3)\r\n");
    con_kv("boot_count", g_boot.count);

    /* system_init() 已通过 periph_init() 完成板级 GPIO 初始化。 */
    con_str("[..] st7789_init\r\n");
    wdg_reload(WATCHDOG_DEFAULT_PERIOD);
    st7789_init();
    con_str("[ok] st7789_init\r\n");

#if defined(ESL_REFRESH_BENCHMARK)
    con_str("[..] full-screen refresh benchmark\r\n");
    st7789_refresh_benchmark();
#else
    con_str("[..] test_pattern\r\n");
    wdg_reload(WATCHDOG_DEFAULT_PERIOD);
    st7789_test_pattern();
    con_str("[ok] test_pattern\r\n");
#endif

    /* 只在前台有进展时喂狗。心跳约每秒一次，绿灯随心跳交替亮灭。 */
    uint32_t tick = 0;
    while (1)
    {
        for (unsigned slice = 0; slice < HEARTBEAT_SLICES; slice++)
        {
            wdg_reload(WATCHDOG_DEFAULT_PERIOD);
            delay_ms(HEARTBEAT_SLICE_MS);
        }

        tick++;
        if (tick & 1U)
            GPIO_SetInactive(LED_GREEN_PORT, LED_GREEN_PIN);
        else
            GPIO_SetActive(LED_GREEN_PORT, LED_GREEN_PIN);
        con_kv("alive", tick);
    }
}
