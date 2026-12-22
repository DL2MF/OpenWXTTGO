/*
 * JsonUtil.h
 * Minimal helper for the hand-built JSON payloads in this firmware.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef JsonUtil_h
#define JsonUtil_h

#include <stdio.h>
#include <stddef.h>

/* Copy src into buf as the body of a JSON string, escaping the characters that
 * would otherwise break the document. Needed because several strings reach the
 * payloads from user config or from tables that contain quotes - the board
 * descriptions in fingerprintText[] carry things like: 0.9" OLED@21,22
 * Returns buf, so it can be used directly as a printf argument. */
static inline const char *jsonstr(const char *src, char *buf, size_t buflen) {
  size_t o = 0;
  if (!src) src = "";
  while (*src && o + 7 < buflen) {
    unsigned char c = (unsigned char)*src++;
    if (c == '"' || c == '\\') { buf[o++] = '\\'; buf[o++] = c; }
    else if (c == '\n') { buf[o++] = '\\'; buf[o++] = 'n'; }
    else if (c == '\r') { buf[o++] = '\\'; buf[o++] = 'r'; }
    else if (c == '\t') { buf[o++] = '\\'; buf[o++] = 't'; }
    else if (c < 0x20) { o += snprintf(buf + o, buflen - o, "\\u%04x", c); }
    else buf[o++] = c;
  }
  buf[o] = 0;
  return buf;
}

/* Board description for the startup GPIO fingerprint. */
static inline const char *boardName(int fingerprint, const int *values, const char **texts) {
  for (int i = 0; values[i] != -1; i++) {
    if (values[i] == fingerprint) return texts[i];
  }
  return "Unknown board";
}

/* What the station reports as its hardware: the Board setting when it
   overrides the autodetection, otherwise the fingerprint's description.
   A T-Beam 1.0 with TFT is often fingerprinted as "T-Beam (V0.7), OLED"
   (GPIO12 strapping), and MQTT/WebUI repeated that even with board=6. */
const char *boardName(int board);   /* Sonde.cpp */
static inline const char *hardwareName(int boardSetting, int fingerprint, const int *values, const char **texts) {
  if (boardSetting > 0) return boardName(boardSetting);
  return boardName(fingerprint, values, texts);
}

#endif
