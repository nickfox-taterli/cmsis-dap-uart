#ifndef SWD_H
#define SWD_H

#include <stdint.h>

#define SWD_ACK_OK 0x1U
#define SWD_ACK_WAIT 0x2U
#define SWD_ACK_FAULT 0x4U

void swd_init(void);
void swd_set_clock_delay(uint32_t cycles);
void swd_set_turnaround(uint8_t cycles);
void swd_set_data_phase(uint8_t enabled);
void swd_line_reset(void);
void swd_write_bits(uint64_t data, uint32_t nbits);
uint64_t swd_read_bits(uint32_t nbits);
void swd_idle_cycles(uint32_t cycles);
void swd_set_pins(uint8_t pins, uint8_t mask);
uint8_t swd_get_pins(void);
void swd_reset_target(uint32_t assert_us);
uint8_t swd_transfer(uint8_t request, uint32_t *data);

#endif
