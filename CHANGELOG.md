# Changelog

## 2026-09-03e
SondeHub uploads: software_name / software_version are now configurable
(sondehub.software, sondehub.swversion) instead of hardwired to
version.h. Empty means this firmware's own identity, which stays the
default - set them to whatever SondeHub registers the uploader as,
once it is registered.
