/*
 * MainState.h
 * Top-level operating modes of the sketch and the mode-change entry point.
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef MainState_h
#define MainState_h

enum MainState { ST_DECODER, ST_SPECTRUM, ST_WIFISCAN, ST_UPDATE, ST_TOUCHCALIB };

/* Switches the main loop (and the sx1278 background task) to another mode.
 * Defined in RX_FSK.ino. */
void enterMode(int mode);

#endif
