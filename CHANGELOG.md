# Changelog

## 2026-09-02f
New config option mysondy.nus (default 0): the Nordic UART service is
now opt-in. It only ever existed so a generic BLE terminal could watch
the stream; the original receiver has no such service, and a client
that walks the whole GATT table may not expect one. The MySondy
service is unaffected.

## 2026-09-02e
BLE: the app connects, negotiates MTU 247, then never writes a CCCD -
it fails at service discovery. RX is created before TX to match the
original's handle order.
