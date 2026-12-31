// Test program for the ATtiny85: LED on leg 3 (PB4), 1 blink per second. Source: avr/blink.S
#pragma once
#include <stdint.h>
constexpr uint16_t AVR_BLINK[] = {
  0x94F8, 0xE000, 0xBF04, 0xE108, 0xEC15, 0x95A8, 0xBD01, 0xBD11, 0x9ABC,   // watchdog as a clock, leg 3 = output
  0xB521, 0xFF27, 0xCFFD, 0xBD11, 0x9AB4, 0xCFFA,                           // wait, change the LED, again
};
