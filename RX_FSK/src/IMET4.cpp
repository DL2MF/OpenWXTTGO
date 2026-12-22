/*
 * IMET4.cpp
 * iMet-4 / iMet-1 radiosonde decoder for the SX127x (experimental).
 *
 * iMet sends Bell-202 AFSK (1200 Hz mark, 2200 Hz space, 1200 Bd 8N1) on an
 * FM carrier. The SX127x has no FM audio output, only a 1-bit FSK slicer
 * ("carrier above / below the tuned frequency"). We run the packet engine at
 * 19.2 kbit/s with unlimited payload length, so the FIFO streams that slicer
 * output at 16 samples per AFSK bit. ImetCore then finds the tones, the UART
 * bytes and the CRC-checked packets in software. No extra GPIO (DIO2) needed.
 *
 * The slicer only works while the carrier sits inside the FM deviation, so
 * there is a software AFC that centres the carrier from the slicer duty cycle.
 *
 * Packet layout, CRC and sonde ID as in OpenWXSDR V2.0.16 / radiosonde_auto_rx.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include "IMET4.h"
#include "SX1278FSK.h"
#include "Sonde.h"
#include <time.h>
#include "mbedtls/sha256.h"

#define IMET4_DEBUG 1
#if IMET4_DEBUG
#define IMET4_DBG(x) x
#else
#define IMET4_DBG(x)
#endif

#define IMET4_SPS      19200    // slicer samples per second (SX127x bit rate)
#define IMET4_DEV_HZ   4800     // nominal FM deviation, used by the AFC estimate
#define IMET4_AFC_MAX  10000    // never pull more than this far off the channel
#define IMET4_AFC_EVERY 300     // ms between AFC steps

/* SX127x: RegIrqFlags2 bits */
#define IRQ2_FIFO_EMPTY   0x40
#define IRQ2_FIFO_OVERRUN 0x10

void IMET4::startRx() {
	sx1278.setFrequency(baseFreq + afcHz);   // goes to FSK standby
	sx1278.writeRegister(REG_OP_MODE, FSK_RX_MODE);
	core.reset();
}

int IMET4::setup(float frequency)
{
	IMET4_DBG(Serial.println("Setup sx1278 for iMet-4 sonde"));
	if(sx1278.ON() != 0) { IMET4_DBG(Serial.println("Setting SX1278 power on FAILED")); return 1; }
	if(sx1278.setFSK() != 0) { IMET4_DBG(Serial.println("Setting FSK mode FAILED")); return 1; }
	baseFreq = frequency;
	afcHz = 0; afcSign = 1; afcJustMoved = false; afcLastDc = 0;
	sx1278.setFrequency(frequency);
	sx1278.writeRegister(REG_PLL_HOP, 0);
	if(sx1278.setBitrate(IMET4_SPS) != 0) { IMET4_DBG(Serial.println("Setting bitrate FAILED")); return 1; }
	sampleRate = sx1278.getBitrate();
	if(sx1278.setAFCBandwidth(sonde.config.imet4.agcbw) != 0) {
		IMET4_DBG(Serial.printf("Setting AFC bandwidth %d Hz FAILED", sonde.config.imet4.agcbw)); return 1;
	}
	if(sx1278.setRxBandwidth(sonde.config.imet4.rxbw) != 0) {
		IMET4_DBG(Serial.printf("Setting RX bandwidth %d Hz FAILED", sonde.config.imet4.rxbw)); return 1;
	}
	// no auto AFC/AGC, no RX trigger: we do the AFC ourselves
	sx1278.setRxConf(0x00);
	/* The packet engine needs a sync word before it fills the FIFO. 0xF0
	   (four 1s, four 0s) shows up within a few ms in either tone and in
	   noise; after that the payload is unlimited, so it never stops. */
	const uint8_t SYNC[] = { 0xF0 };
	if(sx1278.setSyncConf(0x70, 1, SYNC) != 0) { IMET4_DBG(Serial.println("Setting SYNC FAILED")); return 1; }
	sx1278.setPreambleDetect(0x1F);          // preamble detector off
	sx1278.setPacketConfig(0x08, 0x40);      // fixed length, no CRC, packet mode
	sx1278.setPayloadLength(0);              // 0 + fixed = unlimited
	core.begin(sampleRate);
	startRx();
	IMET4_DBG(Serial.printf("iMet-4: %.3f MHz, %.1f samples/s, RX BW %d\n", frequency * 1e-6, sampleRate, sonde.config.imet4.rxbw));
	return 0;
}

