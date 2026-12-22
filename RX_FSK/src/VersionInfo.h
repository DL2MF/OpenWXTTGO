/*
 * VersionInfo.h
 * Declarations for the build identity defined in version.h.
 *
 * version.h *defines* these symbols and must therefore be included by exactly
 * one translation unit (RX_FSK.ino). Every other module includes this header.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef VersionInfo_h
#define VersionInfo_h

extern const char *version_name;
extern const char *version_id;
extern const char *version_short;	// "3.1.001": software version shown and uploaded
extern const char *map_name;
extern const int SPIFFS_MAJOR;
extern const int SPIFFS_MINOR;

#endif
