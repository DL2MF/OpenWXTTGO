# Changelog

## 2026-09-02p
An nRF capture of our own BLE output showed BATV = 40049 mV: the
AXP192 answers even with no cell attached, and an app scaling that
against BAT-MIN/BAT-MAX gets nonsense. A reading outside 2500-4500 mV
is now reported as "no battery" (0), which is what BAT-PIN=0 already
tells the app. Line formats themselves match the spec.
