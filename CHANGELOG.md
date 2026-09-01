# Changelog

## 2026-09-01f
Fix the intermittent garbage from /api/spectrum and friends.
AsyncBasicResponse::_ack splits its String per TCP ack and never
checks the allocation; on a tight heap it wrote packet-sized reads
from an empty String, putting foreign heap on the wire. All 26
generated bodies now use the malloc-checked chunked path.
Page shells send Cache-Control: no-cache.
