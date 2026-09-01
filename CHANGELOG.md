# Changelog

## 2026-09-01
Direction-circle screen: the 24 kB bitmap it allocated per redraw no
longer fits the fragmented heap, and an unchecked malloc made that a
crash. Now rendered by scanline into a 1.7 kB band buffer, blitted a
few rows at a time, with all writes clipped.

## 2026-08-31d
Fix link error "dram0_0_seg overflowed": scan buffers now int16_t.
/api/spectrum sent corrupt JSON: writes are bounded, the sweep is
snapshotted, rescan is requested only after the reply is built.
