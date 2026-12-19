# S0ixStandby 0.10.61 (HP 10d): HP ProBook 4 G1i (Arrow Lake-H) branch

Branch `hp-probook-4-g1i` of a fork of [labrouss/S0ixStandby](https://github.com/labrouss/S0ixStandby).
Used on an HP ProBook 4 G1i (Core Ultra 7 255H, Arrow Lake-H) running macOS Tahoe with OpenCore.
Full machine setup (config, SSDTs, notes): https://github.com/bangmaple/HP-PROBOOK-4-G1i-HACKINTOSH

Base: upstream 0.10.11, commit `3c0864c` (upstream main on 2026-12-20). Earlier installed build 0.10.51 was based on upstream 0.10.5 (`10e6f15`). Upstream credit, license (BSD-3-Clause) and the upstream README are unchanged.
The HP patches never touch `S0ixEcFilter.cpp`. This branch is the build that is installed (0.10.61).

## What changed and why

| Area | Change | Why |
|---|---|---|
| `S0ixArl.cpp`, `S0ixArlTables.h`, Info.plist `cpu-c5` | Read-only blocker report for the two Arrow Lake-H PMCs (SoC-M and IOE-P, as Linux `intel_pmc_core` arl.c), LPM requirements from PMT telemetry, PPFEAR map; C-state meter fix on ARL | Upstream had no ARL-H map, so the sleep report could not say what blocked S0i2.x. `-s0ixnoarl`, `-s0ixnoarlcc7` turn it off. |
| IOE LTR (patch 09) | `s0ixioeltrignore=<mask>` | Lets IOE PMC LTR ignore bits be set for sleep tests. |
| `S0ixTcss.cpp` (patches 07/08) | Opt-in `-s0ixtcssd3` [`-s0ixtcssiom`]: Type-C subsystem D3cold before the Deep Idle halt, back on at wake | The IOE PMC needs TMU_PLL_OFF for S0i2.0-2.2. On this HP the firmware's TCSS D3cold device is absent (TRTD = 0), so the TCSS never reached D3cold. Needs `SSDT-TCSSD3` from the main repo; without it nothing happens. |
| `S0ixKbd.cpp` (patches 10b-10d) | `-s0ixkbdprobe` (read-only keyboard light readout, needs `SSDT-KBDLT`), `-s0ixdispoffearly` (display-off `_DSM`s when graphics capability is removed, instead of at the sleep action) | The firmware's own display-off turns the keyboard light off, but S0ixStandby sent it only after every driver slept, so the light stayed on after lid close. 10d: `WillSleep` alone no longer triggers it (a panic on 12-17 had this path in it; root cause unproven). |
| `app/` | pmset log cached between power events, 5 min refresh with tolerance | `pmset -g log` costs about 3 s of CPU per read. `defaults ... legacyRefresh` = old behaviour. |

No `mp_rendezvous` / `mp_cpus_call` and no new periodic kernel work. New MMIO is read-only except the opt-in TCSS path.

## Boot-args used on the HP

`-s0ixd3 -s0ixnogpureset -s0ixwifipm -s0ixpcidump -s0ixssramen -s0ixtcssd3 -s0ixecfilter s0ixecignore=09 -s0ixl12 -s0ixkbdprobe -s0ixdispoffearly`

SSDTs used with it (in the main repo, `EFI/OCXE/ACPI`): `SSDT-DEEPIDLE`, `SSDT-TCSSD3`, `SSDT-KBDLT`, `SSDT-LPSSD3`.

## Build

```sh
git clone https://github.com/acidanthera/MacKernelSDK && git -C MacKernelSDK checkout 3f75008
make SDK=$PWD/MacKernelSDK
shasum -a 256 build/Release/S0ixStandby.kext/Contents/MacOS/S0ixStandby
```

The result is byte-identical to the installed binary (MacKernelSDK `3f75008`):

| Build | sha256 (Contents/MacOS/S0ixStandby) |
|---|---|
| 0.10.61 HP 10d (installed) | `290282517618acccc35b4345b6e748ae9035589124d58d4d1d276613a68563c8` |
| 0.10.51 HP 10d (previous, upstream 0.10.5 base) | `68b47f9b9b9014558b5b57bf4ea5b38be31d3de77d01e0793622b182f1dbe0a6` |
