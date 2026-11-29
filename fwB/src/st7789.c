/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
/**
 ****************************************************************************************
 * @file st7789.c
 * @brief ST7789 4线 SPI 驱动（240x320）—— 硬件 SPI + DMA
 *
 * 相比 bit-bang 版本（1843ms/全屏），硬件 SPI 8MHz 约 154ms，
 *   8MHz = XTAL16M / 2，是 DA14585 SPI 的最高档（SPI_SPEED_MODE_8MHz）。
 *
 * 引脚映射（来自 gpio定义.txt，DA14585 的 PPA 允许任意脚做 SPI 外设）：
 *   SCK  -> P0_1  (PID_SPI_CLK)
 *   MOSI -> P2_0  (PID_SPI_DO)
 *   CS   -> P2_1  (用普通 GPIO 控制，不占用硬件 SPI_EN，
 *                   因为硬件 CS 在这个芯片上只能给从机用）
 *   DC   -> P0_7  (普通 GPIO)
 *   RST  -> P1_0  (普通 GPIO)
 *   BL   -> P2_3  (普通 GPIO，必须输出高)
 *
 * ⚠️ 本板外挂 SPI Flash 用的是 P0_0(CLK)/P0_3(CS)/P0_5(MISO)/P0_6(MOSI)，
 *    和屏幕共用同一个 SPI 外设但走不同的引脚。RGB565 版读 Flash 时临时
 *    切换 SPI 引脚，读完恢复 LCD；其他版本保持 LCD 独占硬件 SPI。
 ****************************************************************************************
 */

#include <string.h>
#include "board.h"
#include "console.h"
#include "datasheet.h"
#include "spi.h"
#include "gpio.h"
#include "arch_wdg.h"

/* SPI 缓冲区大小：一次 DMA 能搬多少 */
#define SPI_CHUNK      512

/* DMA 要求缓冲区 4 字节对齐。用 uint32_t 数组存储，
   通过 uint8_t 视图按字节访问。 */
static uint32_t spi_buf_words[SPI_CHUNK / 4];
#define spi_buf ((uint8_t *)spi_buf_words)

/* 硬件 SPI 是否已初始化 */
static bool spi_ready = false;

/* ---------------- 引脚 ---------------- */

static inline void cs_low(void)  { GPIO_SetInactive(TFT_CS_PORT, TFT_CS_PIN); }
static inline void cs_high(void)
{
    /* DMA 结束只表示数据搬完，最后一个字节可能还在移位寄存器里。
     * 拉高 CS 前必须等 SPI 真正空闲，否则会截断最后一字节。
     * Central 与 Peripheral 两个构建都走 DMA，因此无条件等待。 */
    while (GetWord16(SPI_CTRL_REG1) & SPI_BUSY) {}
    GPIO_SetActive(TFT_CS_PORT, TFT_CS_PIN);
}
static inline void dc_cmd(void)  { GPIO_SetInactive(TFT_DC_PORT, TFT_DC_PIN); }
static inline void dc_data(void) { GPIO_SetActive(TFT_DC_PORT, TFT_DC_PIN); }

/* ---------------- SPI 初始化 ---------------- */

static void lcd_spi_init(void)
{
    if (spi_ready) return;

    /* 屏幕信号线 */
    GPIO_ConfigurePin(TFT_SCK_PORT,  TFT_SCK_PIN,  OUTPUT, PID_SPI_CLK, false);
    GPIO_ConfigurePin(TFT_MOSI_PORT, TFT_MOSI_PIN, OUTPUT, PID_SPI_DO,  false);

    spi_cfg_t cfg = {
        .spi_ms    = SPI_MS_MODE_MASTER,
        .spi_cp    = SPI_CP_MODE_0,          /* ST7789 用 Mode 0 (CPOL=0,CPHA=0) */
        .spi_speed = SPI_SPEED_MODE_8MHz,    /* 最高档 */
        .spi_wsz   = SPI_MODE_8BIT,
        .spi_cs    = SPI_CS_0,
        .spi_irq   = SPI_IRQ_DISABLED,
        .cs_pad    = { .port = TFT_CS_PORT, .pin = TFT_CS_PIN },
    };

    spi_initialize(&cfg);

    /* CS 我们自己用 GPIO 控制，先拉高 */
    cs_high();

    spi_ready = true;
}

#ifdef ESL_RGB_OFFLINE
/* The LCD and Flash share one SPI controller, but have separate pads and CS.
 * Every transfer is synchronous; no pad changes while SCK is active. */
