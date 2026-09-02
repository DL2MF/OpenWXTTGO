# Changelog

## 2026-09-02l
The BLE service and TX characteristic UUIDs were swapped. A TTGO
flashed with MySondyGO 3.10 shows the truth: service ...6f6e, RX
...6f7e (WRITE, WRITE_NR), TX ...6f8e (NOTIFY, READ, WRITE_NR). We
published ...6f8e as the service, so the apps found no service with
the UUID they wanted and left without one ATT request. Properties now
match the real receiver exactly.
