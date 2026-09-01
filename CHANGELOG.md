# Changelog

## 2026-09-01
Fix crash on the direction-circle screen: its 24 kB bitmap was
malloc'd per redraw and never checked, so a failed allocation wrote
to address 0. One buffer is now kept and reused, and circle drawing
is clipped to it.

## 2026-08-31d
Fix link error "dram0_0_seg overflowed": scan buffers now int16_t.
/api/spectrum sent corrupt JSON: writes are bounded, the sweep is
snapshotted, rescan is requested only after the reply is built.
