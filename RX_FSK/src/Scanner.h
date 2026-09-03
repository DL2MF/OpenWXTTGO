

#ifndef _SCANNER_H
#define _SCANNER_H

#include <stdlib.h>
#include <stdint.h>
#include <Arduino.h>
#ifndef inttypes_h
        #include <inttypes.h>
#endif
/* Bins published by /api/spectrum; the sweep is decimated down to this. */
#define SCANNER_APIBINS 512

class Scanner
{
private:
	int countdown = -1;
	void fillTiles(uint8_t *row, int value);

public:	
	void plotResult();
	/* Seconds left on the spectrum screen, or -1 when it does not time out.
	   plotResult() draws it, because on the TFT anything painted before the
	   plot tiles is overwritten by them. */
	void setCountdown(int sec) { countdown = sec; }
	void scan(void);

	/* Last completed sweep, for /api/spectrum. The scan itself takes the
	 * radio away from the decoder for about a second, so the API serves this
	 * cached result and only asks loop() for a fresh one when told to. */
	static int          resultN;        /* number of bins, 0 = never scanned */
	static unsigned long resultMs;      /* millis() when it completed */
	static double       resultStartHz;  /* centre frequency of bin 0 */
	static double       resultStepHz;   /* bin spacing */
	static const int16_t *resultBins(); /* RSSI register value, -2 x dBm */
};

/* Set to 1 to ask loop() for one fresh sweep between decoder cycles. */
extern volatile int apiSpectrumRequest;

extern Scanner scanner;
#endif
