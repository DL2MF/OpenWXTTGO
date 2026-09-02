# Changelog

## 2026-09-02i
BLE characteristics held an empty value until a peer subscribed, so a
client that reads first found nothing and left - which matches MySondy
GO's connect, MTU, disconnect after ~1 s. The current line is now
published to the characteristics once a second regardless of
connection or subscription, and reads are logged.

## 2026-09-02h
New option mysondy.blegen (default 0): advertises a fresh static
random address, so a phone cannot serve a stale cached GATT table.
