# Changelog

## 2026-09-05b
Added docs/manual/manual.html: a 20-chapter user manual in the OpenWX
manual style, written from the code and then fact-checked against it.
The audit found 26 discrepancies, all corrected - including that the
Station tab's "Enable OpenWX upload" block is stored but not
implemented (use Import API -> Upload to this server). Three stale help
strings in the UI were wrong and are fixed: the Logfile caption still
said one point per 30 s, MYCALL claimed to be the BLE name, and the
screen-set help mentioned a custom screens.txt that is never loaded.
