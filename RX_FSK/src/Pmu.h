/* Power management chip of the T-Beam 1.x and the M5 Core2, at I2C 0x34.

   Two chips share that address: the AXP192 (T-Beam 1.0/1.1, M5 Core2 v1.0),
   driven by the AXP202X library as before, and the AXP2101 (T-Beam 1.2,
   M5 Core2 v1.1), which that library does not know - its begin() fails on
   the chip ID, every later call returns 0, and the battery read 0 V.
   The AXP2101 part follows upstream rdz_ttgo_sonde pmu.cpp and XPowersLib.

   Every pmu* reader except pmuDetect() talks to the chip over Wire: call it
   with axpSemaphore held, as the AXP192 calls always were. */
#ifndef PMU_H
#define PMU_H

#include <inttypes.h>

enum { PMU_NONE = 0, PMU_AXP192 = 1, PMU_AXP2101 = 2 };

extern uint8_t pmu_type;   /* set by pmuDetect() */

/* Reads the chip ID (register 0x03) and sets pmu_type. Wire must be up. */
uint8_t pmuDetect();
const char *pmuName();

/* AXP2101: LoRa/GPS rails, ADC channels, no TS thermistor, and the power
   key as button 2 when keyIrq is set. Does nothing on an AXP192. */
void pmuInitAXP2101(bool keyIrq);

bool  pmuBattConnected();
bool  pmuVbusIn();
bool  pmuCharging();
float pmuBattVoltage();          /* mV, 0 if no battery */
float pmuBattChargeCurrent();    /* mA, NAN if the chip cannot measure it */
float pmuBattDischargeCurrent(); /* mA, NAN if the chip cannot measure it */
float pmuVbusVoltage();          /* mV (ACIN on the M5 Core2) */
float pmuVbusCurrent();          /* mA (ACIN on the M5 Core2), NAN if not measured */
float pmuTemp();                 /* chip temperature, degrees C */

/* Power key interrupt: reads and clears it. 0 none, 1 short, 2 long press. */
int pmuReadKeyIrq();

#endif
