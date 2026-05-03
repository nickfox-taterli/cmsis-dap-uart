#include "swd.h"

#include "stm32l0xx_ll_bus.h"
#include "stm32l0xx_ll_gpio.h"
#include "stm32l0xx_ll_utils.h"

#define SWCLK_PORT GPIOC
#define SWCLK_PIN LL_GPIO_PIN_3
#define SWDIO_PORT GPIOC
#define SWDIO_PIN LL_GPIO_PIN_2
#define RST_PORT GPIOC
#define RST_PIN LL_GPIO_PIN_0

#define SWJ_PIN_TCK  (1U << 0)
#define SWJ_PIN_TMS  (1U << 1)
#define SWJ_PIN_SRST (1U << 7)

static uint32_t swd_delay_cycles = 16U;
static uint8_t swd_turnaround_cycles = 1U;
static uint8_t swd_data_phase = 0U;

static void swdio_out(void);
static void swdio_in(void);
static void swclk_tick(void);
static void write_bit(uint8_t bit);
static uint8_t read_bit(void);
static uint8_t parity32(uint32_t v);

void swd_init(void)
{
    LL_GPIO_InitTypeDef gpio = {0};

    LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOC);

    gpio.Pin = SWCLK_PIN;
    gpio.Mode = LL_GPIO_MODE_OUTPUT;
    gpio.Speed = LL_GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
    gpio.Pull = LL_GPIO_PULL_UP;
    LL_GPIO_Init(SWCLK_PORT, &gpio);

    gpio.Pin = RST_PIN;
    gpio.OutputType = LL_GPIO_OUTPUT_OPENDRAIN;
    LL_GPIO_Init(RST_PORT, &gpio);

    gpio.Pin = SWDIO_PIN;
    gpio.Mode = LL_GPIO_MODE_OUTPUT;
    gpio.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
    gpio.Pull = LL_GPIO_PULL_UP;
    LL_GPIO_Init(SWDIO_PORT, &gpio);

    LL_GPIO_ResetOutputPin(SWCLK_PORT, SWCLK_PIN);
    LL_GPIO_SetOutputPin(SWDIO_PORT, SWDIO_PIN);
    LL_GPIO_SetOutputPin(RST_PORT, RST_PIN);
}

void swd_set_clock_delay(uint32_t cycles)
{
    if (cycles < 2U) cycles = 2U;
    if (cycles > 512U) cycles = 512U;
    swd_delay_cycles = cycles;
}

void swd_set_turnaround(uint8_t cycles)
{
    if (cycles < 1U) cycles = 1U;
    if (cycles > 4U) cycles = 4U;
    swd_turnaround_cycles = cycles;
}

void swd_set_data_phase(uint8_t enabled)
{
    swd_data_phase = enabled ? 1U : 0U;
}

void swd_line_reset(void)
{
    swdio_out();
    for (uint32_t i = 0; i < 60U; ++i) write_bit(1U);
}

void swd_write_bits(uint64_t data, uint32_t nbits)
{
    swdio_out();
    for (uint32_t i = 0; i < nbits; ++i) write_bit((uint8_t)((data >> i) & 1U));
}

uint64_t swd_read_bits(uint32_t nbits)
{
    uint64_t v = 0;
    swdio_in();
    for (uint32_t i = 0; i < nbits; ++i) v |= ((uint64_t)read_bit() << i);
    swdio_out();
    return v;
}

void swd_idle_cycles(uint32_t cycles)
{
    swdio_out();
    for (uint32_t i = 0; i < cycles; ++i) write_bit(0U);
}

void swd_set_pins(uint8_t pins, uint8_t mask)
{
    if (mask & SWJ_PIN_TCK) {
        if (pins & SWJ_PIN_TCK) LL_GPIO_SetOutputPin(SWCLK_PORT, SWCLK_PIN);
        else LL_GPIO_ResetOutputPin(SWCLK_PORT, SWCLK_PIN);
    }

    if (mask & SWJ_PIN_TMS) {
        swdio_out();
        if (pins & SWJ_PIN_TMS) LL_GPIO_SetOutputPin(SWDIO_PORT, SWDIO_PIN);
        else LL_GPIO_ResetOutputPin(SWDIO_PORT, SWDIO_PIN);
    }

    if (mask & SWJ_PIN_SRST) {
        if (pins & SWJ_PIN_SRST) LL_GPIO_SetOutputPin(RST_PORT, RST_PIN);
        else LL_GPIO_ResetOutputPin(RST_PORT, RST_PIN);
    }
}

