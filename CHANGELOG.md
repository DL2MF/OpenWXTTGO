# Changelog

## 2026-09-02e
BLE log showed the app connecting, negotiating MTU 247, then never
writing a CCCD and never disconnecting - it fails at service
discovery, not at our data. Create RX before TX so the handles match
the original's order, and warn on the console when a peer stays
connected for 5 s without subscribing.

## 2026-09-02d
BLE notified every characteristic; a peer subscribed to two got
interleaved chunks. Notify only where the peer subscribed.
