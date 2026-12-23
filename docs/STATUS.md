# Status and roadmap

Where S0ixStandby stands, what is waiting on test results, and where it goes
next. Updated with each release; as of **0.10.22 (2026-12-22)**. Details per
machine are in [PLATFORMS](PLATFORMS.md), the measurements in
[FINDINGS](FINDINGS.md).

## Where we are

### Platforms

| Platform | Machine | Status |
|---|---|---|
| Tiger Lake | HP EliteBook 840 G8 (maintainer) | ✅ SLP_S0 ~99 %, mostly **S0i3.0**, about 0.2–0.6 %/h on battery; 20.7 h clamshell on AC with 44 maintenance dark wakes, no hang (0.6.29) |
| Raptor Lake-U | Dell Latitude 5540 ([#9](https://github.com/labrouss/S0ixStandby/issues/9)) | ✅ **S0i2.0** with Wi-Fi on: Ice Lake spoof, I219 ULP (`-s0ixlanulp`), AppleSDXC, ForbiddenItlwm |
| Raptor Lake-U | ThinkPad L13 Yoga Gen 4 ([#9](https://github.com/labrouss/S0ixStandby/issues/9)) | ✅ **S0i2.0 97.8 %**, lid wake (SSDT-LID-PRW0) and power-button wake |
| Raptor Lake-H | Huawei MateBook 16s ([#25](https://github.com/labrouss/S0ixStandby/issues/25)), LG gram | ✅ S0i3.0 ~98 % |
| Alder Lake-P | ASUS VivoBook K3402ZA ([#19](https://github.com/labrouss/S0ixStandby/issues/19)) | ✅ SLP_S0 99.9 % without itlwm |
| Raptor Lake-H | ThinkPad E16 Gen 3, NootedGreen ([#7](https://github.com/labrouss/S0ixStandby/issues/7)) | 🟡 PC10 99 %, 1.70 W; SLP_S0 0, left: GbE (I219 PHY, #14); EC dark wakes solved with `-s0ixecfilter` |
| Comet Lake | ThinkPad T14 Gen 1 and others ([#22](https://github.com/labrouss/S0ixStandby/issues/22)) | 🟡 PC10 99 %, SLP_S0 0; blocker map new in 0.7.0, not yet confirmed on hardware |

### Tools and tables

| Area | In the repository |
|---|---|
| App | menu bar app and installer package (0.8.0): last sleep, what to try next, setup check, redacted report |
| Diagnostics | `s0ix-status`, `s0ix-test`, `sleep-loop`, `pmc-sleep-diff`, `wake-report`, `wex-csb-failure`, `s0ix-suggest` (0.7.0; NVRAM vs running boot-args in 0.7.1; kext / scripts / latest-release versions and ISH timing in 0.7.3) |
| ACPI | SSDT-DEEPIDLE, SSDT-PEPFWD (hidden `PNP0D80`), SSDT-LID-PRW0, SSDT-LIDWAKE, SSDT-PBTN-PRW0, SSDT-BATFULL; `wake-ssdt-gen` writes the lid / power-button tables per machine (validated on two machines) |
| Wake | power button (`-s0ixpwrbtnwake` for `PWRBTN_EN` off), keyboard (DeepIdleInputWake), lid (PRW0 on the EC GPE) |
| SLP_S0 blocker maps | Tiger / Alder / Raptor Lake; Cannon / Comet Lake (0.7.0) |
| Device power | Wi-Fi D3, HDA clock/power gating, ISH suspend, I219 S0ix flow and ULP (ME path), RTS522A/524A/525A, PCIe L1.2, unbound devices in D3, HPET comparator fix |

## Waiting on test results

| Item | Issue | Waiting for |
|---|---|---|
| HP 840 G8 drain on 0.7.x (AC night done: clean) | — | `s0ix-test.sh night` on battery, starting below 99 % |
| Dell power LED off in sleep (`EISC` calls around `PEPD._DSM`) | [#9](https://github.com/labrouss/S0ixStandby/issues/9) | SSDT source and OpenCore patch |
| Ethernet link after wake with `-s0ixlanulp` | [#9](https://github.com/labrouss/S0ixStandby/issues/9) | link check; Linux WoL mode |
| I219 PHY flow (rollback, `-s0ixlansmbfirst`) | [#14](https://github.com/labrouss/S0ixStandby/issues/14) | test results |
| E16 SLP_S0: only GbE left (Linux comparison done) | [#7](https://github.com/labrouss/S0ixStandby/issues/7), [#14](https://github.com/labrouss/S0ixStandby/issues/14) | the I219 PHY fix |
| Comet Lake SLP_S0 and the new blocker map | [#22](https://github.com/labrouss/S0ixStandby/issues/22) | `s0ix-status.sh` on 0.7.x |
| Dark internal panel after wake | [#24](https://github.com/labrouss/S0ixStandby/issues/24) | which wake source; `-s0ixpwrbtnwake` |
| GPU CSB stall while awake | [WhateverXe #203](https://github.com/b00t0x/WhateverXe/issues/203) | a natural hang read with `wex-csb-failure.sh` |

## Where to go next

| Version | Candidate | Why |
|---|---|---|
| 0.7.x | Dell power LED table as a per-machine example | once the source is in (#9) |
| 0.8.x | App: "Generate SSDT" for the lid / power-button table, start at login | History came in 0.8.1, the README restructure in 0.8.2 |
| **0.9.0** | **BIOS LPM requirement check in the kext**: read the substate requirement table and name the *required* bits still missing at the halt | replaces the rough blocker list; this comparison found the Latitude 5540's last blockers ([FINDINGS §17](FINDINGS.md)) |
| **0.9.0** | `s0ix-suggest` (and so the app) driven by those required bits | suggestions only for real blockers |
| later | I219 ULP without ME firmware (PHY path) | only if a machine needs it |
| not planned | lid wake on the HP 840 G8 | EC dark wakes there led to GPU hangs; needs the WhateverXe fix first |

Versioning from 0.7: a minor version (0.8.0) for a new kext feature, flag,
table or tool behaviour; a patch version (0.7.1) for fixes and documentation.
