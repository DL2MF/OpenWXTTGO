# Changelog

## 2026-09-02q
A command reply is now followed by a full interval before the next
periodic status line, so a client that reads the notifications after
its request as the answer does not find a "0/..." mixed in. An nRF log
from a MySondyGO 3.10 board shows no notifications at all during 12
seconds with notifications enabled and no sonde - the real receiver
may not stream while idle, unlike ours.
