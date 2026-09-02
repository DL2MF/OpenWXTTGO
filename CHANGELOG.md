# Changelog

## 2026-09-02o
New config key mysondy.ver (default 4.1) sets the VER field of every
protocol line. The apps read it as the firmware version they are
talking to; Trova la Sonda 2.0.0.68 works against a receiver running
MySondyGO 3.10 but hangs reading settings from ours, so the claim is
now changeable without a rebuild.
