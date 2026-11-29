/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Huang22333 */
#ifndef ESL_PANEL_LIGHTS_H
#define ESL_PANEL_LIGHTS_H

/* RGB: 32 GPIO software PWM slots at 16 kHz = 500 Hz.
 * Backlight: active-high Timer 2 PWM2 on P2_3, independent of RGB. */
#define LIGHT_STEPS 32U
#define BACKLIGHT_PWM_HZ 20000U
#define BACKLIGHT_PWM_CLOCK_HZ 16000000U
#define BACKLIGHT_TICKS (BACKLIGHT_PWM_CLOCK_HZ / BACKLIGHT_PWM_HZ)
#define BACKLIGHT_MAX_LEVEL 70U /* Same PWM duty as level 70 in the uncapped firmware. */
#define R_MASK  (1U << LED_RED_PIN)
#define G_MASK  (1U << LED_GREEN_PIN)
#define B_MASK  (1U << LED_BLUE_PIN)

static uint8_t light_state[5] = {1, 100, 0, 0, 0}; /* v1, BL, R, G, B */
static volatile uint8_t light_duty[3]; /* RGB only */
static uint8_t light_phase;

static void lights_drive(unsigned phase)
{
    if (phase < light_duty[0]) SetWord16(P0_RESET_DATA_REG, R_MASK);
    else SetWord16(P0_SET_DATA_REG, R_MASK);
    const unsigned p2_high = (phase < light_duty[1] ? 0U : G_MASK) |
                             (phase < light_duty[2] ? 0U : B_MASK);
    SetWord16(P2_SET_DATA_REG, p2_high);
    SetWord16(P2_RESET_DATA_REG, (G_MASK | B_MASK) & ~p2_high);
}

void SysTick_Handler(void)
{
    lights_drive(light_phase);
    light_phase = (light_phase + 1U) & (LIGHT_STEPS - 1U);
}

static unsigned rgb_slots(unsigned level)
{
    if (level == 0U) return 0U;
    if (level == 100U) return LIGHT_STEPS;
    return 1U + level * (LIGHT_STEPS - 1U) / 100U;
}

static void backlight_configure(unsigned level)
{
    if (level == 0U)
    {
        GPIO_ConfigurePin(TFT_BL_PORT, TFT_BL_PIN, OUTPUT, PID_GPIO, false);
        if (GetBits16(CLK_PER_REG, TMR_ENABLE))
            SetWord16(TRIPLE_PWM_CTRL_REG, 0);
        return;
    }

    /* DA14585 Timer 2 takes SYS_CLK / 1. Disable RF-triggered pause so
     * backlight pulses aren't blanked during BLE traffic. */
    SetBits16(CLK_PER_REG, TMR_DIV, 0);
    SetBits16(CLK_PER_REG, TMR_ENABLE, 1);
    const unsigned half = BACKLIGHT_TICKS / 2U;
    const unsigned capped = level > BACKLIGHT_MAX_LEVEL ? BACKLIGHT_MAX_LEVEL : level;
    const unsigned duty = half + ((capped - 1U) * half + 49U) / 99U;
    if (!(GetWord16(TRIPLE_PWM_CTRL_REG) & TRIPLE_PWM_ENABLE))
    {
        SetWord16(TRIPLE_PWM_FREQUENCY, BACKLIGHT_TICKS - 1U);
        SetWord16(PWM2_DUTY_CYCLE, duty);
        SetWord16(TRIPLE_PWM_CTRL_REG, TRIPLE_PWM_ENABLE);
        GPIO_SetPinFunction(TFT_BL_PORT, TFT_BL_PIN, OUTPUT, PID_PWM2);
    }
    else
        SetWord16(PWM2_DUTY_CYCLE, duty);
}

static void lights_configure(unsigned first, const uint8_t *values, unsigned count)
{
    if (first == 0U)
    {
        backlight_configure(values[0]);
        light_state[1] = values[0];
        return;
    }

    /* Stop the PWM IRQ while publishing all RGB channels as one update. */
    SysTick->CTRL = 0;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
    bool pwm = false;
    for (unsigned i = 0; i < count; ++i)
    {
        const unsigned v = values[i];
        light_state[1U + first + i] = v;
        light_duty[first + i - 1U] = rgb_slots(v);
    }
    for (unsigned i = 0; i < 3U; ++i)
        pwm |= light_duty[i] != 0 && light_duty[i] != LIGHT_STEPS;
    lights_drive(0);
    light_phase = 1;
    if (pwm)
        (void)SysTick_Config(SystemCoreClock / 16000U);
}
#endif
