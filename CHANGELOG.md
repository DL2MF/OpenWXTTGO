# Changelog

## 2026-09-02h
New option mysondy.blegen (default 0). Android caches a device's GATT
table per BLE address and never refreshes it for an unbonded peer, so
a phone that met this receiver under different services keeps being
handed the old table - which is why nRF Connect works (it calls
refresh()) and the apps do not. Bumping blegen advertises a fresh
static random address, so every phone sees a new device.

## 2026-09-02g
BLE: stop starting an MTU exchange and restarting advertising inside
onConnect; two ATT transactions on one bearer broke discovery.
