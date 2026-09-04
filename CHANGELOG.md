# Changelog

## 2026-09-04
SondeHub upload fix: the OpenWX API handler ran on every pass and drained
the socket it shared with the SondeHub uploader, eating the HTTP ack, so
the uploader sat in WAITACK discarding frames. The API now has its own
socket and only runs when enabled. Added a 15 s ack timeout (as in
dl9rdz dev2) and a 6-frame queue so the ack round trip no longer costs
frames. System Health shows sent/offered, lost and timeouts. SPIFFS 2.46.
