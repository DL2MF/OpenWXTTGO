/*
 * OTAUpdate.h
 * Over-the-air firmware and filesystem update over plain HTTP.
 *
 * Extracted verbatim from RX_FSK.ino; no functional change.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef OTAUpdate_h
#define OTAUpdate_h

/* Update server. updatePrefix selects the master or the devel build and is
 * set from the web UI before entering ST_UPDATE. */
extern const char *updateHost;
extern int updatePort;
extern const char *updatePrefixM;
extern const char *updatePrefixD;
extern const char *updatePrefix;

/* Fetches update.fs.bin and update.ino.bin and flashes them, then returns to
 * ST_DECODER. Runs from the main loop while mainState == ST_UPDATE. */
void execOTA();

#endif
