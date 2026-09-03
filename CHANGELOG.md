# Changelog

## 2026-09-03d
Trova la Sonda's source (github.com/buttim/TrovaLaSonda) shows why it
rejected everything we sent: it splits each BLE notification on "/"
and drops the message unless the last field is exactly "o". Our
trailing CRLF made it "o\r\n". The terminator now goes in its own
notification, as the real receiver sends it. Its parser also wants 23
tokens for "3", i.e. the 21-field BLE variant - keep mysondy.blefull=0.
