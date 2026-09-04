/*
 * Tune.cpp - see Tune.h
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <string.h>

#include "Tune.h"
#include "Sonde.h"

bool rxPinned = false;

static volatile bool pendingPin = false;
static volatile bool pendingRelease = false;
static double    pendingFreq = 0;
static int       pendingType = STYPE_RS41;
static bool      pendingHasType = false;
static int       pinnedSlot = -1;

void rxTuneRequest(double mhz, int haveType, int type) {
  if (mhz < 400.0 || mhz > 406.0) return;   /* the band this receiver covers */
  if (haveType && (type < 0 || type >= NSondeTypes)) return;
  pendingFreq = mhz;
  pendingHasType = haveType != 0;
  if (haveType) pendingType = type;
  pendingRelease = false;
  pendingPin = true;
}

void rxTuneRelease() {
  pendingPin = false;
  pendingRelease = true;
}

double rxTunedFreq() {
  if (!rxPinned || pinnedSlot < 0) return 0;
  return sonde.sondeList[pinnedSlot].freq;
}

int rxTunedType() {
  if (!rxPinned || pinnedSlot < 0) return -1;
  return sonde.sondeList[pinnedSlot].type;
}

void rxTuneApply() {
  if (pendingRelease) {
    pendingRelease = false;
    rxPinned = false;
    /* The channel itself stays in the list; the scanner simply moves on from
       it at the next timeout, so a released pin behaves like any other
       channel rather than vanishing mid-decode. */
    return;
  }
  if (!pendingPin) return;
  pendingPin = false;

  /* Use a slot past the channels read from qrg.txt, so a manual tune never
     overwrites one of the user's own frequencies. Only when the list is
     completely full do we fall back to the last slot, which is what
     nextRxFreq() uses. */
  if (pinnedSlot < 0)
    pinnedSlot = (sonde.nSonde < sonde.config.maxsonde) ? sonde.nSonde
                                                        : sonde.config.maxsonde - 1;
  if (pinnedSlot < 0) return;

  SondeInfo *si = &sonde.sondeList[pinnedSlot];
  si->active = 1;
  si->freq = pendingFreq;
  if (pendingHasType) si->type = (SondeType)pendingType;
  strncpy(si->launchsite, "Manual", sizeof(si->launchsite) - 1);
  si->launchsite[sizeof(si->launchsite) - 1] = 0;

  sonde.currentSonde = pinnedSlot;
  rxtask.currentSonde = pinnedSlot;
  /* -1 means the rx task has consumed the previous request; anything else is a
     transition still in flight, and overwriting it would lose that one. */
  if (rxtask.activate == -1) rxtask.activate = ACT_SONDE(pinnedSlot);
  rxPinned = true;
}
