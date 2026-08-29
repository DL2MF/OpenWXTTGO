# Changelog

## 2026-08-29c
OpenWX tab embeds mqtt.openwx.de. index.html uses the OpenWX navbar and
btn-owx buttons (CSS in style.css). Livemap gained the mqtt.openwx.de
sidebar and an OpenWXSDR 1.0.62 style receiver marker/popup with a 4h
reception list. live.json rx block: call/board/antenna/frames.

## 2026-08-29b
WebIf -> WebUI. Removed all APRS and Chasemapper. FIX: livemap must be
served without the %PLACEHOLDER% processor - it pairs '%' sequentially
and deletes between, which blanked the page.

## 2026-08-29a
Split RX_FSK.ino 4247 -> 965 lines into src/ modules.
