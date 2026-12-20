Custom fork of [OpenSteamTool](https://github.com/OpenSteam001/OpenSteamTool) used by ClemtoutLauncher.

Changes over upstream:
- **Multi-provider manifest client (`ManifestClient.cpp`)**: supports `20770407`, `sdm`, `manifestdex`, `wudrm`, and `steamrun` templates (`{appId}`, `{depotId}`, `{gid}`), flexible plain/JSON parsing, RTT latency probing (excluding `403`/`502`/`503`), and automatic failover/promotion.
- **Steam CM UDP/TCP + RecvPkt fixes (`Hooks_NetPacket.cpp`, `Structs.h`, `pattern_669fa08e.toml`)**: fixed x64 `CNetPacket` layout (`m_pubData` at `+0x10`, `m_cubData` at `+0x18`), re-enabled `RecvPkt` (`0x5D3030`), and added `NetConnectionSend` (`0xEE7310`) so `GetManifestRequestCode` works on both WebSocket and UDP/TCP CM connections.
- **Automatic in-memory DLC unlock (`Hooks_Package.cpp`, `Hooks_Misc.cpp`)**: resolves `common/parent` / `extended/dlcforappid` in `CheckAppOwnership` and unlocks DLCs whose base game is owned or Lua-unlocked without manual `.lua` entries.
- **TOML configuration (`opensteamtool.toml`)** and Steam client pattern definitions (`patterns/`).
