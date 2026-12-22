/*
 * ImetCore.h
 * Portable iMet-1/iMet-4 decoder core: Bell-202 AFSK tone detector, 8N1 UART,
 * packet parser with CRC and field decoding. No Arduino or radio code here,
 * so the same file builds on the ESP32 and in the host test (tools/imet4test).
 *
 * Input is a stream of hard decisions from the SX127x FSK slicer, sampled by
 * the packet engine at a high bit rate (see IMET4.cpp): every sample says
 * "carrier above / below the tuned frequency". On an FM carrier modulated with
 * 1200/2200 Hz tones that stream is a square wave at the tone frequency, so a
 * sliding one-bit DFT at both tones recovers the AFSK symbols.
 *
 * DSP, packet and field layout ported from OpenWXSDR V2.0.16 (owxrx
 * afsk_sync.cpp / imet4_decoder.cpp), which follows rs1729 imet1rs_dft.c.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */
#ifndef ImetCore_h
#define ImetCore_h

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

struct ImetBurst {
	int packets;            // CRC-good packets in this burst
	bool havePtu, haveGps, haveVel;
	uint16_t frame;
	float pressure, temperature, humidity, battery;
	float lat, lon, alt;
	uint8_t sats, hour, minute, second;
	float ve, vn, vu;
};

class ImetCore {
public:
	static const int MARK_HZ = 1200;
	static const int SPACE_HZ = 2200;
	static const int BAUD = 1200;

	void begin(float sampleRate) {
		rate = sampleRate;
		bitLen = rate / BAUD;
		window = (int)(bitLen + 0.5f);
		if(window < 4) window = 4;
		if(window > MAXWIN) window = MAXWIN;
		const float w1 = -2.0f * (float)M_PI * MARK_HZ / rate;
		const float w2 = -2.0f * (float)M_PI * SPACE_HZ / rate;
		mStepRe = cosf(w1); mStepIm = sinf(w1);
		sStepRe = cosf(w2); sStepIm = sinf(w2);
		gapSamples = (uint32_t)(0.4f * rate);
		goodPackets = badCrc = 0;
		reset();
	}

	/* Forget everything about the signal (after a retune or FIFO overrun). */
	void reset() {
		memset(mRe, 0, sizeof(mRe)); memset(mIm, 0, sizeof(mIm));
		memset(sRe, 0, sizeof(sRe)); memset(sIm, 0, sizeof(sIm));
		mSumRe = mSumIm = sSumRe = sSumIm = 0;
		mPhRe = sPhRe = 1; mPhIm = sPhIm = 0;
		ringPos = 0; refresh = 0;
		dcAcc = 0; prevSoft = 0;
		huntUart();
		nbytes = 0;
		memset(&cur, 0, sizeof(cur));
		memset(&last, 0, sizeof(last));
	}
	/* Lose only the bit timing (samples were dropped, e.g. FIFO overrun). */
	void huntUart() { state = HUNT; }

	/* Feed one FIFO byte = 8 slicer samples, MSB first.
	   Returns true when a burst has just been completed; read it with burst(). */
	bool feedByte(uint8_t b) {
		bool done = false;
		for(int i = 7; i >= 0; i--) {
			if(sample(((b >> i) & 1) ? 1.0f : -1.0f)) done = true;
		}
		return done;
	}

	/* Close the current burst now (receive() timeout). */
	bool flush() {
		if(cur.packets == 0) return false;
		last = cur;
		memset(&cur, 0, sizeof(cur));
		return true;
	}
	bool burstInProgress() const { return cur.packets > 0; }
	const ImetBurst &burst() const { return last; }
	/* Slicer duty cycle, -1..+1, averaged over ~50 ms. 0 = carrier centred. */
	float dc() const { return dcAcc; }
	bool idle() const { return state == HUNT && (t - lastByteAt) > (uint32_t)(10 * bitLen); }

	uint32_t goodPackets, badCrc;

	static uint16_t crc16(const uint8_t *p, size_t n) {
		uint32_t rem = 0x1D0F;
		for(size_t i = 0; i < n; i++) {
			rem ^= (uint32_t)p[i] << 8;
			for(int j = 0; j < 8; j++) {
				rem = (rem & 0x8000) ? ((rem << 1) ^ 0x1021) : (rem << 1);
				rem &= 0xFFFF;
			}
		}
		return (uint16_t)rem;
	}
	/* 0 = not a packet, 1 = undecided yet, else total length incl. SOH and CRC */
	static size_t packetLength(const uint8_t *p, size_t avail) {
		if(avail < 2 || p[0] != 0x01) return 0;
		switch(p[1]) {
		case 0x01: return 14;   // PTU
		case 0x02: return 18;   // GPS
		case 0x04: return 20;   // ePTU
		case 0x05: return 30;   // eGPS
		case 0x03: {            // XDATA: SOH, id, N, N bytes, CRC
			if(avail < 3) return 1;
			size_t n = p[2];
			return (n == 0 || n > 64) ? 0 : n + 5;
		}
		default: return 0;
		}
	}

	/* One sample, +1/-1 from the slicer (any real value works, for tests). */
	bool feedSample(float x) { return sample(x); }

private:
	static const int MAXWIN = 64;
	enum { HUNT, BYTE } state;
	float rate, bitLen;
	int window;
	float mStepRe, mStepIm, sStepRe, sStepIm;
	float mPhRe, mPhIm, sPhRe, sPhIm;
	float mRe[MAXWIN], mIm[MAXWIN], sRe[MAXWIN], sIm[MAXWIN];
	float mSumRe, mSumIm, sSumRe, sSumIm;
	int ringPos, refresh;
	float dcAcc, prevSoft;
	uint32_t t = 0, lastByteAt = 0, lastPacketAt = 0, gapSamples;
	double nextSampleAt;
	int bitIndex;
	uint8_t shift;
	uint8_t bytes[96];
	size_t nbytes;
	ImetBurst cur, last;

