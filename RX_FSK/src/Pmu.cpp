#include <Arduino.h>
#include <Wire.h>
#include <axp20x.h>
#include "../features.h"
#include "Pmu.h"
#include "Sonde.h"

extern AXP20X_Class axp;      /* RX_FSK.ino, used for the AXP192 */
extern uint8_t pmu_irq;       /* RX_FSK.ino */
#define PMU_IRQ_PIN 35

uint8_t pmu_type = PMU_NONE;

#define PMU_ADDR          0x34
#define PMU_REG_IC_TYPE   0x03
#define CHIPID_AXP192     0x03
#define CHIPID_AXP2101    0x4A

/* AXP2101 registers (XPowersLib REG/AXP2101Constants.h) */
#define A21_STATUS1       0x00   /* bit 5 VBUS good, bit 3 battery present */
#define A21_STATUS2       0x01   /* bit 6:5 01 charge, 10 discharge; bit 3 VBUS not in */
#define A21_ADC_CTRL      0x30   /* bit 0 VBAT, 1 TS, 2 VBUS, 3 VSYS, 4 die temp */
#define A21_ADC_VBAT_H    0x34   /* 13 bit, mV */
#define A21_ADC_VBUS_H    0x38   /* 14 bit, mV */
#define A21_ADC_TEMP_H    0x3C   /* 14 bit raw */
#define A21_INTEN1        0x40
#define A21_INTEN2        0x41   /* bit 3 PWRON short, bit 2 PWRON long press */
#define A21_INTEN3        0x42
#define A21_INTSTS1       0x48
#define A21_INTSTS2       0x49
#define A21_INTSTS3       0x4A
#define A21_TS_PIN_CTRL   0x50
#define A21_BAT_DET_CTRL  0x68
#define A21_LDO_ONOFF0    0x90   /* bit 1 ALDO2, bit 2 ALDO3 */
#define A21_ALDO2_VOL     0x93   /* T-Beam 1.2: LoRa */
#define A21_ALDO3_VOL     0x94   /* T-Beam 1.2: GPS */
#define A21_KEY_SHORT     0x08
#define A21_KEY_LONG      0x04

static int rd(uint8_t reg) {
	Wire.beginTransmission(PMU_ADDR);
	Wire.write(reg);
	if (Wire.endTransmission() != 0) return -1;
	if (Wire.requestFrom(PMU_ADDR, 1) != 1) return -1;
	return Wire.read();
}

static void wr(uint8_t reg, uint8_t val) {
	Wire.beginTransmission(PMU_ADDR);
	Wire.write(reg);
	Wire.write(val);
	Wire.endTransmission();
}

static void setBits(uint8_t reg, uint8_t set, uint8_t clear) {
	int v = rd(reg);
	if (v < 0) return;
	wr(reg, (v & ~clear) | set);
}

/* High register holds the top bits (mask), the next one the low 8 bits. */
static int rd16(uint8_t hi, uint8_t mask) {
	int h = rd(hi), l = rd(hi + 1);
	if (h < 0 || l < 0) return -1;
	return ((h & mask) << 8) | l;
}

uint8_t pmuDetect() {
	int id = rd(PMU_REG_IC_TYPE);
	if (id == CHIPID_AXP192) pmu_type = PMU_AXP192;
	else if (id == CHIPID_AXP2101) pmu_type = PMU_AXP2101;
	else pmu_type = PMU_NONE;
	Serial.printf("PMU: chip id 0x%02x -> %s\n", id, pmuName());
	return pmu_type;
}

const char *pmuName() {
	switch (pmu_type) {
	case PMU_AXP192: return "AXP192";
	case PMU_AXP2101: return "AXP2101";
	default: return "none";
	}
}

static void aldo3v3(uint8_t volReg, uint8_t onBit) {
	setBits(volReg, (3300 - 500) / 100, 0x1F);   /* 500 mV + 100 mV steps */
	setBits(A21_LDO_ONOFF0, onBit, 0);
}

