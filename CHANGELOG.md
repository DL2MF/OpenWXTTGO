# Changelog

## 2026-08-31d
Fix link error "dram0_0_seg overflowed": scan buffers now int16_t.
/api/spectrum sent corrupt JSON: writes are bounded, the sweep is
snapshotted, rescan is requested only after the reply is built.

## 2026-08-31c
/api/spectrum (freqs_mhz, power_db, noise_floor; ?scan=1 requests a
fresh sweep) and /api/frequency_repository in the gateway record
shape. Version string is now "OpenWXTTGO 2.36".
Landing positions kept in SPIFFS for 72 h, listed in the map
sidebar; three-dot menu on the tiles to remove or forget one.
