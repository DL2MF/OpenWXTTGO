# Changelog

## 2026-09-02g
BLE: stop starting an MTU exchange and restarting advertising inside
onConnect. Clients that run their own MTU exchange (the apps do, nRF
Connect does not) then had two ATT transactions on one bearer and
Android's discoverServices() gave up silently. Chunking already copes
with MTU 23, so there is nothing to gain by asking.

## 2026-09-02f
New config option mysondy.nus (default 0): the Nordic UART service is
now opt-in. The MySondy service is unaffected.