	bool sample(float x) {
		// DC = slicer duty cycle; it moves with the carrier offset, not with the data
		dcAcc += (x - dcAcc) * (1.0f / 1024.0f);
		x -= dcAcc;
		const float mr = x * mPhRe, mi = x * mPhIm;
		const float sr = x * sPhRe, si = x * sPhIm;
		mSumRe += mr - mRe[ringPos]; mSumIm += mi - mIm[ringPos];
		sSumRe += sr - sRe[ringPos]; sSumIm += si - sIm[ringPos];
		mRe[ringPos] = mr; mIm[ringPos] = mi; sRe[ringPos] = sr; sIm[ringPos] = si;
		if(++ringPos >= window) ringPos = 0;
		float tr = mPhRe * mStepRe - mPhIm * mStepIm; mPhIm = mPhRe * mStepIm + mPhIm * mStepRe; mPhRe = tr;
		tr = sPhRe * sStepRe - sPhIm * sStepIm; sPhIm = sPhRe * sStepIm + sPhIm * sStepRe; sPhRe = tr;
		if(++refresh >= 4096) {   // keep float rounding from piling up
			refresh = 0;
			float a = sqrtf(mPhRe * mPhRe + mPhIm * mPhIm); mPhRe /= a; mPhIm /= a;
			a = sqrtf(sPhRe * sPhRe + sPhIm * sPhIm); sPhRe /= a; sPhIm /= a;
			mSumRe = mSumIm = sSumRe = sSumIm = 0;
			for(int k = 0; k < window; k++) { mSumRe += mRe[k]; mSumIm += mIm[k]; sSumRe += sRe[k]; sSumIm += sIm[k]; }
		}
		const float am = sqrtf(mSumRe * mSumRe + mSumIm * mSumIm);
		const float as = sqrtf(sSumRe * sSumRe + sSumIm * sSumIm);
		const float soft = (am - as) / (am + as + 1e-9f);
		const double now = (double)t;
		if(state == HUNT) {
			if(prevSoft > 0.0f && soft <= 0.0f) {   // mark -> space = start bit edge
				const double frac = prevSoft / (prevSoft - soft);
				nextSampleAt = now - 1.0 + frac + bitLen * 0.5;
				bitIndex = 0; shift = 0;
				state = BYTE;
			}
		}
		bool done = false;
		if(state == BYTE && now >= nextSampleAt) {
			const bool one = soft > 0.0f;
			if(bitIndex == 0) {
				if(one) state = HUNT;           // glitch, not a start bit
			} else if(bitIndex <= 8) {
				if(one) shift |= (uint8_t)(1u << (bitIndex - 1));
			} else {
				state = HUNT;
				if(one) byteDone(shift);        // good stop bit
			}
			bitIndex++;
			nextSampleAt += bitLen;
		}
		prevSoft = soft;
		t++;
		if(cur.packets > 0 && (t - lastPacketAt) > gapSamples) done = flush();
		return done;
	}

	void byteDone(uint8_t b) {
		lastByteAt = t;
		if(nbytes >= sizeof(bytes)) dropFront(1);
		bytes[nbytes++] = b;
		parse();
	}
	void dropFront(size_t n) {
		if(n >= nbytes) { nbytes = 0; return; }
		memmove(bytes, bytes + n, nbytes - n);
		nbytes -= n;
	}
	void parse() {
		while(nbytes > 0) {
			if(bytes[0] != 0x01) { dropFront(1); continue; }
			if(nbytes < 2) return;
			const size_t len = packetLength(bytes, nbytes);
			if(len == 0) { dropFront(1); continue; }
			if(len == 1 || nbytes < len) return;     // wait for more bytes
			const uint16_t want = (uint16_t)((bytes[len - 2] << 8) | bytes[len - 1]);
			if(crc16(bytes, len - 2) != want) { badCrc++; dropFront(1); continue; }
			goodPackets++;
			decodePacket(bytes, len);
			lastPacketAt = t;
			dropFront(len);
		}
	}

	static float f32le(const uint8_t *p) {
		uint32_t u = p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
		float f; memcpy(&f, &u, 4); return f;
	}
	static uint16_t u16le(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

	void decodePacket(const uint8_t *p, size_t n) {
		cur.packets++;
		switch(p[1]) {
		case 0x01:
		case 0x04: {
			cur.frame = u16le(p + 2);
			const uint32_t pr = p[4] | (p[5] << 8) | ((uint32_t)p[6] << 16);
			cur.pressure = pr / 100.0f;
			cur.temperature = (int16_t)u16le(p + 7) / 100.0f;
			cur.humidity = u16le(p + 9) / 100.0f;
			cur.battery = p[11] / 10.0f;
			cur.havePtu = true;
			break;
		}
		case 0x02:
		case 0x05: {
			const bool ext = p[1] == 0x05;
			cur.lat = f32le(p + 2);
			cur.lon = f32le(p + 6);
			cur.alt = (float)u16le(p + 10) - 5000.0f;
			cur.sats = p[12];
			const uint8_t *tm = p + (ext ? 25 : 13);
			cur.hour = tm[0]; cur.minute = tm[1]; cur.second = tm[2];
			if(ext) {
				cur.ve = f32le(p + 13); cur.vn = f32le(p + 17); cur.vu = f32le(p + 21);
				cur.haveVel = isfinite(cur.ve) && isfinite(cur.vn) && isfinite(cur.vu);
			}
			cur.haveGps = true;
			break;
		}
		default: break;   // XDATA (ozone etc.) not decoded
		}
		(void)n;
	}
};

#endif
