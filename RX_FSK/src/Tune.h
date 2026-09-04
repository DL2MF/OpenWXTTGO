/*
 * Tune.h
 * Manual tuning: pin the receiver to one frequency and sonde type instead of
 * letting it walk the channel list.
 *
 * This started life inside MySondy.cpp, because the MySondy apps were the
 * first thing able to tune the receiver remotely. It is not a MySondy idea
 * though - the live map's "Enter Frequency" dialog wants exactly the same
 * behaviour - so it lives here and both callers use it.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef Tune_h
#define Tune_h

/* True while the receiver is held on a manually chosen channel. Sonde.cpp
   honours this: a receive timeout no longer advances to the next channel,
   though a real keypress still does. */
extern bool rxPinned;

/* Ask for a channel. Safe to call from any task - the change is applied by
   rxTuneApply() on the main loop task, because retuning touches the rx task's
   state. haveType 0 keeps whatever type the channel already had.
   Frequencies outside the 400-406 MHz band this receiver covers are ignored. */
void rxTuneRequest(double mhz, int haveType, int type);

/* Let the scanner have the receiver back. */
void rxTuneRelease();

/* Apply a pending request. Main loop task only. */
void rxTuneApply();

/* What is currently pinned, for the status reply. freq is 0 when nothing is. */
double rxTunedFreq();
int    rxTunedType();

#endif