uint8_t swd_get_pins(void)
{
    uint8_t pins = 0;

    if (LL_GPIO_IsOutputPinSet(SWCLK_PORT, SWCLK_PIN)) pins |= SWJ_PIN_TCK;
    if (LL_GPIO_IsInputPinSet(SWDIO_PORT, SWDIO_PIN)) pins |= SWJ_PIN_TMS;
    if (LL_GPIO_IsOutputPinSet(RST_PORT, RST_PIN)) pins |= SWJ_PIN_SRST;
    return pins;
}

void swd_reset_target(uint32_t assert_us)
{
    if (assert_us == 0U) assert_us = 10000U;

    LL_GPIO_ResetOutputPin(RST_PORT, RST_PIN);
    LL_mDelay((assert_us + 999U) / 1000U);
    LL_GPIO_SetOutputPin(RST_PORT, RST_PIN);
    LL_mDelay(10U);
}

uint8_t swd_transfer(uint8_t request, uint32_t *data)
{
    uint8_t ack;

    swdio_out();
    write_bit(1U);
    write_bit((request >> 0) & 1U);
    write_bit((request >> 1) & 1U);
    write_bit((request >> 2) & 1U);
    write_bit((request >> 3) & 1U);
    write_bit(((request >> 0) ^ (request >> 1) ^ (request >> 2) ^ (request >> 3)) & 1U);
    write_bit(0U);
    write_bit(1U);

    swdio_in();
    for (uint8_t i = 0; i < swd_turnaround_cycles; ++i) swclk_tick();
    ack = 0;
    ack |= read_bit() << 0;
    ack |= read_bit() << 1;
    ack |= read_bit() << 2;

    if (ack == SWD_ACK_OK) {
        if (request & (1U << 1)) {
            uint32_t value = 0;
            for (uint32_t i = 0; i < 32U; ++i) value |= ((uint32_t)read_bit() << i);
            uint8_t parity = read_bit();
            if (parity != parity32(value)) ack = 0x8U;
            if (data) *data = value;
            for (uint8_t i = 0; i < swd_turnaround_cycles; ++i) swclk_tick();
            swdio_out();
        } else {
            uint32_t value = data ? *data : 0;
            for (uint8_t i = 0; i < swd_turnaround_cycles; ++i) swclk_tick();
            swdio_out();
            for (uint32_t i = 0; i < 32U; ++i) write_bit((uint8_t)((value >> i) & 1U));
            write_bit(parity32(value));
        }
    } else {
        if (swd_data_phase) {
            if (request & (1U << 1)) {
                for (uint32_t i = 0; i < 33U; ++i) (void)read_bit();
            } else {
                for (uint8_t i = 0; i < swd_turnaround_cycles; ++i) swclk_tick();
                swdio_out();
                for (uint32_t i = 0; i < 33U; ++i) write_bit(0U);
            }
        }
        swdio_out();
        for (uint8_t i = 0; i < swd_turnaround_cycles; ++i) swclk_tick();
    }

    swd_idle_cycles(1U);
    return ack;
}

static void swdio_out(void)
{
    LL_GPIO_SetOutputPin(SWDIO_PORT, SWDIO_PIN);
    LL_GPIO_SetPinMode(SWDIO_PORT, SWDIO_PIN, LL_GPIO_MODE_OUTPUT);
}

static void swdio_in(void)
{
    LL_GPIO_SetPinMode(SWDIO_PORT, SWDIO_PIN, LL_GPIO_MODE_INPUT);
    LL_GPIO_SetPinPull(SWDIO_PORT, SWDIO_PIN, LL_GPIO_PULL_UP);
}

static void swclk_tick(void)
{
    LL_GPIO_ResetOutputPin(SWCLK_PORT, SWCLK_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
    LL_GPIO_SetOutputPin(SWCLK_PORT, SWCLK_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
}

static void write_bit(uint8_t bit)
{
    LL_GPIO_ResetOutputPin(SWCLK_PORT, SWCLK_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
    if (bit) LL_GPIO_SetOutputPin(SWDIO_PORT, SWDIO_PIN);
    else LL_GPIO_ResetOutputPin(SWDIO_PORT, SWDIO_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
    LL_GPIO_SetOutputPin(SWCLK_PORT, SWCLK_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
}

static uint8_t read_bit(void)
{
    uint8_t b;
    LL_GPIO_ResetOutputPin(SWCLK_PORT, SWCLK_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
    b = (uint8_t)LL_GPIO_IsInputPinSet(SWDIO_PORT, SWDIO_PIN);
    LL_GPIO_SetOutputPin(SWCLK_PORT, SWCLK_PIN);
    for (uint32_t i = 0; i < swd_delay_cycles; ++i) __NOP();
    return b;
}

static uint8_t parity32(uint32_t v)
{
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    v &= 0xFU;
    return (uint8_t)((0x6996U >> v) & 1U);
}