void st7789_shared_flash_read(uint32_t addr, uint8_t *out, unsigned len)
{
    const uint8_t cmd[] = {0x03, addr >> 16, addr >> 8, addr};
    lcd_spi_init();
    while (GetWord16(SPI_CTRL_REG1) & SPI_BUSY) {}
    cs_high();
    GPIO_ConfigurePin(TFT_SCK_PORT, TFT_SCK_PIN, OUTPUT, PID_GPIO, false);
    GPIO_ConfigurePin(TFT_MOSI_PORT, TFT_MOSI_PIN, OUTPUT, PID_GPIO, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_0, OUTPUT, PID_SPI_CLK, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_6, OUTPUT, PID_SPI_DO, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_5, INPUT, PID_SPI_DI, false);
    GPIO_SetInactive(GPIO_PORT_0, GPIO_PIN_3);
    spi_send(cmd, sizeof(cmd), SPI_OP_BLOCKING);
    spi_receive(out, (uint16_t)len, SPI_OP_BLOCKING);
    GPIO_SetActive(GPIO_PORT_0, GPIO_PIN_3);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_0, OUTPUT, PID_GPIO, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_6, OUTPUT, PID_GPIO, false);
    GPIO_ConfigurePin(GPIO_PORT_0, GPIO_PIN_5, INPUT, PID_GPIO, false);
    GPIO_ConfigurePin(TFT_SCK_PORT, TFT_SCK_PIN, OUTPUT, PID_SPI_CLK, false);
    GPIO_ConfigurePin(TFT_MOSI_PORT, TFT_MOSI_PIN, OUTPUT, PID_SPI_DO, false);
}
#endif

/* ---------------- 底层发送 ---------------- */

/**
 * @brief 发送一段数据（DC 已由调用方设置）
 *
 * @param data  数据
 * @param len   字节数
 */
static void lcd_write(const uint8_t *data, uint32_t len)
{
    while (len)
    {
        uint32_t n = (len > SPI_CHUNK) ? SPI_CHUNK : len;

        /* 复制到缓冲区，一次 DMA 搬完 */
        memcpy(spi_buf, data, n);

        /* SPI_OP_DMA 需要 CFG_SPI_DMA_SUPPORT；如果没开就退化为阻塞 */
#if defined(CFG_SPI_DMA_SUPPORT)
        spi_send(spi_buf, (uint16_t)n, SPI_OP_DMA);
        spi_wait_dma_write_to_finish();
#else
        spi_send(spi_buf, (uint16_t)n, SPI_OP_BLOCKING);
#endif

        data += n;
        len  -= n;
    }
}

/* ---------------- 命令/数据 ---------------- */

static void st7789_cmd(uint8_t cmd)
{
    dc_cmd();
    cs_low();
    lcd_write(&cmd, 1);
    cs_high();
}

static void st7789_data(const uint8_t *buf, uint32_t len)
{
    dc_data();
    cs_low();
    lcd_write(buf, len);
    cs_high();
}

static void st7789_data_byte(uint8_t b)
{
    st7789_data(&b, 1);
}

/* ---------------- 窗口 ---------------- */

void st7789_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t b[4];

    st7789_cmd(0x2A);                 /* CASET */
    b[0] = x0 >> 8; b[1] = x0 & 0xFF;
    b[2] = x1 >> 8; b[3] = x1 & 0xFF;
    st7789_data(b, 4);

    st7789_cmd(0x2B);                 /* RASET */
    b[0] = y0 >> 8; b[1] = y0 & 0xFF;
    b[2] = y1 >> 8; b[3] = y1 & 0xFF;
    st7789_data(b, 4);

    st7789_cmd(0x2C);                 /* RAMWR */
}

/* ---------------- 初始化 ---------------- */

