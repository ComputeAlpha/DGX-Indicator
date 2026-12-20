# DGX-Indicator
LED Matrix Display to monitor resource for DGX Spark, Station and Custom x86 Workstations (ARM64/AMD64)

| Path | Contents |
|---|---|
| `board/` | KiCad projects: `indicator_v1_640LX` (80×8 matrix), `indicator_lite_v1_25LX` (25-LED bar) |
| `docs/` | Board specifications |
| `sw/` | Host daemon `dgx-indicatord` (C++, amd64/arm64): see [sw/README.md](sw/README.md) |
| `sw/protocol/` | Host ↔ firmware contract: [PROTOCOL.md](sw/protocol/PROTOCOL.md), `dgxi_protocol.h`, codec, golden vectors |