/* Carrier offset from the slicer duty cycle: for FM with deviation D and
   offset df the slicer is high a fraction 1/2 + asin(df/D)/pi of the time,
   so dc = 2/pi * asin(df/D). Which slicer level means "above" is not
   documented clearly, so the sign is learned: if a step made things worse,
   undo it and flip the sign. Only retune between bursts. */
void IMET4::afcStep() {
	if(millis() - afcLastAt < IMET4_AFC_EVERY) return;
	if(!core.idle() || core.burstInProgress()) return;
	afcLastAt = millis();
	const float dc = core.dc();
	const float adc = fabsf(dc);
	if(afcJustMoved && adc > afcLastDc + 0.1f) {
		afcSign = -afcSign;
		IMET4_DBG(Serial.printf("iMet-4 AFC: wrong direction, flipping sign (dc %.2f -> %.2f)\n", afcLastDc, adc));
	}
	afcJustMoved = false;
	if(adc < 0.2f) return;
	float est = IMET4_DEV_HZ * sinf((float)M_PI / 2 * (dc > 1 ? 1 : dc < -1 ? -1 : dc));
	int32_t step = (int32_t)(afcSign * est * 0.7f);
	int32_t nafc = afcHz + step;
	if(nafc > IMET4_AFC_MAX) nafc = IMET4_AFC_MAX;
	if(nafc < -IMET4_AFC_MAX) nafc = -IMET4_AFC_MAX;
	if(nafc == afcHz) return;
	IMET4_DBG(Serial.printf("iMet-4 AFC: dc %.2f -> %ld Hz\n", dc, (long)nafc));
	afcHz = nafc;
	afcLastDc = adc;
	afcJustMoved = true;
	startRx();
}

static int64_t utcFor(int hour, int minute, int second, int64_t now) {
	const int64_t day = now - (now % 86400);
	const int nowHour = (int)((now % 86400) / 3600);
	int64_t t = day + hour * 3600 + minute * 60 + second;
	if(hour == 23 && nowHour == 0) t -= 86400;
	else if(hour == 0 && nowHour == 23) t += 86400;
	return t;
}

/* radiosonde_auto_rx imet_unique_id(): last 8 hex digits of
   SHA256("<power-on UTC ISO>" "<freq rounded to 100 kHz, %.3f> MHz" "SONDE"),
   so SondeHub merges our uploads with everyone else's. */
static void imetSerial(char *out, int64_t powerOn, float freqMHz) {
	struct tm tm;
	time_t t = (time_t)powerOn;
	gmtime_r(&t, &tm);
	char text[64];
	float f = roundf(freqMHz * 10.0f) / 10.0f;
	snprintf(text, sizeof(text), "%04d-%02d-%02dT%02d:%02d:%02dZ%.3f MHzSONDE",
	         tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, f);
	uint8_t h[32];
	mbedtls_sha256_ret((const unsigned char *)text, strlen(text), h, 0);
	snprintf(out, 9, "%02X%02X%02X%02X", h[28], h[29], h[30], h[31]);
}