void st7789_init(void)
{
    lcd_spi_init();

    /* 硬复位：RST 低 -> 高 */
    GPIO_SetInactive(TFT_RST_PORT, TFT_RST_PIN);
    delay_ms(20);
    GPIO_SetActive(TFT_RST_PORT, TFT_RST_PIN);
    delay_ms(120);

    /* ST7789 标准初始化序列（240x320） */
    st7789_cmd(0x01);                 /* SWRESET */
    delay_ms(120);

    st7789_cmd(0x11);                 /* SLPOUT */
    delay_ms(120);

    st7789_cmd(0x36);                 /* stage 2 实拍：X 方向正常，保持 MADCTL=0x00 */
    st7789_data_byte(0x00);

    st7789_cmd(0x3A);                 /* COLMOD: 16bit/pixel */
    st7789_data_byte(0x55);

    /* porch setting */
    st7789_cmd(0xB2);
    { uint8_t v[5] = {0x0C, 0x0C, 0x00, 0x33, 0x33}; st7789_data(v, 5); }

    st7789_cmd(0xB7);                 /* gate control */
    st7789_data_byte(0x35);

    st7789_cmd(0xBB);                 /* VCOM */
    st7789_data_byte(0x19);

    st7789_cmd(0xC0);                 /* LCM control */
    st7789_data_byte(0x2C);

    st7789_cmd(0xC2);                 /* VDVVRHEN */
    st7789_data_byte(0x01);

    st7789_cmd(0xC3);                 /* VRHS */
    st7789_data_byte(0x12);

    st7789_cmd(0xC4);                 /* VDVS */
    st7789_data_byte(0x20);

    st7789_cmd(0xC6);                 /* FRCTRL2 */
    st7789_data_byte(0x0F);

    st7789_cmd(0xD0);                 /* PWCTRL1 */
    { uint8_t v[2] = {0xA4, 0xA1}; st7789_data(v, 2); }

    st7789_cmd(0xE0);                 /* PVGAMCTRL */
    { uint8_t v[14] = {0xD0,0x04,0x0D,0x11,0x13,0x2B,0x3F,
                       0x54,0x4C,0x18,0x0D,0x0B,0x1F,0x23}; st7789_data(v, 14); }

    st7789_cmd(0xE1);                 /* NVGAMCTRL */
    { uint8_t v[14] = {0xD0,0x04,0x0C,0x11,0x13,0x2C,0x3F,
                       0x44,0x51,0x2F,0x1F,0x1F,0x20,0x23}; st7789_data(v, 14); }

    st7789_cmd(0x21);                 /* INVON：这块屏通常需要反显，不对就删掉 */
    st7789_cmd(0x29);                 /* DISPON */
    delay_ms(50);
}

/* ---------------- 填充 ---------------- */

void st7789_fill(uint16_t color)
{
    uint8_t hi = color >> 8;
    uint8_t lo = color & 0xFF;

    st7789_set_window(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1);

    dc_data();
    cs_low();

    /* 构造一个整块的同色缓冲 */
    for (int i = 0; i < SPI_CHUNK / 2; i++)
    {
        spi_buf[i * 2]     = hi;
        spi_buf[i * 2 + 1] = lo;
    }

    /* 按像素数循环，最后一块可能不满，需要截断 */
    const uint32_t px_per_chunk = SPI_CHUNK / 2;      /* 每次能发多少像素 */
    const uint32_t total_px    = (uint32_t)LCD_WIDTH * LCD_HEIGHT;
    uint32_t sent_px = 0;

    while (sent_px < total_px)
    {
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
        uint32_t remain = total_px - sent_px;
        uint16_t bytes  = (remain >= px_per_chunk)
                        ? (uint16_t)SPI_CHUNK
                        : (uint16_t)(remain * 2);

#if defined(CFG_SPI_DMA_SUPPORT)
        spi_send(spi_buf, bytes, SPI_OP_DMA);
        spi_wait_dma_write_to_finish();
#else
        spi_send(spi_buf, bytes, SPI_OP_BLOCKING);
#endif
        sent_px += px_per_chunk;
    }
    cs_high();
}

void st7789_refresh_benchmark(void)
{
    const uint32_t iterations = 100;
    uint32_t min_cycles = UINT32_MAX;
    uint32_t max_cycles = 0;
    uint64_t total_cycles = 0;
    uint16_t color = 0xF800;

    con_str("benchmark: full frame 240x320 RGB565, alternating red/blue\r\n");
    con_str("SysTick is used as a free-running 16 MHz cycle counter.\r\n");
    con_str("fps_x1000 is FPS multiplied by 1000.\r\n");

    for (uint32_t frame = 1; frame <= iterations; frame++)
    {
        SysTick->CTRL = 0;
        SysTick->LOAD = 0x00FFFFFFU;
        SysTick->VAL = 0;
        SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
        uint32_t start = SysTick->VAL;

        st7789_fill(color);

        uint32_t end = SysTick->VAL;
        SysTick->CTRL = 0;
        uint32_t cycles = (start - end) & 0x00FFFFFFU;
        total_cycles += cycles;
        if (cycles < min_cycles) min_cycles = cycles;
        if (cycles > max_cycles) max_cycles = cycles;

        con_kv("frame", frame);
        con_kv("us", cycles / 16U);
        con_kv("fps_x1000", (uint32_t)(16000000000ULL / cycles));
        color = (color == 0xF800) ? 0x001F : 0xF800;
    }

    con_str("summary frames=100\r\n");
    con_kv("min_us", min_cycles / 16U);
    con_kv("avg_us", (uint32_t)(total_cycles / iterations / 16U));
    con_kv("max_us", max_cycles / 16U);
    con_kv("avg_milli_fps", (uint32_t)(iterations * 16000000000ULL / total_cycles));
}

