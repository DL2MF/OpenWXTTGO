/*
 * IMET4.h
 * iMet-4 / iMet-1 radiosonde (Bell-202 AFSK 1200 Bd on FM) on the SX127x.
 * Experimental: the SX127x has no FM audio output, so the packet engine is
 * used as a 1-bit sampler of its FSK slicer; see IMET4.cpp.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */
#ifndef IMET4_h
#define IMET4_h

#include <Arduino.h>
#include "ImetCore.h"

class IMET4
{
public:
	int setup(float frequency);
	int receive();
	int waitRXcomplete();
private:
	void startRx();
	void afcStep();
	int publish(const ImetBurst &b);
	ImetCore core;
	float baseFreq = 0;
	float sampleRate = 0;
	int32_t afcHz = 0;
	int8_t afcSign = 1;
	float afcLastDc = 0;
	bool afcJustMoved = false;
	uint32_t afcLastAt = 0;
	uint32_t overruns = 0;
	// sonde identity
	int64_t previousUtc = 0;
	uint16_t previousFrame = 0;
	bool imet1 = false;
	int64_t latchedPowerOn = 0;
};

extern IMET4 imet4;

#endif