void pmuInitAXP2101(bool keyIrq) {
	if (pmu_type != PMU_AXP2101) return;
	/* T-Beam 1.2 rails. They come up on by default; make sure, but leave
	   every other rail as the board powered it. The Core2 v1.1 uses ALDO2/3
	   for other things, so its rails are not touched here. */
	if (sonde.config.type != TYPE_M5_CORE2) {
		aldo3v3(A21_ALDO2_VOL, 0x02);   /* LoRa */
		aldo3v3(A21_ALDO3_VOL, 0x04);   /* GPS */
	}
	setBits(A21_BAT_DET_CTRL, 0x01, 0);   /* battery detection on */
	/* No NTC on the T-Beam 1.2: with TS measuring an open pin the charger
	   refuses to charge. TS as fixed input, then ADC for VBAT, VBUS, VSYS
	   and die temperature, TS channel off (as XPowersLib's init does). */
	setBits(A21_TS_PIN_CTRL, 0x10, 0x0F);
	setBits(A21_ADC_CTRL, 0x1D, 0x02);

	wr(A21_INTEN1, 0);
	wr(A21_INTEN2, keyIrq ? (A21_KEY_SHORT | A21_KEY_LONG) : 0);
	wr(A21_INTEN3, 0);
	wr(A21_INTSTS1, 0xFF);
	wr(A21_INTSTS2, 0xFF);
	wr(A21_INTSTS3, 0xFF);
	if (keyIrq && pmu_irq != 2) {
		pinMode(PMU_IRQ_PIN, INPUT_PULLUP);
		attachInterrupt(PMU_IRQ_PIN, [] { pmu_irq = 1; }, FALLING);
	}
	Serial.printf("AXP2101: batt %s, %.0f mV\n", pmuBattConnected() ? "present" : "none", pmuBattVoltage());
}

bool pmuBattConnected() {
	if (pmu_type == PMU_AXP2101) { int v = rd(A21_STATUS1); return v >= 0 && (v & 0x08); }
	return axp.isBatteryConnect();
}

bool pmuVbusIn() {
	if (pmu_type == PMU_AXP2101) {
		int s1 = rd(A21_STATUS1), s2 = rd(A21_STATUS2);
		return s1 >= 0 && s2 >= 0 && (s1 & 0x20) && !(s2 & 0x08);
	}
	return axp.isVBUSPlug();
}

bool pmuCharging() {
	if (pmu_type == PMU_AXP2101) { int v = rd(A21_STATUS2); return v >= 0 && ((v >> 5) & 0x03) == 0x01; }
	return axp.isChargeing();
}

float pmuBattVoltage() {
	if (pmu_type == PMU_AXP2101) {
		if (!pmuBattConnected()) return 0;
		int v = rd16(A21_ADC_VBAT_H, 0x1F);
		return v < 0 ? 0 : v;
	}
	return axp.getBattVoltage();
}

float pmuBattChargeCurrent() {
	if (pmu_type == PMU_AXP2101) return NAN;   /* no current ADC on the AXP2101 */
	return axp.getBattChargeCurrent();
}

float pmuBattDischargeCurrent() {
	if (pmu_type == PMU_AXP2101) return NAN;
	return axp.getBattDischargeCurrent();
}

float pmuVbusVoltage() {
	if (pmu_type == PMU_AXP2101) {
		if (!pmuVbusIn()) return 0;
		int v = rd16(A21_ADC_VBUS_H, 0x3F);
		return v < 0 ? 0 : v;
	}
#if FEATURE_M5
	if (sonde.config.type == TYPE_M5_CORE2) return axp.getAcinVoltage();
#endif
	return axp.getVbusVoltage();
}

float pmuVbusCurrent() {
	if (pmu_type == PMU_AXP2101) return NAN;
#if FEATURE_M5
	if (sonde.config.type == TYPE_M5_CORE2) return axp.getAcinCurrent();
#endif
	return axp.getVbusCurrent();
}

float pmuTemp() {
	if (pmu_type == PMU_AXP2101) {
		int raw = rd16(A21_ADC_TEMP_H, 0x3F);
		return raw < 0 ? NAN : 22.0 + (7274 - raw) / 20.0;
	}
	return axp.getTemp();
}

int pmuReadKeyIrq() {
	int key = 0;
	if (pmu_type == PMU_AXP2101) {
		int s = rd(A21_INTSTS2);
		if (s >= 0) {
			if (s & A21_KEY_SHORT) key = 1;
			if (s & A21_KEY_LONG) key = 2;   /* long wins, as on the AXP192 */
		}
		wr(A21_INTSTS1, 0xFF);
		wr(A21_INTSTS2, 0xFF);
		wr(A21_INTSTS3, 0xFF);
		return key;
	}
	axp.readIRQ();
	if (axp.isPEKShortPressIRQ()) key = 1;
	if (axp.isPEKLongtPressIRQ()) key = 2;
	axp.clearIRQ();
	return key;
}
