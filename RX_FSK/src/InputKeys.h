/*
 * InputKeys.h
 * Button and capacitive-touch input, LED flashing and the ISR-safe millis().
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef InputKeys_h
#define InputKeys_h

#include <Arduino.h>

enum KeyPress { KP_NONE = 0, KP_SHORT, KP_DOUBLE, KP_MID, KP_LONG };

// "doublepress" is now also used to eliminate key glitch on TTGO T-Beam startup (SENSOR_VN/GPIO39)
struct Button {
  uint8_t pin;
  uint32_t numberKeyPresses;
  KeyPress pressed;
  unsigned long keydownTime;
  int8_t doublepress;
  bool isTouched;
  /* Set once a touch pin has read "pressed" for so long that it cannot be a
     finger; the button is then ignored until the next reboot. */
  bool touchStuck;
};

extern Button button1;
extern Button button2;

/* millis() replacement that is safe to call from an ISR (see InputKeys.cpp). */
unsigned long IRAM_ATTR my_millis();

/* Attaches the touch interrupts and starts the 300 ms touch/LED ticker. */
void initTouch();

/* GPIO change ISRs for button 1 / button 2. */
void IRAM_ATTR buttonISR();
void IRAM_ATTR button2ISR();

/* Turn the status LED on for ms milliseconds (auto-off via Ticker). */
void flashLed(int ms);

/* Consume a pending key event. getKeyPressEvent() returns an EVT_KEYx* value
 * from Sonde.h, or EVT_NONE. */
int getKeyPress();
int getKey2Press();
int getKeyPressEvent();

/* Handle a pending AXP192 power-button interrupt. */
void handlePMUirq();

#endif
