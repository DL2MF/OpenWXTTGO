/*
 * Host test for RX_FSK/src/ImetCore.h.
 * Builds a synthetic iMet-4 signal (PTU + eGPS packets, Bell-202 AFSK on FM),
 * models the SX127x slicer as sign(carrier offset + FM deviation + noise),
 * samples it like the packet engine does and feeds the FIFO bytes to ImetCore.
 *
 *   g++ -O2 -I../../RX_FSK/src -o imet4test imet4test.cpp && ./imet4test
 */
#include "ImetCore.h"
#include <stdio.h>
#include <stdlib.h>
#include <random>
#include <vector>

static const double SPS = 19200.0;      // SX127x bit rate used as sample rate

static void putf(std::vector<uint8_t> &v, float f) { uint8_t b[4]; memcpy(b, &f, 4); v.insert(v.end(), b, b + 4); }
static void put16(std::vector<uint8_t> &v, uint16_t x) { v.push_back(x & 0xFF); v.push_back(x >> 8); }
static void addCrc(std::vector<uint8_t> &v) {
	uint16_t c = ImetCore::crc16(v.data(), v.size());
	v.push_back(c >> 8); v.push_back(c & 0xFF);
}

static std::vector<uint8_t> burstBytes(uint16_t frame, int hh, int mm, int ss) {
	std::vector<uint8_t> out, p;
	// ePTU
	p = {0x01, 0x04}; put16(p, frame);
	uint32_t pr = 15352; p.push_back(pr & 0xFF); p.push_back((pr >> 8) & 0xFF); p.push_back(pr >> 16);
	put16(p, (uint16_t)(int16_t)-5836); put16(p, 420); p.push_back(23);
	put16(p, 0); put16(p, 0); put16(p, 0); addCrc(p);
	out.insert(out.end(), p.begin(), p.end());
	// eGPS
	p = {0x01, 0x05}; putf(p, 50.62255f); putf(p, 6.42673f); put16(p, 13495 + 5000); p.push_back(9);
	putf(p, 3.0f); putf(p, 4.0f); putf(p, 5.2f); p.push_back(hh); p.push_back(mm); p.push_back(ss); addCrc(p);
	out.insert(out.end(), p.begin(), p.end());
	return out;
}

static bool linearRef = false;   // true: feed the analog discriminator (SDR reference)

int run(double offsetHz, double devHz, double noiseHz, double baudErr, int bursts, bool verbose) {
	std::mt19937 rng(1234);
	std::normal_distribution<double> gauss(0.0, 1.0);
	// symbol stream: idle mark, then 8N1 LSB first, per burst
	std::vector<uint8_t> sym;
	for(int b = 0; b < bursts; b++) {
		for(int i = 0; i < 700; i++) sym.push_back(1);
		auto bytes = burstBytes(100 + b, 12, 0, b % 60);
		for(uint8_t x : bytes) {
			sym.push_back(0);
			for(int i = 0; i < 8; i++) sym.push_back((x >> i) & 1);
			sym.push_back(1);
		}
		for(int i = 0; i < 500; i++) sym.push_back(1);
	}
	const double baud = 1200.0 * (1.0 + baudErr);
	ImetCore core; core.begin(SPS);
	double ph = 0, noiseLp = 0;
	uint8_t acc = 0; int nb = 0; int ok = 0;
	const size_t nSamples = (size_t)(sym.size() / baud * SPS);
	for(size_t n = 0; n < nSamples; n++) {
		double tsec = n / SPS;
		size_t k = (size_t)(tsec * baud);
		if(k >= sym.size()) break;
		double tone = sym[k] ? 1200.0 : 2200.0;
		ph += 2 * M_PI * tone / SPS;
		// FM discriminator noise rises with frequency: differentiated white noise
		double w = gauss(rng) * noiseHz;
		double f = offsetHz + devHz * sin(ph) + (w - noiseLp) * 0.7071;
		noiseLp = w;
		bool done;
		if(linearRef) done = core.feedSample((float)(f / devHz));
		else {
			acc = (acc << 1) | (f > 0 ? 1 : 0);
			done = (++nb == 8) && (nb = 0, core.feedByte(acc));
		}
		{
			if(done) {
				const ImetBurst &r = core.burst();
				if(r.havePtu && r.haveGps) ok++;
				if(verbose)
					printf("burst: pk=%d fr=%u P=%.2f T=%.2f RH=%.2f U=%.1f  %.5f %.5f %.0fm sats=%u %02u:%02u:%02u v=%.1f/%.1f/%.1f dc=%.2f\n",
					       r.packets, r.frame, r.pressure, r.temperature, r.humidity, r.battery, r.lat, r.lon, r.alt,
					       r.sats, r.hour, r.minute, r.second, r.ve, r.vn, r.vu, core.dc());
			}
		}
	}
	printf("offset %+6.0f Hz dev %4.0f noise %5.0f baud %+.1f%%: %d/%d bursts complete, %u good, %u bad CRC, dc %.2f\n",
	       offsetHz, devHz, noiseHz, baudErr * 100, ok, bursts, core.goodPackets, core.badCrc, core.dc());
	return ok;
}

int main() {
	int fail = 0;
	fail += run(0, 4000, 0, 0, 5, true) != 5;
	fail += run(2500, 4000, 0, 0, 5, false) != 5;
	fail += run(-2500, 4000, 0, 0, 5, false) != 5;
	fail += run(0, 4000, 0, 0.005, 5, false) != 5;
	fail += run(0, 4000, 0, -0.005, 5, false) != 5;
	fail += run(1000, 4800, 1000, 0, 5, false) != 5;
	// informative only: where it breaks
	for(double nz : {500.0, 1000.0, 1500.0, 2000.0, 3000.0}) run(0, 4000, nz, 0, 10, false);
	for(double off : {-3500.0, 4500.0}) run(off, 4000, 0, 0, 5, false);
	printf("reference: linear discriminator (what an SDR sees)\n");
	linearRef = true;
	for(double nz : {1000.0, 1500.0, 2000.0, 3000.0, 4000.0}) run(0, 4000, nz, 0, 10, false);
	linearRef = false;
	printf(fail ? "FAIL (%d)\n" : "PASS\n", fail);
	return fail != 0;
}