/**
 * @brief 填充矩形（带边界裁剪）
 *
 * 这是所有绘图的基元。BLE 收到的像素块最终也走这条路径。
 */
void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    /* 裁剪到屏幕范围 */
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
    if (x + w > LCD_WIDTH)  w = LCD_WIDTH - x;
    if (y + h > LCD_HEIGHT) h = LCD_HEIGHT - y;
    if (!w || !h) return;

    st7789_set_window(x, y, x + w - 1, y + h - 1);

    uint8_t hi = color >> 8;
    uint8_t lo = color & 0xFF;
    for (int i = 0; i < SPI_CHUNK / 2; i++)
    {
        spi_buf[i * 2]     = hi;
        spi_buf[i * 2 + 1] = lo;
    }

    const uint32_t px_per_chunk = SPI_CHUNK / 2;
    uint32_t total_px = (uint32_t)w * h;
    uint32_t sent_px  = 0;

    dc_data();
    cs_low();
    while (sent_px < total_px)
    {
        uint32_t remain = total_px - sent_px;
        uint16_t bytes  = (remain >= px_per_chunk) ? (uint16_t)SPI_CHUNK
                                                   : (uint16_t)(remain * 2);
#if defined(CFG_SPI_DMA_SUPPORT)
        spi_send(spi_buf, bytes, SPI_OP_DMA);
        spi_wait_dma_write_to_finish();
#else
        spi_send(spi_buf, bytes, SPI_OP_BLOCKING);
#endif
        sent_px += px_per_chunk;
    }
    cs_high();
}

void st7789_write_pixels(const uint16_t *pix, uint32_t count)
{
    dc_data();
    cs_low();

    while (count)
    {
        uint32_t n = (count > SPI_CHUNK / 2) ? SPI_CHUNK / 2 : count;
        for (uint32_t i = 0; i < n; i++)
        {
            spi_buf[i * 2]     = pix[i] >> 8;
            spi_buf[i * 2 + 1] = pix[i] & 0xFF;
        }
#if defined(CFG_SPI_DMA_SUPPORT)
        spi_send(spi_buf, (uint16_t)(n * 2), SPI_OP_DMA);
        spi_wait_dma_write_to_finish();
#else
        spi_send(spi_buf, (uint16_t)(n * 2), SPI_OP_BLOCKING);
#endif
        pix  += n;
        count -= n;
    }
    cs_high();
}

#ifdef ESL_RECT_DEMO
void st7789_write_be(const uint8_t *pixels, uint32_t length)
{
    st7789_data(pixels, length);
}

/* Expand one packed byte at a time into four BE RGB565 pixels. The
 * Cortex-M0 is little-endian, so these halfwords store high byte first. */
void st7789_write_indexed4(const uint8_t *src, uint32_t count)
{
    uint16_t palette[4];
    for (unsigned i = 0; i < 4; ++i)
        palette[i] = (uint16_t)(src[2U*i] | ((uint16_t)src[2U*i+1U] << 8));
    src += 8;
    dc_data();
    cs_low();
    while (count)
    {
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
        const unsigned n = count > SPI_CHUNK/2U ? SPI_CHUNK/2U : count;
        unsigned groups = n / 4U;
        uint32_t *out = spi_buf_words;
        while (groups--)
        {
            const unsigned b = *src++;
            *out++ = palette[b >> 6] | ((uint32_t)palette[(b >> 4) & 3U] << 16);
            *out++ = palette[(b >> 2) & 3U] | ((uint32_t)palette[b & 3U] << 16);
        }
        if (n & 3U)
        {
            const unsigned b = *src++;
            out[0] = palette[b >> 6] | ((uint32_t)palette[(b >> 4) & 3U] << 16);
            if ((n & 3U) == 3U) out[1] = palette[(b >> 2) & 3U];
        }
#if defined(CFG_SPI_DMA_SUPPORT)
        spi_send(spi_buf, (uint16_t)(n * 2U), SPI_OP_DMA);
        spi_wait_dma_write_to_finish();
#else
        spi_send(spi_buf, (uint16_t)(n * 2U), SPI_OP_BLOCKING);
#endif
        count -= n;
    }
    cs_high();
}

