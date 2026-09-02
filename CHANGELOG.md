# Changelog

## 2026-09-02m
The "?" settings request always answered with the serial variant of
the "3/..." line, which carries four fields (LCDON/BLUON/COM/BAUD)
that the BLE variant does not - so the app parsed 21 fields, met four
more, and never finished. The reply now follows the transport the
frame arrived on. Also: no pin field is negative any more (0 means
"not installed"), and MYCALL is capped at the spec's 8 characters.
