# Changelog

## 2026-09-02d
MySondy BLE notified every characteristic. A peer subscribed to two of
them got chunk1(A) chunk1(B) chunk2(A)... and reassembled nonsense.
Notify only where the peer subscribed; the full line stays readable
for a peer that polls.

## 2026-09-02c
BLE: every notification was cut at 20 bytes - one carries MTU-3 and no
client ran an MTU exchange. Lines are split to the MTU in force, the
receiver starts the exchange, callbacks queue replies for loopTask.