void st7789_write_mono(const uint8_t *mask, uint32_t count, uint16_t bg, uint16_t fg)
{
    dc_data();
    cs_low();
    for (uint32_t pos = 0; pos < count; )
    {
        wdg_reload(WATCHDOG_DEFAULT_PERIOD);
        uint32_t n = count - pos;
        if (n > SPI_CHUNK / 2U) n = SPI_CHUNK / 2U;
        for (uint32_t i = 0; i < n; ++i, ++pos)
        {
            uint16_t c = mask[pos >> 3] & (0x80U >> (pos & 7U)) ? fg : bg;
            spi_buf[i * 2] = c >> 8;
            spi_buf[i * 2 + 1] = c;
        }
#if defined(CFG_SPI_DMA_SUPPORT)
        spi_send(spi_buf, (uint16_t)(n * 2U), SPI_OP_DMA);
        spi_wait_dma_write_to_finish();
#else
        spi_send(spi_buf, (uint16_t)(n * 2U), SPI_OP_BLOCKING);
#endif
    }
    cs_high();
}
#endif

/* ========================================================================
 * 测试图：彩条 + 四角标记 + 方向指示
 *
 * 这张图能一次性验证四件事：
 *   1. RGB 三色的顺序对不对（红在左上？）
 *   2. 画面方向对不对（哪边是"上"）
 *   3. 有没有反色（黑底白字 vs 白底黑字）
 *   4. 分辨率是不是 240x320（不是 320x240）
 *
 * 四角从左上顺时针依次为黄、绿、白、蓝。底部灰阶从左黑到右白。
 * ======================================================================== */

/* RGB565 常用色 */
#define C_BLACK   0x0000
#define C_WHITE   0xFFFF
#define C_RED     0xF800
#define C_GREEN   0x07E0
#define C_BLUE    0x001F
#define C_YELLOW  0xFFE0
#define C_CYAN    0x07FF
#define C_MAGENTA 0xF81F
#define C_GRAY    0x8410

/**
 * @brief 画测试图
 *
 * 用最简单的 fill_rect 拼，不依赖字库（v1 还没有字库）。
 */
void st7789_test_pattern(void)
{
    /* 清黑 */
    st7789_fill(C_BLACK);

    /* 5 条横向色条：红/绿/蓝/白/黑各占 1/8 屏高（共 5/8） */
    const uint16_t colors[5] = { C_RED, C_GREEN, C_BLUE, C_WHITE, C_BLACK };
    uint16_t bar_h = LCD_HEIGHT / 8;

    for (uint8_t i = 0; i < 5; i++)
    {
        st7789_fill_rect(0, i * bar_h, LCD_WIDTH, bar_h, colors[i]);
    }

    /* 左上角：黄色小块，与红色色条有对比。 */
    st7789_fill_rect(0, 0, 24, 24, C_YELLOW);
    /* 右上角：绿色小块 */
    st7789_fill_rect(LCD_WIDTH - 24, 0, 24, 24, C_GREEN);
    /* 左下角：蓝色小块 */
    st7789_fill_rect(0, LCD_HEIGHT - 24, 24, 24, C_BLUE);
    /* 右下角：白色小块（应为白色） */
    st7789_fill_rect(LCD_WIDTH - 24, LCD_HEIGHT - 24, 24, 24, C_WHITE);

    /* 底部灰度渐变（16 级），验证 16bit 色的线性度 */
    uint16_t y0 = LCD_HEIGHT - 60;
    for (uint8_t i = 0; i < 16; i++)
    {
        uint8_t g = i * 17;                 /* 0,17,...255 */
        uint16_t c = ((g >> 3) << 11) | ((g >> 2) << 5) | (g >> 3);
        st7789_fill_rect(i * (LCD_WIDTH / 16), y0, LCD_WIDTH / 16, 30, c);
    }

    /* 中间竖线：验证横向坐标（应在正中间 x=120） */
    st7789_fill_rect(LCD_WIDTH / 2 - 1, 24, 2, LCD_HEIGHT - 84, C_CYAN);
    /* 中间横线：验证纵向坐标 */
    st7789_fill_rect(0, LCD_HEIGHT / 2, LCD_WIDTH, 2, C_MAGENTA);
}
