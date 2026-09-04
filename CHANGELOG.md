# Changelog

## 2026-09-04c
Configuration in the live map's System menu no longer embeds the whole
setup page: config.html?embed=1 renders only the tabs and the form,
drops its own card and header, keeps the save POST inside the frame,
and its Close asks the map to hide the modal instead of navigating the
window to index.html. The modal lost its own footer - the config page
brings Close and Save changes. SPIFFS 2.48.
