# Changelog

## 2026-09-01h
MESSAGE_BUFSZ 38912 -> 16384: the old size overflowed dram0_0_seg on
its own, before BLE. Frees 22528 bytes of static DRAM; largest real
body is ~5 kB. live.json now stops adding channels while a full entry
still fits. Removed stray NimBLE library copies from src/.

## 2026-09-01g
FEATURE_API: rs_msg[cnt+1]=0 left the line unterminated, so println
read past the data. Type-name lookups and Sonde::si() are now
bounds-checked instead of handing back a wild pointer that only
faults later inside printf. (OLED boot-loop still unexplained.)
