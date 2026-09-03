# Changelog

## 2026-09-03c
The logo now stays up until a screen that clears it is requested - it
was wiped after 3 s, leaving ten seconds of black while WiFi came up.
TFT spectrum: the frequency labels were drawn before the plot tiles
and painted over by them (the skip logic existed only for the OLED),
and getDispSize()'s last two arguments were swapped in loopSpectrum(),
the same bug WifiMgr.cpp already had. Labels and countdown are drawn
after the plot now.
