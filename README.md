<p align="center"><img src="docs/images/icon.png" width="128" height="128" alt="S0ixStandby app icon: a laptop asleep under a crescent moon"></p>

# S0ixStandby

> **HP ProBook 4 G1i (Arrow Lake-H) branch, 0.10.61 HP 10d (upstream 0.10.11 + HP patches).** What this fork changes and why: [HP-PROBOOK.md](HP-PROBOOK.md).

*(formerly TGLStandby, the working title)*

Real sleep for macOS on Intel laptops whose ACPI S3 is broken or missing:
macOS sleeps in **Deep Idle** (the S0 sleep built into XNU) with the Modern
Standby (S0ix) calls PC firmware expects, instead of S3. Generic: any Intel
laptop with an ACPI LPS0 device (`PNP0D80`); **not AMD**.

[![build](https://github.com/labrouss/S0ixStandby/actions/workflows/build.yml/badge.svg)](https://github.com/labrouss/S0ixStandby/actions/workflows/build.yml)

> **New in 0.8: the S0ixStandby app.** A menu bar app that shows how deep
> the last sleep went, what to try next, a history of your sleeps, and makes
> a redacted report for an issue. Install `S0ixStandby-<version>.pkg` from the
> [releases](https://github.com/labrouss/S0ixStandby/releases); see
> [the app](#the-app).

**Status: pre-release 0.8.** Built and released by GitHub Actions only.
**Testers with other laptops wanted**, see [Testing wanted](#testing-wanted).

## What works

| | |
|---|---|
| Sleep | Deep Idle from the Apple menu, the power button, the lid or idle sleep; session kept |
| Power | HP EliteBook 840 G8 (Tiger Lake): **~0.25 W** asleep, SLP_S0 ~99 %, mostly **S0i3.0**, 0.2–0.6 %/h on battery (Linux s2idle on the same machine: 0.76 W) |
| Wake | power button, RTC, a key with [DeepIdleInputWake](DeepIdleInputWake/README.md), the lid where the firmware allows it ([SETUP](docs/SETUP.md#waking-from-deep-idle-power-button-lid-keyboard)); maintenance dark wakes go back to sleep |
| Graphics | WhateverXe acceleration survives sleep (Tiger / Alder / Raptor Lake Iris Xe) |
| Platforms | Tiger Lake, Alder Lake-P, Raptor Lake-U/H reach SLP_S0 (S0i2.0 / S0i3.0); Comet / Kaby Lake reports in progress. Per machine: [PLATFORMS](docs/PLATFORMS.md); summary and what's open: [STATUS](docs/STATUS.md) |
| Reports | per sleep: SLP_S0, S0i2.0 / S0i3.0, C-states, PCH blocks still on, GPU and display state, wake source; in the app or `macos/s0ix-status.sh` |

Limitations (mostly in the graphics driver, and lid wake on some machines):
[LIMITATIONS](docs/LIMITATIONS.md).

## Quick start

1. `SSDT-DEEPIDLE.aml` → `EFI/OC/ACPI/` and `ACPI > Add`.
2. `S0ixStandby.kext` (Release, from the
   [releases](https://github.com/labrouss/S0ixStandby/releases)) →
   `EFI/OC/Kexts/` and `Kernel > Add` (no dependencies, `MinKernel` empty).
3. On Tiger / Alder / Raptor Lake, spoof **Ice Lake** in `Cpuid1Data`
   (`E5060700 00000000 00000000 00000000`): other spoofs can cap the core at C6
   and the package at PC2 ([SETUP](docs/SETUP.md#cpuid-spoof-and-deep-idle)).
4. `sudo pmset -a hibernatemode 0 standby 0 powernap 0 tcpkeepalive 0`.
5. Reboot. `ioreg -rd1 -c IOPMrootDomain | grep DeepIdle` must show
   `IOPMDeepIdleSupported = Yes`. If `ioreg -c S0ixStandby` is empty (the
   kext didn't load), the firmware hides its `PNP0D80` device: add
   `SSDT-PEPFWD.aml` too.
6. Install the app (`S0ixStandby-<version>.pkg`), sleep for a few minutes,
   wake, and look at **Last sleep** and **What to try next**.

Keep any existing S3 workaround (e.g. a `_S3` → soft-off patch): if macOS
picks S3 instead of Deep Idle, you get the old behaviour. On AC with
`Battery full state = stuck`, add SSDT-BATFULL ([BATTERY-FULL](docs/BATTERY-FULL.md)).

**Recommended setups** for Tiger Lake and for Alder / Raptor Lake (WhateverXe
build, boot-args, Wi-Fi driver, card reader, Ethernet):
[SETUP](docs/SETUP.md). Every boot-arg: [BOOT-ARGS](docs/BOOT-ARGS.md).

## The app

`S0ixStandby-<version>.pkg` installs a menu bar app (macOS 13+) and the
scripts. It reads what the kext measured, without root, and doesn't touch the
kext or the EFI. Screenshots: [docs/APP.md](docs/APP.md).

<p align="center"><img src="docs/images/app/last-sleep.png" width="720" alt="The app's Last sleep pane: SLP_S0, PC10, CC7, dark wakes, substates, C-states and recent sleeps"></p>

| | |
|---|---|
| Menu bar | the last sleep at a glance: laptop with a filled moon = SLP_S0 reached, with dots = PC10 only, outline moon = no sleep yet, triangle = shallow |
| Last sleep | SLP_S0, PC10, CC7, dark wakes, S0i2.0 / S0i3.0, device states, PCH blocks still on |
| History | each sleep while the app runs: length, AC / battery, SLP_S0 over the whole sleep, deepest substate, dark wakes, drain %/h |
| What to try next | the same hints as `s0ix-suggest.sh`, from what fixed other machines |
| Details | everything `s0ix-status.sh` shows, grouped and filterable |
| Setup check | kext / app / scripts versions, Deep Idle, blocker map, Wi-Fi driver, boot-args this boot vs NVRAM |
| Report for GitHub | `s0ix-status.sh` with identifiers removed, ready to paste into an issue |

Ad-hoc signed, not notarized: on first open allow it once in System Settings
→ Privacy & Security. Dark mode follows macOS. Details: [app/README.md](app/README.md).

## When it doesn't sleep deep

Open the app's **What to try next**, or run `sudo bash macos/s0ix-status.sh`
(its last section is the same list). The usual causes, in order:

| Symptom | Usual cause |
|---|---|
| Core CC7 0 %, package at PC2/PC6 | CPUID spoof: use Ice Lake ([SETUP](docs/SETUP.md#cpuid-spoof-and-deep-idle)) |
| PC10 low, display power wells on at sleep | the graphics driver keeps the display up: WhateverXe's sleep-wells patch ([SETUP](docs/SETUP.md#recommended-setup-alder--raptor-lake--whateverxe)) |
| PC10 99 %, SLP_S0 0 | a PCH block still on: Wi-Fi on itlwm (use AirportItlwm / ForbiddenItlwm), Ethernet (`-s0ixlans0ix`, `-s0ixlanulp`), audio (`-s0ixhdapm`), a card reader, the ISH; BIOS sleep mode not Modern Standby |
| SLP_S0 but no S0i3.0 | the ISH (`-s0ixishpm`, and sleep only once it's ready), audio power gating (`s0ixhdapg=0`) |
| Sleep hangs, or wakes to a dark screen | [LIMITATIONS](docs/LIMITATIONS.md) and [TESTING → Troubleshooting](docs/TESTING.md#troubleshooting) |

If nothing fits and Linux runs on the machine, compare its PMC requirement
table with the macOS halt snapshot ([FINDINGS §17](docs/FINDINGS.md)).

## Testing wanted

Most useful: **other laptops** with an Intel CPU whose S3 sleep doesn't work
on macOS, and long sleeps. (AMD cannot work: XNU's Deep Idle halt needs Intel
CPU power management.)

1. Install as above, sleep for 30+ minutes, wake.
2. Make a report: the app's **Report for GitHub**, or
   `sudo bash macos/wake-report.sh`. `sudo bash macos/s0ix-test.sh quick` shows
   the last sleep at a glance, `… night` the last long sleep's drain;
   `sudo bash macos/sleep-loop.sh 60 10 60` runs 10 timed sleeps.
3. Open an issue with the report, the laptop model, CPU and macOS version.
   [docs/TESTING.md](docs/TESTING.md) has the checklist.

## How it works

**New here? Read [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md)**: one page with
a sleep/wake sequence diagram.

| Piece | Role |
|---|---|
| `acpi/SSDT-DEEPIDLE` | Defines `\_SB.LPS0` and `\_GPE.LXEN` (Darwin only). AppleACPIPlatform then publishes `IOPMDeepIdleSupported`, and macOS sleeps with type 7 (Deep Idle, XNU `acpi_idle_kernel()`) instead of ACPI S3 |
| `acpi/SSDT-PEPFWD` | Only if the kext doesn't load at boot: firmware whose LPS0 device (`\_SB.PEPD`) reports `_STA` = 0 outside Windows publishes no `PNP0D80` device for the kext to match. Adds `\_SB.PEPX` (`PNP0D80`, Darwin only, only while PEPD is hidden) forwarding `_DSM` to PEPD. Use with SSDT-DEEPIDLE (from ann0see, [#9](https://github.com/labrouss/S0ixStandby/issues/9)) |
| `acpi/SSDT-LID-PRW0` | Experimental, per machine: for a lid device whose `_PRW` macOS doesn't arm for Deep Idle, adds a `PRW0` on the EC's GPE, which AppleACPIPlatform arms for S0 wake (no `_PRW` rename). Lid wake on a ThinkPad L13 Yoga Gen 4; EC events can then wake it too (from ann0see, [#9](https://github.com/labrouss/S0ixStandby/issues/9)) |
| `acpi/SSDT-LIDWAKE` | Experimental, per machine: gives the lid device a `_PRW` on the EC's GPE so opening the lid wakes from Deep Idle. **Not for the HP 840 G8** (lid/EC dark wakes lead to the `GFX0()` hang, on AC and battery); for machines whose graphics driver survives dark-wake re-sleeps |
| `acpi/SSDT-PBTN-PRW0` | Optional, firmware-specific: power-button wake through the EC's GPE for an ACPI control-method button (`PNP0C0C`) whose `_PRW` macOS doesn't arm for Deep Idle. Tested on the Dell Latitude 3420 (agostino64). See [Power-button wake](docs/PBTN-PRW0.md) for applicability, adaptation and testing |
| `acpi/SSDT-BATFULL` | Optional, per machine: reports the battery as full when the EC stops charging just short of full on AC, which otherwise makes macOS dark-wake every ~5 min ([BATTERY-FULL](docs/BATTERY-FULL.md)). Needs a `_BST` → `XBST` rename (`tools/find-bst.py`) |
| `DeepIdleInputWake.kext` | Optional Lilu companion plugin (agostino64, based on rodgod-rr's Dell G15 work): wake from Deep Idle with the internal **PS/2 keyboard** (VoodooPS2) or an **I2C-HID trackpad** (VoodooI2C), which signal through IOAPIC interrupts that macOS masks for the halt; from 1.1 the first key or click wakes fully instead of to a dark wake (agostino64, #21). Separate kext; S0ixStandby itself stays plain IOKit. See [DeepIdleInputWake](DeepIdleInputWake/README.md) |
| `S0ixStandby.kext` | Plain IOKit (no Lilu). Matches `PNP0D80`; calls the LPS0 `_DSM` (Intel / Microsoft / AMD) display-off + entry before the CPUs halt and exit + display-on after wake; resets an Intel Gen11/12 iGPU at wake if it kept its state; measures every sleep (SLP_S0 counter from ACPI LPIT, C-state MSRs, PCH power gating) |

## Build

Done by GitHub Actions (artifacts on every push, releases on `v*` tags).
Locally on macOS with Xcode:
```bash
git clone --depth 1 https://github.com/acidanthera/MacKernelSDK
make          # build/Release/S0ixStandby.kext
make DEBUG=1  # build/Debug/S0ixStandby.kext
```

## Why

- S3 resume hangs in HP's firmware, on Linux as well as macOS. The usual
  macOS workaround turns sleep into a clean power-off.
- The same laptop does **perfect Modern Standby on Linux: 0.76 W, 98 % of
  the time in S0ix, clean wake** (see [docs/FINDINGS.md](docs/FINDINGS.md)).
- macOS on Intel does have an S0 sleep path ("Deep Idle", `acpi_idle_kernel`).
  It needs an ACPI opt-in, plus the LPS0 `_DSM` calls PC firmware expects.

## Documents

| File | Contents |
|---|---|
| [docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md) | **Start here:** what the SSDT and the kext do, sleep/wake sequence, reports |
| [docs/SETUP.md](docs/SETUP.md) | CPUID spoof, recommended setups (Tiger Lake; Alder / Raptor Lake), wake sources |
| [docs/BOOT-ARGS.md](docs/BOOT-ARGS.md) | Every boot-arg |
| [docs/PLATFORMS.md](docs/PLATFORMS.md) | Reports per machine |
| [docs/STATUS.md](docs/STATUS.md) | Status and roadmap: results, what's waiting on tests, what's next |
| [docs/LIMITATIONS.md](docs/LIMITATIONS.md) | Known limitations and what to do about them |
| [docs/APP.md](docs/APP.md) | The menu bar app, with screenshots |
| [app/README.md](app/README.md) | The app: what each pane shows, install, build |
| [docs/FINDINGS.md](docs/FINDINGS.md) | Everything measured so far (S3 failure, Linux S0ix, Deep Idle, blockers, the WhateverXe wake fix §9, real SLP_S0 §14, S0i3.0 §15, itlwm and CNVi §16, the BIOS requirement table §17) |
| [docs/TESTING.md](docs/TESTING.md) | Test procedures, troubleshooting, wake failure protocol, results log |
| [docs/DESIGN.md](docs/DESIGN.md) | Architecture, hook point, the meter, open questions |
| [docs/PLAN.md](docs/PLAN.md) | Phases with go/no-go criteria |
| [docs/RESEARCH-2A.md](docs/RESEARCH-2A.md) | XNU sleep internals, Deep Idle |
| [docs/HIBERNATION-FALLBACK.md](docs/HIBERNATION-FALLBACK.md) | Parallel track: hibernate-to-disk as a fallback |
| [docs/UPSTREAM-WHATEVERXE.md](docs/UPSTREAM-WHATEVERXE.md) | Report for WhateverXe: why acceleration failed after Deep Idle |
| [CHANGELOG.md](CHANGELOG.md) | Versions |
| `app/` | The menu bar app (SwiftUI) and its build / package script |
| `linux/` | `s2idle-test.sh`, `capture-baseline.sh` (reference measurements under Linux) |
| `S0ixStandby/` | Kext source |
| `DeepIdleInputWake/` | Optional Lilu plugin for keyboard / trackpad wake (own README) |
| `tools/` | `privacy-scan.sh` (CI), `redact.sh` (used by the capture scripts), `find-bst.py` (OpenCore `_BST` rename for SSDT-BATFULL), `pmtel.c` (IOReport counter reader, used by `pmc-sleep-diff.sh`) |
| `macos/` | `s0ix-status.sh`, `wake-report.sh`, `lpm-status.sh`, `sleep-power-test.sh`, `check-deepidle.sh`, `pmc-dump.sh`, `pmc-sleep-diff.sh` (PMC counters across one sleep), `sleep-loop.sh` (repeated RTC sleeps with a log per round), `s0ix-test.sh` (the usual checks: quick, sleep, batt, night, pci, gpu, stall, wifi), `wex-csb-failure.sh` (WhateverXe first-hang CSB record, redacted; run before rebooting), `wake-ssdt-gen.sh` (lid / power-button wake: says whether a table is needed and writes SSDT-LID-PRW0, SSDT-LIDWAKE or SSDT-PBTN-PRW0 with this machine's path and EC GPE; validated on an HP 840 G8 and a ThinkPad L13 Yoga Gen 4), `s0ix-suggest.sh` (next steps from what the kext measured: CPUID spoof, display wells, each PCH block still on at the halt, wake hints; also the last section of `s0ix-status.sh`) |
| `acpi/` | `SSDT-DEEPIDLE`, and the optional `SSDT-PEPFWD` (hidden `PNP0D80`), `SSDT-LID-PRW0`, `SSDT-LIDWAKE`, `SSDT-PBTN-PRW0` ([PBTN-PRW0](docs/PBTN-PRW0.md)), `SSDT-BATFULL` ([BATTERY-FULL](docs/BATTERY-FULL.md)) |

## Related

- [WhateverXe](https://github.com/b00t0x/WhateverXe): Intel Xe graphics for
  macOS (acceleration across sleep: the retained-CSB fix in
  [#203](https://github.com/b00t0x/WhateverXe/issues/203), or S0ixStandby's GPU reset with older builds).
- Reference implementations: Linux `drivers/acpi/x86/s2idle.c`,
  `drivers/platform/x86/intel/pmc/`, `drivers/gpu/drm/i915/gt/intel_reset.c`.

## Licence

BSD-3-Clause ([LICENSE](LICENSE)). Code derived from Linux would be
GPL-2.0 and must stay out: Linux is used only as documentation of the
hardware behaviour, and the Intel/Microsoft/AMD and ACPI specs as the
source.

## Privacy

Collected data never goes into this repository.

- `.gitignore` excludes baseline archives, reports, panic files, selftest
  logs, `config.plist` and `EFI/`.
- The capture and report scripts run `tools/redact.sh` on their output:
  MAC/IP addresses, e-mails, serial numbers, hardware UUIDs, SMBIOS
  serial/MLB/ROM, user paths and prompts. The ACPI dump always skips MSDM
  (Windows product key).
- `tools/privacy-scan.sh` fails on personal identifiers or forbidden files.
  CI runs it on every push and pull request; run it locally before committing.
- Docs record measurements, not identities: no hostnames, IPs, serials or
  paths.
- Commit with your GitHub `…@users.noreply.github.com` address (GitHub →
  Settings → Emails → "Keep my email addresses private").

## Moved sections

Older links to these README sections now land here:

### CPUID spoof and Deep Idle
→ [SETUP](docs/SETUP.md#cpuid-spoof-and-deep-idle)

### Waking from Deep Idle: power button, lid, keyboard
→ [SETUP](docs/SETUP.md#waking-from-deep-idle-power-button-lid-keyboard)

### Recommended setup (Tiger Lake + WhateverXe)
→ [SETUP](docs/SETUP.md#recommended-setup-tiger-lake--whateverxe)

### Recommended setup (Alder / Raptor Lake + WhateverXe)
→ [SETUP](docs/SETUP.md#recommended-setup-alder--raptor-lake--whateverxe)

### Platform support
→ [PLATFORMS](docs/PLATFORMS.md)

### Boot-args (all optional)
→ [BOOT-ARGS](docs/BOOT-ARGS.md)

### Known limitations
→ [LIMITATIONS](docs/LIMITATIONS.md)
