# S0ixStandby 0.10.63 (HP): HP ProBook 4 G1i (Arrow Lake-H) branch

Branch `hp-probook-4-g1i` of a fork of [labrouss/S0ixStandby](https://github.com/labrouss/S0ixStandby).
Used on an HP ProBook 4 G1i (Core Ultra 7 255H, Arrow Lake-H) running macOS Tahoe with OpenCore.
Full machine setup (config, SSDTs, notes): https://github.com/bangmaple/HP-PROBOOK-4-G1i-HACKINTOSH

Base: upstream 0.10.22, commit `f474ca02`, merged in 0.10.62 (one squashed commit, not a git merge); 0.10.61 was on upstream 0.10.11 (`3c0864c`). Earlier installed build 0.10.51 was based on upstream 0.10.5 (`10e6f15`). Upstream credit, license (BSD-3-Clause) and the upstream README are unchanged.
The HP patches never touch `S0ixEcFilter.cpp`. **0.10.62 is installed. The head of this branch, 0.10.63, is only staged.**

## What changed and why

| Area | Change | Why |
|---|---|---|
| `S0ixArl.cpp`, `S0ixArlTables.h`, Info.plist `cpu-c5` | Read-only blocker report for the two Arrow Lake-H PMCs (SoC-M and IOE-P, as Linux `intel_pmc_core` arl.c), LPM requirements from PMT telemetry, PPFEAR map; C-state meter fix on ARL | Upstream had no ARL-H map, so the sleep report could not say what blocked S0i2.x. `-s0ixnoarl`, `-s0ixnoarlcc7` turn it off. |
| IOE LTR (patch 09) | `s0ixioeltrignore=<mask>` | Lets IOE PMC LTR ignore bits be set for sleep tests. |
| `S0ixTcss.cpp` (patches 07/08) | Opt-in `-s0ixtcssd3` [`-s0ixtcssiom`]: Type-C subsystem D3cold before the Deep Idle halt, back on at wake | The IOE PMC needs TMU_PLL_OFF for S0i2.0-2.2. On this HP the firmware's TCSS D3cold device is absent (TRTD = 0), so the TCSS never reached D3cold. Needs `SSDT-TCSSD3` from the main repo; without it nothing happens. |
| `S0ixKbd.cpp` (patches 10b-10d) | `-s0ixkbdprobe` (read-only keyboard light readout, needs `SSDT-KBDLT`), `-s0ixdispoffearly` (display-off `_DSM`s when graphics capability is removed, instead of at the sleep action) | The firmware's own display-off turns the keyboard light off, but S0ixStandby sent it only after every driver slept, so the light stayed on after lid close. 10d: `WillSleep` alone no longer triggers it (a panic on 12-17 had this path in it; root cause unproven). |
| `app/` | pmset log cached between power events, 5 min refresh with tolerance | `pmset -g log` costs about 3 s of CPU per read. `defaults ... legacyRefresh` = old behaviour. |

No `mp_rendezvous` / `mp_cpus_call` and no new periodic kernel work. New MMIO is read-only except the opt-in TCSS path.

## 0.10.62 and 0.10.63 (2026-12-23)

- 0.10.62 (installed): upstream 0.10.22. No PCI config reads behind PCIe links at sleep (`s0ixpcidumpmask=15` restores them) and a "PME status at wake" record.
- 0.10.63 (staged only, not tested on a real sleep): fix for Ethernet being dead after sleep. The `-s0ixl12` L1.2 change is undone at the end of the active action, before IOPCIFamily restores the bridge, instead of in the wake action. New ioreg value "PCI-PM L1.2 last wake".

## Boot-args used on the HP

`-s0ixd3 -s0ixnogpureset -s0ixwifipm -s0ixpcidump -s0ixssramen -s0ixtcssd3 -s0ixecfilter s0ixecignore=09 -s0ixl12 -s0ixkbdprobe -s0ixdispoffearly`

SSDTs used with it (in the main repo, `EFI/OCXE/ACPI`): `SSDT-DEEPIDLE`, `SSDT-TCSSD3`, `SSDT-KBDLT`, `SSDT-LPSSD3`.

## Build

```sh
git clone https://github.com/acidanthera/MacKernelSDK && git -C MacKernelSDK checkout 3f75008
make SDK=$PWD/MacKernelSDK
shasum -a 256 build/Release/S0ixStandby.kext/Contents/MacOS/S0ixStandby
```

Binaries (built from local trees with the same sources; 0.10.62 and 0.10.63 were not rebuilt from a clone):

| Build | sha256 (Contents/MacOS/S0ixStandby) |
|---|---|
| 0.10.63 (staged only) | `3eee794ad13e7390047e0608016426043d0a6722c223e9731a375d7ae99c0174` |
| 0.10.62 (installed) | `d762e56a0a899b78b9dbd8954c31ed29b797006968c27c22e5daff55c0f59b4f` |
| 0.10.61 HP 10d (previous) | `290282517618acccc35b4345b6e748ae9035589124d58d4d1d276613a68563c8` |
| 0.10.51 HP 10d (previous, upstream 0.10.5 base) | `68b47f9b9b9014558b5b57bf4ea5b38be31d3de77d01e0793622b182f1dbe0a6` |
