/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_BOOT_PAGE_H
#define ESL_BOOT_PAGE_H

/* A compact 5x7 font for the default device banner and hexadecimal ID. */
static const char boot_chars[] = "0123456789ABCDEFILPSY- GHJKMNOQRTUVWXZ";
static const uint8_t boot_glyphs[][7] = {
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {6,8,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,2,12},{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},
    {31,16,16,30,16,16,16},{14,4,4,4,4,4,14},{16,16,16,16,16,16,31},
    {30,17,17,30,16,16,16},{15,16,16,14,1,1,30},{17,17,10,4,4,4,4},
    {0,0,0,31,0,0,0},{0,0,0,0,0,0,0},
    {14,17,16,23,17,17,14},{17,17,17,31,17,17,17},{7,2,2,2,18,18,12},
    {17,18,20,24,20,18,17},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},
    {14,17,17,17,17,17,14},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
    {31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},
    {17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{31,1,2,4,8,16,31},
};

static void boot_draw_text(unsigned x, unsigned y, const char *text, unsigned scale, uint16_t color)
{
    for (; *text; ++text, x += 6U * scale)
    {
        const char *ch = strchr(boot_chars, *text);
        if (!ch) continue;
        const uint8_t *glyph = boot_glyphs[ch - boot_chars];
        for (unsigned row = 0; row < 7; ++row)
            for (unsigned col = 0; col < 5; ++col)
                if (glyph[row] & (16U >> col))
                    st7789_fill_rect(240U - (y + (row + 1U) * scale), x + col * scale,
                                     scale, scale, color);
    }
}

#ifndef ESL_RGB_OFFLINE
static void boot_draw_page(const uint8_t *id, const char *title)
{
    static const char hex[] = "0123456789ABCDEF";
    char label[16] = "ID ";
    for (unsigned i = 0; i < 6; ++i)
    {
        label[3 + 2 * i] = hex[id[i] >> 4];
        label[4 + 2 * i] = hex[id[i] & 15U];
    }
    label[15] = 0;
    st7789_fill(0x0842);
    boot_draw_text(28, 62, title, 2, 0xffff);
    boot_draw_text(28, 127, label, 2, 0x07ff);
    boot_draw_text(28, 155, "BLE  320-240", 2, 0xffff);
}
#endif
#ifdef ESL_DISPLAY_CODE
#ifdef ESL_RGB_OFFLINE
static void boot_draw_code(uint16_t code)
{
    char text[5] = {0};
    for (unsigned i = 4; i; --i, code /= 10U) text[i - 1] = '0' + code % 10U;
    st7789_fill(0x0842);
    boot_draw_text(28, 54, "ASSET UPLOAD CODE", 2, 0xffff);
    boot_draw_text(66, 92, text, 8, 0x07ff);
    boot_draw_text(28, 175, "VALID FOR 90 SEC", 2, 0xffff);
}
#else
static void boot_draw_code(const uint32_t code[2])
{
    static const char hex[] = "0123456789ABCDEF";
    char text[17];
    for (unsigned i = 0; i < 16U; ++i)
        text[i] = hex[(code[1U - i / 8U] >> (28U - 4U * (i % 8U))) & 15U];
    text[16] = 0;
    st7789_fill(0x0842);
    boot_draw_text(28, 60, "ASSET UPLOAD CODE", 2, 0xffff);
    boot_draw_text(18, 105, text, 3, 0x07ff);
    boot_draw_text(28, 155, "VALID FOR 90 SEC", 2, 0xffff);
}
#endif
#endif
#endif
