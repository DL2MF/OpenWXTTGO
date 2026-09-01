# Changelog

## 2026-09-01g
FEATURE_API: rs_msg[cnt+1]=0 left the line unterminated, so println
read past the data. Type-name lookups and Sonde::si() are now
bounds-checked instead of handing back a wild pointer that only
faults later inside printf. (OLED boot-loop still unexplained.)
