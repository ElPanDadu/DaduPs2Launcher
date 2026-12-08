# DaduPS2Launcher (DPL)

A modern, high-speed PlayStation 2 game launcher designed for real PS2 hardware — featuring dual UI skins (**Persona 5** & **Classic PS5**), native **UDPFS Ethernet streaming**, universal **USB & Bluetooth DirectInput/XInput/DualSense** controller support, and one-click **FreeMcBoot Auto-Boot**.

> **Companion PC App:** Pair **DaduPS2Launcher (DPL)** with **[DaduPS2IsoManager](https://github.com/ElPanDadu/DaduPs2IsoManager)** for one-click LAN game streaming over Ethernet with a 32 MiB RAM read-ahead cache and live telemetry monitor.

---

## Highlights & Features

### Dual Modern UI Skins & Library Management
- **Persona 5 Skin & Classic PS5 Skin** — switch skins cleanly with animated diagonal wipe/curtain transitions and smooth 60 fps navigation.
- **`ARTL/` Wide Cover Art & `LOGO/` Support** — prioritizes crisp `ARTL/` covers with seamless fallback to standard `ART/`.
- **Unified Games, Apps & Files Tabs** — browse all games across connected devices, scan & launch ELF apps directly from Memory Card (`mc0:`/`mc1:`) and USB, and manage files on-console.
- **14 Menu Resolutions + GSM Override + 10 s Safety Timer** — safe live video-mode switching with automatic 10-second rollback if your display loses signal.
- **FreeMcBoot Auto-Boot (`FREEMCB.CNF`)** — configure `DPL` (`PS2L.ELF`) as your automatic FreeMcBoot boot target right from **Settings**, with automatic `FREEMCB.CNF.BAK` backup and `OSDSYS` fallback.

### Native Ethernet Streaming via UDPFS (`udpfs:`) — Zero SMB
- **100% SMB-free network stack** — replaces legacy SMB/SMSTCPIP with lightweight IOP **UDPFS over UDPRDMA** (`udpfs_smap`, `udpfs_ministack`, `udpfs_ioman`, `udpfs_fhi`, `udpfs_cdvdman`, `udpfs_mcemu`), freeing substantial IOP RAM for demanding games.
- **Zero-Config Auto-Discovery & `/24` Auto-Subnet Matching** — automatically discovers **[DaduPS2IsoManager](https://github.com/ElPanDadu/DaduPs2IsoManager)** (or `udpfsd`/`PS2-Servers`) on your LAN and adapts the PS2 IP to match your PC's subnet with gratuitous ARP.
- **Full In-Game Read/Write & VMC Support** — supports persistent ISO & VMC handles across IOP resets.
- **Anti-Stutter FMV Streaming Pipeline**:
  - Immediate window/duplicate/NACK/FIN ACKs from SMAP `IntrHandlerThread` via an isolated 48-byte `pkt_ack` buffer (eliminates 2-RTT stalls on `16 KiB` reads).
  - Combined single-alarm `udprdma_send_recv()` eliminating double `SetAlarm`/`CancelAlarm` overhead on every block read.
  - Fixed SMAP `HandleRxIntr()` packet accounting to suppress periodic MDIO PHY link checks during active streaming.
  - `8 KiB` (`4`-sector) unaligned bounce reads in `device-udpfs.c` and `~5 ms` stream reschedule backoff in `streaming.c`.
  - Dynamic IOP `USBD` priority (`thpri=24,25` in `UDPFS_MODE + PADEMU` vs `thpri=2,3` in `BDM_USB_MODE`) so USB controllers never preempt Ethernet DMA or disc streaming.

### Universal Controller Support (Menu + In-Game `PadEmu`)
- **Sony**: DualSense (PS5), DualShock 4 (PS4), DualShock 3 (PS3) — USB & Bluetooth.
- **Microsoft / XInput**: Xbox Series X|S, Xbox One, Xbox 360, GameSir Kaleid (GIP & XInput) — `125 Hz` (`8 ms`) steady-state IOP polling to prevent USB interrupt storms during FMVs, plus `LB+RB+Back+Start` reset combo.
- **Universal DirectInput / HID (USB & Bluetooth Classic)**:
  - Multi-interface HID descriptor parser (`1024 B` descriptors, 4-way/8-way hats, split Z-axis, simulation triggers, Android/Switch/Logitech/generic gamepads).
  - Bluetooth Classic **L2CAP SDP** `HIDDescriptorList` extraction (`PSM 0x0001`).
  - Automatic 2-player **Twin USB** adapter support and Virtual Multitap (up to 4 players).
  - Custom button remapping presets (`padremap`) & macros.

### Supported Storage Devices
- **Ethernet (UDPFS)** — via [DaduPS2IsoManager](https://github.com/ElPanDadu/DaduPs2IsoManager), `udpfsd`, or `PS2-Servers`
- **USB FAT32 / exFAT** & **USB HDD**
- **MX4SIO**
- **Internal HDD (APA & exFAT GPT/MBR)**
- **Memory Card Apps (`mc0:` / `mc1:`)**

---

## Download & Installation

1. Download **`PS2L.ELF`** (or `DaduPS2Launcher-v1.0.0.zip`) from **[GitHub Releases](https://github.com/ElPanDadu/DaduPs2Launcher/releases)**.
2. Copy `PS2L.ELF` to your USB drive (`mass:/APPS/` or root) or Memory Card (`mc0:/APPS/`).
3. Launch `PS2L.ELF` from FreeMcBoot / uLaunchELF (optionally enable **Settings → FMCB Auto-Boot** to boot straight into DPL on power-on).
4. For Ethernet play, run **[DaduPS2IsoManager](https://github.com/ElPanDadu/DaduPs2IsoManager)** on your PC and click **Start UDPFS Server**.

---

## Building from Source

Requires the modern **PS2DEV / PS2SDK** toolchain (`ee-gcc`, `iop-gcc`, `gsKit`, `ps2-packer`):

```bash
export PS2DEV=/path/to/ps2dev
export PS2SDK=$PS2DEV/ps2sdk
export GSKIT=$PS2DEV/gsKit
export PATH=$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PS2DEV/dvp/bin:$PS2SDK/bin:$PATH

make -j$(nproc)
```

The packed PlayStation 2 executable is produced at `PS2L.ELF`.

---

## Credits & License

**DaduPS2Launcher (DPL)** is maintained by **[ElPanDadu](https://github.com/ElPanDadu)** and builds upon the awesome work of the PlayStation 2 homebrew community:
- **[PS2-Launcher](https://github.com/Irfanlesnar/PS2-Launcher)** by **Irfan Ahamed (`@Irfanlesnar`)**
- **[Open PS2 Loader (OPL)](https://github.com/ps2homebrew/Open-PS2-Loader)** developers & contributors
- **[Neutrino](https://github.com/rickgaiser/neutrino)** (`rickgaiser`) & **[RiptOPL](https://github.com/NathanNeurotic/RiptOPL)** (`NathanNeurotic`) for the UDPFS / UDPRDMA IOP stack
- **PSBBN Art Database** contributors & testers

See [CREDITS.md](CREDITS.md) for the full list of contributors.

Licensed under the **Academic Free License ("AFL") v3.0** — see [LICENSE](LICENSE).