/* Burst -> SondeData. Returns an RxResult. */
int IMET4::publish(const ImetBurst &b) {
	SondeInfo *si = sonde.si();
	SondeData *d = &si->d;
	IMET4_DBG(Serial.printf("iMet-4 burst: %d pk, PTU %d GPS %d fr %u  %.5f %.5f %.0fm sats %u %02u:%02u:%02u  P %.2f T %.2f U %.2f Bat %.1f\n",
		b.packets, b.havePtu, b.haveGps, b.frame, b.lat, b.lon, b.alt, b.sats, b.hour, b.minute, b.second,
		b.pressure, b.temperature, b.humidity, b.battery));

	if(b.havePtu) {
		d->pressure = b.pressure;
		d->temperature = b.temperature;
		d->relativeHumidity = b.humidity;
		d->batteryVoltage = b.battery;
		d->frame = d->vframe = b.frame;
	}
	if(!b.havePtu || !b.haveGps || b.sats < 4 || b.hour > 23 || b.minute > 59 || b.second > 60) {
		return RX_NOPOS;   // data updated, but no ID / position yet
	}
	time_t now = time(nullptr);
	bool clockOk = now > 1600000000;   // NTP or GPS time known
	int64_t utc = utcFor(b.hour, b.minute, b.second, clockOk ? (int64_t)now : 0);

	// iMet-1 counts frames twice per second, iMet-4 once
	if(previousUtc > 0 && utc > previousUtc && utc - previousUtc < 120 && b.frame > previousFrame) {
		const int64_t dt = utc - previousUtc;
		const int64_t df = (int64_t)b.frame - previousFrame;
		if(df == 2 * dt) imet1 = true;
		else if(df == dt) imet1 = false;
	}
	previousUtc = utc; previousFrame = b.frame;
	int64_t powerOn = utc - (imet1 ? b.frame / 2 : b.frame);
	if(latchedPowerOn > 0 && llabs(powerOn - latchedPowerOn) <= 1) powerOn = latchedPowerOn;
	else latchedPowerOn = powerOn;

	char id[10];
	if(clockOk) imetSerial(id, powerOn, si->freq);
	else {   // no date: show something stable, but don't upload (ser stays empty)
		int s = (int)(((powerOn % 86400) + 86400) % 86400);
		snprintf(id, sizeof(id), "IM%02d%02d%02d", s / 3600, (s / 60) % 60, s % 60);
	}
	if(d->validID && strcmp(d->id, id) != 0) {
		sonde.clearAllData(si);      // a different sonde on this channel
		if(b.havePtu) {
			d->pressure = b.pressure; d->temperature = b.temperature;
			d->relativeHumidity = b.humidity; d->batteryVoltage = b.battery;
			d->frame = d->vframe = b.frame;
		}
	}
	strcpy(d->id, id);
	if(clockOk) strcpy(d->ser, id); else d->ser[0] = 0;
	d->validID = true;
	d->subtype = imet1 ? 1 : 4;
	strcpy(d->typestr, imet1 ? "iMt1" : "");
	if(clockOk) { d->time = (uint32_t)utc; d->ms = 0; d->validTime = true; }   // whole seconds only

	const bool posOk = isfinite(b.lat) && isfinite(b.lon) && fabsf(b.lat) <= 90 && fabsf(b.lon) <= 180
	                   && !(b.lat == 0 && b.lon == 0) && b.alt > -1000;
	if(!posOk) return RX_NOPOS;
	d->lat = b.lat; d->lon = b.lon; d->alt = b.alt; d->sats = b.sats;
	uint8_t valid = 0x47;   // lat, lon, alt, sats
	if(b.haveVel) {
		d->hs = sqrtf(b.ve * b.ve + b.vn * b.vn);
		float dir = atan2f(b.ve, b.vn) * 180.0f / (float)M_PI;
		if(dir < 0) dir += 360;
		d->dir = dir;
		d->vs = b.vu;
		valid |= 0x38;
	}
	d->validPos = valid;
	return RX_OK;
}

int IMET4::receive() {
	const uint32_t t0 = millis();
	const uint32_t bad0 = core.badCrc;
	uint32_t lastData = t0;
	while(1) {
		uint8_t f2 = sx1278.readRegister(REG_IRQ_FLAGS2);
		if(f2 & IRQ2_FIFO_OVERRUN) {
			sx1278.writeRegister(REG_IRQ_FLAGS2, IRQ2_FIFO_OVERRUN);
			core.huntUart();       // samples were lost, bit timing is gone
			overruns++;
		}
		bool got = false;
		while(!(f2 & IRQ2_FIFO_EMPTY)) {
			got = true;
			if(core.feedByte(sx1278.readRegister(REG_FIFO))) {
				SondeInfo *si = sonde.si();
				si->rssi = sx1278.getRSSI();
				si->afc = afcHz;
				return publish(core.burst());
			}
			f2 = sx1278.readRegister(REG_IRQ_FLAGS2);
		}
		const uint32_t now = millis();
		if(got) lastData = now;
		else if(now - lastData > 100) {
			// FIFO dry: the sync word was not seen again after an overrun
			sx1278.setRxConf(0x40);   // RestartRxWithoutPllLock
			lastData = now;
		}
		afcStep();
		const uint32_t el = now - t0;
		if(el > 2500 || (el > 1500 && !core.burstInProgress())) break;
		if(!got) delay(2);
	}
	SondeInfo *si = sonde.si();
	si->rssi = sx1278.getRSSI();
	si->afc = afcHz;
	if(core.flush()) return publish(core.burst());
	IMET4_DBG(Serial.printf("iMet-4: no burst (dc %.2f, AFC %ld Hz, %lu bad CRC, %lu overruns)\n",
		core.dc(), (long)afcHz, (unsigned long)(core.badCrc - bad0), (unsigned long)overruns));
	return core.badCrc != bad0 ? RX_ERROR : RX_TIMEOUT;
}

int IMET4::waitRXcomplete() {
	return 0;
}

IMET4 imet4 = IMET4();
