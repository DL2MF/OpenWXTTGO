# Changelog

## 2026-09-02s
New option mysondy.blefull (default 0). Our serial "3/..." reply is
byte-identical to the MySondyGO 3.10 reference; the shorter reply seen
is the BLE variant, which the API document says carries 21 fields to
serial's 25. That document already proved wrong about SIGN, so
blefull=1 sends the 25-field variant over BLE too, for an app that
expects it.
