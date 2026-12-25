# Changelog

## 0.3.0

### Upgrading

- The workbench listens on `127.0.0.1:4729` by default instead of
  `10.200.0.10:4729`. To keep the old address or receive from other hosts, pass
  `--gsmtap-listen` or set `GSMTAP_LISTEN`. The container image sets its own
  address and is not affected.
- The workbench's preview, modify and encode requests answer 400 for a GSMTAP
  version other than 2. Before, preview answered 500 and the other two sent the
  packet.

### Added

- Library: `MessageType`, `Channel` and `GSMTAP_UDP_PORT`, checked against the
  values recorded from libosmocore. The existing API is unchanged.
- Workbench: message type and Um channel names beside their numbers, also sent
  by the API as `messageTypeName` and `subtypeName`.

### Fixed

- Packet history no longer shrinks to one packet after many forwards.
- `/api/status` and the status card report when receiving has stopped. Saving
  the current listen address starts it again.
