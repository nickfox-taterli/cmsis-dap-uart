#include "init.h"

#include "stm32l0xx_ll_bus.h"
#include "stm32l0xx_ll_gpio.h"
#include "stm32l0xx_ll_pwr.h"
#include "stm32l0xx_ll_rcc.h"
#include "stm32l0xx_ll_system.h"
#include "stm32l0xx_ll_usart.h"
#include "stm32l0xx_ll_utils.h"

#define LED_PIN LL_GPIO_PIN_5
#define LED_PORT GPIOA
#define TX_PIN LL_GPIO_PIN_2
#define RX_PIN LL_GPIO_PIN_3
#define UART_PORT GPIOA

static void system_clock_config(void);
static void gpio_init(void);
static void usart2_init(void);

int __io_putchar(int ch)
{
    board_uart_putc((uint8_t)ch);
    return ch;
}

void board_uart_putc(uint8_t ch)
{
    while (!LL_USART_IsActiveFlag_TXE(USART2))
        ;
    LL_USART_TransmitData8(USART2, ch);
}

uint8_t board_uart_getc_blocking(void)
{
    while (!LL_USART_IsActiveFlag_RXNE(USART2))
        ;
    return LL_USART_ReceiveData8(USART2);
}

void board_init(void)
{
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_SYSCFG);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_PWR);

    system_clock_config();
    gpio_init();
    usart2_init();
}

void board_led_toggle(void)
{
    LL_GPIO_TogglePin(LED_PORT, LED_PIN);
}

static void system_clock_config(void)
{
    LL_FLASH_SetLatency(LL_FLASH_LATENCY_1);
    while (LL_FLASH_GetLatency() != LL_FLASH_LATENCY_1)
        ;

    LL_PWR_SetRegulVoltageScaling(LL_PWR_REGU_VOLTAGE_SCALE1);

    LL_RCC_HSI_Enable();
    while (LL_RCC_HSI_IsReady() != 1)
        ;

    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSI, LL_RCC_PLL_MUL_4, LL_RCC_PLL_DIV_2);
    LL_RCC_PLL_Enable();
    while (LL_RCC_PLL_IsReady() != 1)
        ;

    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);
    LL_RCC_SetAPB2Prescaler(LL_RCC_APB2_DIV_1);
    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
    while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL)
        ;

    LL_Init1msTick(32000000);
    LL_SetSystemCoreClock(32000000);
    LL_RCC_SetUSARTClockSource(LL_RCC_USART2_CLKSOURCE_PCLK1);
}

static void usart2_init(void)
{
    LL_USART_InitTypeDef usart = {0};
    LL_GPIO_InitTypeDef gpio = {0};

    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_USART2);
    LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOA);

    gpio.Pin = TX_PIN;
    gpio.Mode = LL_GPIO_MODE_ALTERNATE;
    gpio.Speed = LL_GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
    gpio.Pull = LL_GPIO_PULL_NO;
    gpio.Alternate = LL_GPIO_AF_4;
    LL_GPIO_Init(UART_PORT, &gpio);

    gpio.Pin = RX_PIN;
    LL_GPIO_Init(UART_PORT, &gpio);

    usart.BaudRate = 1000000;
    usart.DataWidth = LL_USART_DATAWIDTH_8B;
    usart.StopBits = LL_USART_STOPBITS_1;
    usart.Parity = LL_USART_PARITY_NONE;
    usart.TransferDirection = LL_USART_DIRECTION_TX_RX;
    usart.HardwareFlowControl = LL_USART_HWCONTROL_NONE;
    usart.OverSampling = LL_USART_OVERSAMPLING_16;
    LL_USART_Init(USART2, &usart);
    LL_USART_ConfigAsyncMode(USART2);
    LL_USART_Enable(USART2);
}

static void gpio_init(void)
{
    LL_GPIO_InitTypeDef gpio = {0};

    LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOA);
    LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOC);

    LL_GPIO_ResetOutputPin(LED_PORT, LED_PIN);
    gpio.Pin = LED_PIN;
    gpio.Mode = LL_GPIO_MODE_OUTPUT;
    gpio.Speed = LL_GPIO_SPEED_FREQ_LOW;
    gpio.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
    gpio.Pull = LL_GPIO_PULL_NO;
    LL_GPIO_Init(LED_PORT, &gpio);
}
