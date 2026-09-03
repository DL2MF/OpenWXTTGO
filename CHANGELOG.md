# Changelog

## 2026-09-02v
Link icons were drawn once and then wiped: the partial display updates
repaint that corner far more often than updateDisplay() runs, and the
change cache stopped them coming back. Repainted every full update
now, and through drawBitmap() so the TFT write takes the SPI mutex.
OTA removed: OTAUpdate.*, ST_UPDATE, /update.html, /upd.html and the
now-unused template processor(). SPIFFS 2.42.
