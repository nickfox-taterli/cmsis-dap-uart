#ifndef INIT_H
#define INIT_H

#include "stm32l0xx.h"

void board_init(void);
void board_led_toggle(void);
void board_uart_putc(uint8_t ch);
uint8_t board_uart_getc_blocking(void);

#endif
