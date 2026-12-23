# Changelog

## 0.10.22 (unreleased)

- `Total residency us` is published as 0 from the start. It appeared only
  after the first wake, so the app had no "before" value at the first sleep
  after a boot and recorded no SLP_S0 for it.

## 0.10.21 (2026-12-22)

- `-s0ixpcidump` no longer reads PCI functions behind a PCIe link at the
  sleep action (#14). On the ThinkPad E16 Gen 3 those reads were what held
  the package at PC3 (`s0ixpcidumpmask=1`: PC3 99 %, SLP_S0 0.013 s, 3.07 W;
  `=2`: PC10 80 %, SLP_S0 193 s, 1.39 W; without the flag PC10 99 %, 1.62 W).
  Bus-0 functions are still read; the others appear in `PCIe link PM at
  sleep` as "not read at sleep". `s0ixpcidumpmask` bit 8 (e.g. 15) reads
  them as before.

## 0.10.20 (2026-12-22)

- s0ix-status: the property list now includes `PME status at wake`,
  `SATA …` (link PM, Slumber, D3, DevSleep exit) and `TPM CRB`; they were
  published but filtered out.
- docs: L13 Yoga Gen 4 (RPL-U) reaches S0i3.0 (#9): `-s0ixd3
  s0ixd3skip=a76d -s0ixishpm s0ixishdelay=240`, first sleep after the ISH is
  ready: 3 of 3 clean, S0i3.0 231 s of 4 min, `PME status at wake` none.
- docs: `PME status at wake` checked on the EliteBook 840 G8: "none of 17
  bus-0 functions" after an RTC wake, as expected.

## 0.10.19 (2026-12-22)

- New read-only property `PME status at wake` (#9): which bus-0 PCI
  functions have PME_Status (PMCSR bit 15) set first thing at the wake
  action, sampled before any driver clears it, with PMCSR at sleep for
  comparison. On Intel PCHs GPE 0x6d is the PME line shared by xHCI, xDCI,
  HDA, ISH and others; macOS names the wake after the device whose `_PRW`
  lists it ("XDCI"), so the name doesn't show the source. Bus 0 only.
- `CMOS bytes reading 0x00`: each byte read three times into a table first
  (majority), then listed as ranges, so concurrent CMOS access at boot no
  longer splits the ranges.
- docs: L13 Yoga Gen 4 (RPL-U): `-s0ixd3 s0ixd3skip=a76d,51fc` (#9);
  BOOT-ARGS: `-s0ixishpm` keeps the ISH out of `-s0ixd3` by itself.

## 0.10.18 (2026-12-22)

- Sleep trace (s0ixtrace): the boot-time CMOS write check retries up to 3
  times. One 840 G8 boot reported "write check FAILED (read 0x00)" although
  the trace worked afterwards: the 0x72/0x73 pair has no lock shared with
  AppleRTC or SMM. A retry that succeeds is reported as such. The
  "CMOS bytes reading 0x00" scan reads each byte twice.

## 0.10.17 (2026-12-22)

- s0ix-suggest: no longer suggests -s0ixpcidump when it is already set; with
  it set and PC10 low, suggests a sleep without it first (#14).
- s0ix-suggest: a sleep under a minute (TSC) gets a "too short to compare"
  hint instead of the PC10 hints (and no "PCH blocks" hint).
- docs: `-s0ixpcidump` doesn't change the result on the EliteBook 840 G8
  (Tiger Lake): PC10 99 %, SLP_S0 99.2 %, S0i3.0 230 s of a 4 min sleep.

## 0.10.16 (2026-12-22)

- `-s0ixsatadevslp` (experimental, #30): the G83/HS link stays in Slumber
  through a 13 min sleep although aggressive DevSleep is armed (DITO 10 s).
  After the Slumber step the port is asked for DevSleep by software
  (PxCMD.ICC 8) when CAP2.SDS and PxDEVSLP.DSP are set; first thing at wake
  it goes back to Active, waiting up to 500 ms for the link. New properties:
  DevSleep result in `SATA Slumber`, `SATA DevSleep exit`. Implies
  `-s0ixsataslumber`.
- `-s0ixsatad3` (experimental, #30): AHCI controller in D3hot last at the
  Deep Idle sleep action, D0 first thing at wake before any read; only when
  PMCSR No_Soft_Reset is 1. macOS already turns the controller's decoding
  off for the sleep but leaves it in D0 (SATA_D3 0). `SATA D3` property.
- s0ix-suggest: Slumber at the halt suggests -s0ixsatadevslp, then
  -s0ixsatad3.

## 0.10.15 (2026-12-22)

- `-s0ixpcidump` can change the result (#14): on the ThinkPad E16 Gen 3 the
  package stayed at PC3 99 % with it and reached PC10 99 % with SLP_S0 at
  239.5 s of a 4 min sleep without it (package 3.24 W vs 1.62 W). New
  `s0ixpcidumpmask=N` selects which of its parts run around the sleep, to
  find the one responsible: 1 config-space reads at the sleep action, 2 PMC
  LTR at the halt, 4 SATA/AHCI reads (default 7). BOOT-ARGS warns about it.
- docs: PR #33's hibernation fix confirmed on hardware (E16: `Last cycle
  resumed from hibernation` Yes, substates absent, residency 0, total not
  inflated). The E16 reaches PC10 and SLP_S0 on plain upstream.

## 0.10.14 (2026-12-20)

- `SATA link PM`, early-wake snapshot (#30): on the G83/HS the AHCI
  controller reads D0 at the wake action but with its PCI Command register at
  0 (memory decoding off), so the port registers couldn't be read. If BAR5
  still holds the saved address, memory decoding is now turned on for these
  reads only and the Command register put back exactly as it was, before any
  driver runs. If BAR5 was reset too, nothing is read and the entry says the
  config space was lost across the sleep. BAR5 is shown in the entry.

## 0.10.13 (2026-12-20)

- `-s0ixrtsxpm` covers the Realtek **RTS524A** (10ec:524a) and **RTS525A**
  (10ec:525a) as well (PR #32 by amirrhamzh): the same `HAIMR` power-down as
  Linux `rts52xa_force_power_down()`, with the 525A's registers in BAR1.
  Dell Latitude 7420 (TGL-LP, RTS525A): SPB cleared at the halt, SLP_S0
  99.91 % of a 5 min battery sleep, and 98.1 % with S0i3.0 97 % with
  `-s0ixishpm` added. The RTS524A is included from the Linux code and not
  hardware-tested. `AUTOLOAD_CFG1` now clears the full `CD_RESUME_EN_MASK`
  (0xF0) as Linux does. Properties `RTS524A PM` / `RTS525A PM`. On merge: no
  BAR fallback on the 525A.

- docs: PLATFORMS row for the Dynabook G83/HS with NVMe (#24): SLP_S0 99.77 %
  over a 12 h overnight battery sleep, with the boot-args and the owner's EFI.

## 0.10.12 (2026-12-20)

- `Last LPM substates` after a hibernation resume (PR #33 by YangZhou91): the
  S0i2.0 / S0i3.0 counters also restart in S4, so the unsigned difference
  wrapped to a huge value (e.g. 120,261 s of S0i2.0). On a cycle that resumed
  from hibernation the property is now removed, so neither a wrong value nor
  the previous sleep's is shown; a normal 32-bit wrap in Deep Idle is still
  handled. HOW-IT-WORKS updated.

## 0.10.11 (2026-12-19)

- EC filter (`-s0ixecfilter`, PR #31 by lppsuixn, #24): pending EC queries
  are now read and replayed after wake also when the wake isn't an EC event
  (power button / RTC, another GPE) or macOS left the EC GPE disabled during
  Deep Idle. Before, the filter exited before reading `QR_EC`, so such
  queries were never executed: on the Dynabook G83/HS a lid-open `_Q38` was
  lost, `\_SB.LID` stayed closed and the backlight stayed off. Up to 32
  queries within the previous 8-transaction delay budget; if a drain can't
  finish, filtering stops (exit `EC pending`). Multi-query logging fixed,
  setup fails cleanly if the replay thread call can't be allocated, new
  `EC replay result` property, failed `_Qxx` evaluations logged.
- `tests/ec_replay.py`: host unit tests for the EC filter loop (20 cases),
  run in CI.

## 0.10.10 (2026-12-19)

- Residency after a hibernation resume (#14): the PMC counter restarts in
  S4, so across a resume from hibernation `wake - sleep` wrapped to a huge
  value (~513,000 s on the E16). The residency is now counted only for Deep
  Idle cycles, and a cycle that resumed from hibernation (`IOHibernateState`
  2, or sleep types 3-6) reports 0 and isn't added to the total. New
  `Last cycle resumed from hibernation` property.
- docs: FINDINGS §16 confirmed on Raptor Lake-H (ThinkPad E16 Gen 3, #14):
  ForbiddenItlwm 0.5.3 kept the CNVi firmware live (SLP_S0 0), 0.7.0-beta.4
  stops it, SLP_S0 99.6 % over 3 h; PLATFORMS E16 row updated (I219 driver
  path works from 0.9.1, ~0.95 W asleep).

## 0.10.9 (2026-12-17)

- `SATA link PM` (#30): the early-wake entry also shows the AHCI controller's
  PCI Command register (memory decoding on/off) and the raw `CAP` read, and
  says why the port registers are missing when they are: memory decoding
  off, or the AHCI registers reading all-ones with decoding on. When the read
  works, it adds raw `GHC` and each port's `PxSSTS`, `PxCMD`, `PxDEVSLP`. On
  the G83/HS 0.10.8 showed D0 at early wake but no port snapshot.

## 0.10.8 (2026-12-16)

- Cannon Point blocker maps (Comet Lake-U, Comet Lake-H/S, Cannon Lake):
  `NPK_VNN` and `Fuse` are listed as non-blocking, so they no longer appear
  among the likely SLP_S0 blockers. A Comet Lake-U machine reaches SLP_S0
  ~99 % with both still On at the halt (Trace Hub disabled), #22.

## 0.10.7 (2026-12-16)

- `SATA link PM` (#30): a fourth snapshot, **at the wake action before
  anything else runs** (before ASP is restored and before storage I/O), with
  the AHCI controller's PCI power state, to show whether the link reached
  DevSleep during the sleep (the halt snapshot is taken on entry, too early
  for the DevSleep timeout).
- `SATA link PM`: the DevSleep idle timeout is shown as DITO × (DM + 1), the
  effective value (AHCI 1.3.1 §3.3.17); it showed the base DITO only (625 ms
  where the effective timeout is 10 s on the G83/HS).

## 0.10.6 (2026-12-16)

- `-s0ixsataslumber` (#30): on the G83/HS the link woke from Partial to
  Active but the Slumber request wasn't taken, and the link then stayed
  **Active** through the halt (an idle link only re-enters a low-power state
  after a command completes). Now, if Slumber isn't taken, the link is asked
  back into Partial. The waits are 50 ms, and `SATA Slumber` records PxCMD
  (ICC), PxCI, PxSACT, PxTFD, PxSERR and PxIS just before the Slumber request
  and at the end of the wait.

## 0.10.5 (2026-12-15)

- `-s0ixd3`: functions go to D3hot with wake disabled, as Linux does for a
  function without a driver: PME_En cleared and a pending PME_Status cleared.
  Left enabled, a function's PME raises the PCH's shared PME GPE right after
  sleep entry; on the ThinkPad L13 Yoga Gen 4 every sleep ended in an `XDCI`
  dark wake within seconds (#9).
- `s0ixd3skip=LIST` (#9): functions `-s0ixd3` leaves in D0, by device ID or
  bus-0 slot (`s0ixd3skip=a76d,12.0`). On the ThinkPad L13 Yoga Gen 4,
  `-s0ixd3` made every sleep end in an `XDCI` dark wake within seconds; this
  lets the cause be narrowed down one function at a time. Skipped functions
  appear in `D3 devices`.
- `-s0ixtpmidle`: when the TPM2 table has no control area, `TPM CRB` names
  the start method and says there is no CRB to release (PTT off or a discrete
  TPM) instead of "control area 0x0 not usable".

## 0.10.4 (2026-12-14)

- `-s0ixsataslumber` (#30): a port counts as linked when DET is 3 **or** the
  link reports a power state (IPM Active / Partial / Slumber / DevSleep). The
  Tiger Lake AHCI controller (8086:a0d3) reads DET 1 while the link is in
  Partial (`SSTS 0x231`), so 0.10.3 skipped the only port with the boot drive
  and reported "no port with a link". `SATA Slumber` now lists every
  implemented port with its raw `PxSSTS` and `PxCMD` (and ST), skipped or not.
- docs: `-s0ixtpmidle` confirmed on hardware with PTT enabled (Comet Lake-U,
  #22): locality released (0x83 -> 0x81), CSME domains gated, SLP_S0 ~89 %
  of a 218 s battery sleep (FINDINGS §18, BOOT-ARGS).

## 0.10.3 (2026-12-14)

- `-s0ixsataslumber` (experimental, #30): SATA link to Slumber for the Deep
  Idle halt. With ALPE set and ASP clear the HBA's aggressive link PM stops at
  Partial, and with `CAP2.DESO` DevSleep is entered from Slumber only, so a
  SATA boot drive kept SATA powered (Dynabook G83/HS: Partial at the halt,
  DSP 1, ADSE 1, SLP_S0 0). At the sleep action each port with a device gets
  ASP and its idle link goes Active -> Slumber; ASP is restored at wake. New
  `SATA Slumber` property. `s0ix-suggest.sh` suggests it when the port stayed
  in Partial at the halt with DevSleep wired.

## 0.10.2 (2026-12-13)

- App: **Open at login** (macOS 13+ login item), turned on at the first launch
  of this version; the switch is in Setup check, with the login item's state
  and a button to System Settings → Login Items. The GPU restart watch and the
  History record only work while the app runs: after a reboot without it, a
  restart loop right after login (2026-12-13, ~20 restarts) went unsaved.

## 0.10.1 (2026-12-13)

- I219 S0ix exit, driver path (#30): the MAC side (dynamic and mPHY power
  gating off, K1 off undone, clocks) now runs before the PHY writes, as in
  Linux `e1000e_s0ix_exit_flow`; with the MAC's power gating still on the PHY
  may not answer (Dynabook G83/HS: "S0ix exit: PHY write failed" at every
  wake). A failed exit now names the register and shows MDIC, CTRL_EXT, FWSM.
- `-s0ixpcidump`: new `SATA link PM` property, read-only, for the PCH AHCI
  controller: CAP / CAP2 (DevSleep supported, aggressive DevSleep), and per
  port the link power state (Partial, Slumber, DevSleep) at the sleep action,
  at the halt and awake, with PxCMD ALPE/ASP, PxSCTL and PxDEVSLP (#30). New
  file `S0ixSata.cpp`. `s0ix-suggest.sh` uses it for the SATA hint.

- docs: PLATFORMS row for the Lenovo ThinkBook 14 G6 (RPL-H, #28) with the
  boot-args, the sequence that reached SLP_S0 99.4 % / S0i3.0 97 % and a link
  to the owner's EFI; FINDINGS §19 gets the 11 h battery figure (~73 mAh).

## 0.10.0 (2026-12-12)

- `-s0ixtpmidle` (experimental, #22): for a firmware TPM (Intel PTT), which
  runs on the CSME. Once at start, the TPM is put in idle (`CTRL_REQ` goIdle)
  and its locality relinquished (`LOC_CTRL`), as Linux `tpm_crb` does, at the
  CRB from the ACPI TPM2 table. No command, key or PCR is touched, and the
  CRB isn't accessed again. New `TPM CRB` property: the TPM2 table always
  (no CRB access without the flag), and with the flag `LOC_STATE` /
  `CTRL_STS` before and after. New file `S0ixTpm.cpp`.
- `s0ix-suggest.sh` (and the app's What to try next): with CSE still on at
  the halt, suggests disabling PTT in the BIOS on macOS-only machines, or
  `-s0ixtpmidle`.
- docs: FINDINGS §18 (firmware TPM keeps the CSME up; Xiaoxin Pro 13 2019,
  SLP_S0 98.7 % with PTT disabled, #22) and §19 (driverless CPU-side
  functions hold Raptor Lake-H at PC2; ThinkBook 14 G6, `-s0ixd3`, then the
  I219 flow and HDA: SLP_S0 99.4 %, S0i3.0 97 %, #28). SETUP: `-s0ixd3` and
  the firmware TPM in the Alder / Raptor Lake setup. BOOT-ARGS: `-s0ixtpmidle`.

## 0.9.5 (2026-12-12)

- `wex-csb-failure.sh` (and so the app's GPU restart watch): the HWSP CSB
  entries are shown in full, as status and context ID. They are hardware
  status, never addresses, and the all-ones value of an invalidated entry was
  being masked as a kernel pointer, so every entry read `<kptr>`. The entry at
  the HWSP tail is marked. Kernel address masking now only matches
  `0xffffff...` values other than all-ones. WhateverXe's `TGLHangPreStop0` and
  `TGLSubmitHistory0` are dumped as qwords (size, first two qwords, kernel
  addresses masked) for the WhateverXe developers (#203): the first 1024
  qwords by default, all of them with `WEX_QWORDS=all`. The app's GPU
  restart watch saves them in full.

## 0.9.4 (2026-12-11)

- `s0ix-suggest.sh` (and the app's What to try next): with the package below
  PC10, suggests `-s0ixd3` when it isn't set. Devices without a driver on the
  CPU side (IPU, GNA, DPTF, VMD, Type-C xHCI / TBT DMA) can hold the package at
  PC2/PC3 without showing in the PCH blocker list, and the PCH hints that
  mentioned `-s0ixd3` are held back until PC10 (#28).

## 0.9.3 (2026-12-11)

- App, Last sleep: a Battery panel for sleeps on battery: before -> after
  (e.g. 90.4 % -> 86.4 %) on a 0-100 % gauge with what is left and what the
  sleep used, the length, and the drain in %/h (sleeps of 1 h or more). From
  the battery's raw capacity, not macOS's rounded percentage.
- docs/APP.md: the Battery panel, and why its drain differs from
  `s0ix-test.sh night` (raw capacity vs the whole-number `Charge:` in the
  pmset log).

## 0.9.2 (2026-12-11)

- App: the menu bar dropdown fits its content (lines that wrap were left out
  of its height, so the last item, Quit, went past the bottom); the since-boot
  line wraps instead of being cut off. History chart: battery and AC bars in
  distinct colors (they were two near-identical blues in dark mode), and a
  clearer S0i2.0 shade in the substate bar.
- docs/APP.md: the app with screenshots, linked from the README.

## 0.9.1 (2026-12-10)

- `-s0ixlpssd3` (opt-in, keenerdavid18, PR #27, #7): Intel LPSS functions
  (I2C, UART, SPI on 00:15.x / 00:19.x / 00:1e.x) left in D0 by their driver
  go to D3hot for the Deep Idle halt, with the config header and the LPSS
  private registers (BAR0 + 0x200) saved and restored at wake, for
  `LPSS_PG_STS`. New `LPSS PCI PM` / `LPSS PCI power state` properties.
  ThinkPad E16 Gen 3 (VoodooI2C touchpad): `LPSS_PG_STS` and `IS_D3_STS` met
  at the halt, touchpad fine after every wake. On merge: room for all 12
  possible functions, maps released at stop.
- I219 S0ix flow (`-s0ixlans0ix`, driver path, #14): the PHY's SMBus force
  (`CV_SMB_CTRL`) moves its management interface to SMBus at once, so the
  MDIC write that sets it may not complete. As in Linux, its status is now
  ignored, `CTRL_EXT.FORCE_SMBUS` follows right after, and a read back on the
  new path decides. Before, the missing completion counted as a failure, the
  MAC was never forced, and the PHY looked gone (rollback failed too). The
  rollback and the exit flow restore in reverse entry order and switch the
  MAC together with the PHY's force bit (the exit used to unforce the PHY
  before the CGFREG / PM_CTRL writes).
- `s0ix-suggest.sh`: with LPSS blocking and VoodooI2C loaded, suggests
  `-s0ixlpssd3`.
- docs: the ThinkPad E16 Gen 3 is Raptor Lake-H (Core 7 240H, 8086:A7AB,
  ADP PCH), not Alder Lake-P.

## 0.9.0 (2026-12-10)

- `-s0ixecfilter` / `s0ixecignore=<list>` (opt-in, keenerdavid18, #7): EC
  event filter inside Deep Idle. When only the EC GPE ended the halt and every
  EC query on it is on the list (battery, AC, thermal ...), the active action
  goes straight back to MWAIT C10 instead of a DarkWake; consumed `_Qxx` run
  once after the real wake. New `EC filter`, `EC filter log`, `EC filter
  totals` properties. EOI-only gate and MWAIT wait after vikenzo196's
  S0ixSleep. ThinkPad E16 overnight: ~120 battery events an hour consumed, no
  EC DarkWakes, lid open still wakes.
  Made generic when merging: the EC command / data ports come from the
  ECDT (else 0x66 / 0x62), the SCI's I/O APIC input from FADT `SCI_INT`
  (else 9, and only if I/O APIC 0 has that input), and with EOI broadcast
  suppressed (SVR bit 12) a directed EOI goes to the I/O APIC too, so a
  consumed SCI can't block later ones. Docs: never list lid-open,
  power-button or critical-battery events.
- New `-s0ixlanphyreach` (experimental, with `-s0ixlans0ix`, I219 driver
  path; #14, #7): when the PHY doesn't answer at the sleep action (MDIC
  ready + error on the first access), make it reachable as e1000e does at
  probe: MAC forced to SMBus, then a LANPHYPC toggle unless the ME blocks
  PHY resets, then SMBus unforced in PHY and MAC without ME firmware.
  `LAN PCI power state` reports how it was reached or why not;
  `s0ix-suggest.sh` suggests the flag when the entry was skipped this way.
  keenerdavid18 traced the cause on an I219-V (E16): the firmware leaves the
  PHY unreachable even with no driver loaded.
- `wex-csb-failure.sh` (and so the app's GPU restart watch) also reports
  whether WhateverXe's `TGLHangPreStop0` and `TGLSubmitHistory0` are present
  (WhateverXe #203).
- docs/PLATFORMS and STATUS: ThinkPad E16 Gen 3 (NootedGreen): PC10 99 %,
  1.70 W, SLP_S0 left only on the I219 (#7, #14).

## 0.8.3 (2026-12-10)

App:
- **Refresh after a long sleep** (HP 840 G8: no update after an overnight
  sleep): App Nap off for the app (`NSAppSleepDisabled`); a refresh that
  never came back no longer blocks later ones (restarted after 3 min); two
  refreshes after each wake (8 s and 60 s); opening the menu or the window
  refreshes data older than 30 s.
- **History backfill** from `pmset -g log`: user sleeps of the last two
  weeks that the app didn't see (it wasn't running, or was restarted before
  the record was written) are added with length, AC / battery, dark wakes
  and wake source; SLP_S0 and substates only for sleeps the app saw. A sleep
  the app records replaces its log entry.
- **GPU restart watch:** a `.gpuRestart` report from this boot shows a
  banner in the menu and the window ("don't sleep the machine; reboot when
  convenient") and a warning icon in the menu bar, and the app saves
  WhateverXe's first-hang record at once with `wex-csb-failure.sh` (no root,
  kernel addresses masked) to
  `~/Library/Application Support/S0ixStandby/gpu-hang-<time>.txt`, before a
  reboot loses it (WhateverXe #203). Once per hang.
- App Nap kept off while a sleep is being recorded; each step logged
  (`log show --predicate 'subsystem == "com.labrouss.S0ixStandbyApp"'`).

`s0ix-suggest.sh` (and the app), from the first Comet Lake report (#22):
- HDA power domains still on with `s0ixhdapg=0` set: suggests trying
  without it (that argument turns power gating off).
- A PCIe group (SPA–SPF) names its root ports and what sits behind each
  (NVMe marked), or says macOS sees no root port of the group (a port the
  firmware enables for absent or unused hardware: check the BIOS).
- LPSS names the I2C / UART controllers still in D0 at the sleep and
  whether VoodooI2C is loaded.

## 0.8.2 (2026-12-09)

- App icon and menu bar glyphs: the app icon (laptop asleep under a
  crescent moon; `.icns` made in CI from `app/Resources/AppIcon-1024.png`),
  and the menu bar status as template glyphs: filled moon = SLP_S0, moon
  with dots = PC10 only, outline moon = no sleep yet (shallow keeps the
  warning triangle). The icon also heads the README.

- App: new **Details** pane with everything `s0ix-status.sh` shows,
  grouped the same way (sleep measurement, SLP_S0 blockers at the halt and
  live, wake, devices, GPU with WhateverXe's `TGLS0SleepHookRouted`, display
  power, PCIe link PM and PMC LTR, `_DSM` / CPU / HPET, sleep trace, recent
  log, and any new property under "Other"), with a filter. **Last sleep**
  gains a C-states panel (package PC2–PC10 and the boot core's CC6 / CC7).
- `s0ix-status.sh`: the kernel-log section matched WindowServer focus lines
  that carry the app's name (`S0ixStandby:0x0-…`); it now takes only the
  kext's own lines (`S0ixStandby: `, kernel process).

- README rewritten as a landing page (6,500 → 2,000 words): what works, a
  quick start (with the Ice Lake spoof step), **the app** (announced at the
  top), "When it doesn't sleep deep" (the usual causes in order), testing,
  how it works, documents. Nothing removed; the details moved to new docs:
  - `docs/SETUP.md`: CPUID spoof, recommended setups (Tiger Lake; Alder /
    Raptor Lake), waking (power button, lid, keyboard)
  - `docs/PLATFORMS.md`: the per-machine reports
  - `docs/BOOT-ARGS.md`: every boot-arg
  - `docs/LIMITATIONS.md`: known limitations
  - `docs/TESTING.md`: new Troubleshooting section (sleep hangs, logs)
- Old README anchors (CPUID spoof, recommended setups, platform support,
  boot-args, known limitations, waking) still resolve: a "Moved sections"
  list at the end points to the new places. Scripts and STATUS point to
  the new docs.

## 0.8.1 (2026-12-09)

App, from the first test on the HP 840 G8:
- **Last sleep** laid out as in the mockup: SLP_S0, PC10, CC7 and **dark
  wakes** tiles; a **Low-power substates** panel (S0i2.0 / S0i3.0 bar,
  display, GPU, Wi-Fi, audio, ISH, HPET, PCH blocks still on); **What to try
  next** next to it; **Recent sleeps** below.
- New **History**: the app records each sleep two minutes after the wake
  (`~/Library/Application Support/S0ixStandby/history.json`, last 500):
  start, length, AC or battery, dark wakes (pmset), SLP_S0 over the whole
  sleep (the kext's total residency before and after, so every Deep Idle
  stretch counts), deepest substate, wake source, and drain %/h for battery
  sleeps of an hour or more (battery read before the sleep and after the
  gauge has refreshed). Charts of SLP_S0 per sleep and drain; a table;
  "Clear history". Only sleeps taken while the app runs.
- When `s0ix-suggest.sh` fails, the app shows why instead of an empty list.

## 0.8.0 (2026-12-09)

- New **menu bar app** (`app/`, SwiftUI, macOS 13+): the last sleep at a
  glance (status icon; SLP_S0, PC10, CC7, S0i2.0 / S0i3.0, wake source,
  display, GPU, sleeps and dark wakes since boot), what to try next, a setup
  check (versions, Deep Idle, CPU model, blocker map, `_DSM`, LPIT, HPET,
  power button, Wi-Fi driver, boot-args this boot vs NVRAM) and a report for
  GitHub with UUIDs, kernel addresses, user and computer name and serials
  removed. Read-only, no root. Dark mode follows macOS. Refreshes every
  2 min and after each wake. The GitHub release check is opt-in.
- **Installer package** `S0ixStandby-<version>.pkg`: the app in
  `/Applications`, the scripts in `/Library/Application Support/S0ixStandby`.
  It doesn't install the kext or touch the EFI. Ad-hoc signed, not notarized.
- `s0ix-suggest.sh --json`: the app's rules engine (the app adds no rules of
  its own); every exit goes through one place, text output unchanged.
- CI: new `app` job (macos-15) builds the universal app, the zip and the
  package, checks the payload and that `--json` parses; the release waits
  for it and attaches both.

## 0.7.3 (2026-12-09)

- `s0ix-suggest.sh`:
  - Versions first: the loaded kext against these scripts (`VERSION`), and
    against the latest GitHub release (one request to api.github.com, 3 s
    timeout, skipped offline; `S0IX_NO_NET=1` turns it off). A `git
    describe` build counts as its base version.
  - ISH timing: if the last sleep started before `ISH PCI PM` was ready
    (from the kext's recent log), says so; on the HP 840 G8 a sleep at
    120 s with the ISH ready at 272 s had S0i3.0 0 s. The rest of the S0i3.0
    chase is skipped then.
  - CNVI with an AirportItlwm-type driver and `-s0ixwifipm` set now says
    Wi-Fi is already set up, instead of reading like a request to add it.
  - Last line: the S0ixStandby boot-args already set this boot.

## 0.7.2 (2026-12-09)

- `s0ix-suggest.sh`: macOS grep rejected an empty alternative in the filter
  for "Also listed" blocks (`grep: empty (sub)expression`); fixed.
- HP 840 G8, 0.6.29 + WhateverXe 0.8.7: 20.7 h clamshell on AC, 44 macOS
  maintenance dark wakes, all re-slept, no GPU restart, without
  `-s0ixacnortc` (README known limitations, STATUS).

## 0.7.1 (2026-12-09)

- `s0ix-suggest.sh`: compares NVRAM `boot-args` with the running boot
  (`kern.bootargs`) and reports a difference: a change made with
  `sudo nvram` that isn't active yet, or one OpenCore will replace at the
  next boot (NVRAM > Delete). Suggestions follow the running boot.
- New `docs/STATUS.md`: platforms and results, what is waiting on test
  results (per issue), and the roadmap (0.8.0: BIOS LPM requirement check
  in the kext). Linked from the README.

## 0.7.0 (2026-12-09)

- New `macos/s0ix-suggest.sh`, also the last section of `s0ix-status.sh`:
  next steps from what the kext measured, the boot-args, the loaded kexts
  and the PCI devices. CPUID spoof when the boot core stops at C6; display
  power wells when PC10 is low; Wi-Fi on itlwm (CNVi held, #19 / #9); each
  PCH block still on at the halt with what cleared it elsewhere (CNVI, GBE
  incl. `-s0ixlanulp` for ADP+, HDA, ISH incl. "still pending", PCIe groups
  SPA–SPF incl. RTS522A / GL9755 / `-s0ixd3` / `-s0ixl12`, XHCI, SATA, LPSS,
  SDX/EMMC); missing `LOW_POWER_S0_IDLE` (BIOS in S3 mode); HPET comparator;
  power button and lid wake. Flags already set aren't suggested; PCH blocks
  wait until PC10 is reached; with SLP_S0 reached only a missing S0i3.0 is
  chased. The lid NOTE moved here and tells "_PRW GPE not armed" from "no
  _PRW".
- SLP_S0 blocker report for Cannon and Comet Lake (`cpu-66`, `cpu-a5`,
  `cpu-a6`): Linux's Cannon Point map, 8 gating bytes at PWRMBASE+0x1D90
  (#22).
- `wake-ssdt-gen.sh`: the closing hint names `acpi-wake-gpe` for
  SSDT-LIDWAKE and `acpi-wake-s0-gpe` for the PRW0 tables.
- SSDT-LID-PRW0 needs no `-s0ixecwake`; AC and charging soaks show only RTC
  maintenance dark wakes (ann0see, #9). Generator validated on two machines.
  TESTING: the battery % on a wake line is cached from before the sleep, and
  the wake reason can say LID after any EC-GPE wake.

## 0.6.29 (2026-12-08)

- New `acpi/SSDT-LID-PRW0` (from ann0see, #9; the approach iqsanfm used on
  a Latitude 7430): a `PRW0` package on the lid device pointing at the EC's
  GPE, which AppleACPIPlatform arms for S0 wake. For a lid device with a
  `_PRW` macOS doesn't arm (ThinkPad L13 Yoga Gen 4: GPE 0x17), and unlike
  SSDT-LIDWAKE no `_PRW` rename. Lid wake from Deep Idle; a 35 min clamshell
  sleep on battery had no dark wakes (S0i2.0 99.2 %). AC soak pending.
  README wake table, file tables, platform row; PBTN-PRW0 coverage table.
- New `macos/wake-ssdt-gen.sh`: from S0ixStandby's properties, decides
  whether lid or power-button wake needs a table and writes it with this
  machine's ACPI path and EC GPE: SSDT-LID-PRW0 (lid `_PRW` not armed),
  SSDT-LIDWAKE (lid without `_PRW`) or SSDT-PBTN-PRW0 (control-method button
  not armed; after `-s0ixpwrbtnwake`). It says whether the last wake latched
  the EC GPE (the lid event really is an EC event), compiles with iasl if
  installed, and nothing is written where no table is needed.
- New properties `Lid device` and `Power button device`: the PNP0C0D /
  PNP0C0C device as an ACPI path, with its `_PRW` GPE and any `PRW0`.
  `s0ix-status.sh` shows them and notes when the lid's wake GPE isn't armed.

## 0.6.28 (2026-12-07)

- README: Latitude 5540 (#9, Emobility1040) reaches S0i2.0 with Wi-Fi on:
  ForbiddenItlwm 0.7.0-beta.3 instead of itlwm 2.3.0, connected before
  sleep, reconnecting after wake, display back.
- FINDINGS §16: the itlwm CNVi chain (`LPM_STATUS_3[8]` → `0[30]`) is
  confirmed on Raptor Lake-U, and an AirportItlwm-based driver clears it;
  §17 adds the Wi-Fi step.

## 0.6.27 (2026-12-07)

- README, ThinkPad L13 Yoga Gen 4 (#9, ann0see), corrected: the black
  internal panel after wake was not a missing modeset on Deep Idle wake.
  Its control-method power button (`PNP0C0C`) only latched `PWRBTN_STS`
  (`PM1_EN during halt 0x0420`); with `-s0ixpwrbtnwake` it gives a real
  `PWRBTN` wake, the panel relights natively, and S0i2.0 is 254 s of a 260 s
  sleep (97.8 %). USB / XDCI wakes can still leave the panel black until a
  modeset. The fan keeps running for a while after the halt is entered.
  Wi-Fi: ForbiddenItlwm, associated.
- README: `-s0ixpwrbtnwake` and the wake table now also cover a
  control-method power button whose press sets the fixed `PWRBTN_STS`
  (try it before SSDT-PBTN-PRW0).

## 0.6.26 (2026-12-07)

- New `acpi/SSDT-PEPFWD` (from ann0see, #9): for firmware whose LPS0 device
  `\_SB.PEPD` returns `_STA` 0 outside Windows, so no `PNP0D80` device is
  published and the kext never loads at boot (`kmutil load` by hand works).
  Adds `\_SB.PEPX` (`PNP0D80`, Darwin only, only while PEPD is hidden)
  forwarding `_DSM` to PEPD; a PEPD without `_STA` leaves it off. README
  install step and file tables.
- README: ThinkPad L13 Yoga Gen 4 (RPL-U) report: S0i2.0 with the Ice Lake
  spoof and WhateverXe #299; internal panel black after wake until a
  modeset. ADL/RPL setup: `-wex-s0-csb-resync` or #299's CSB wake ordering,
  not both (wake panic with an older local patch plus #299).

## 0.6.25 (2026-12-07)

- `-s0ixlanulp`: the entry note now says `ULP requested, not yet confirmed
  at 200 ms` instead of `ULP_CFG_DONE not set in 200 ms`; on the Latitude
  5540 the ME confirmed later and ULP was in effect.
- README: Latitude 5540 (RPL-U) reaches SLP_S0 / S0i2.0 (180 s of a 240 s
  test) with `-s0ixlans0ix -s0ixlanulp` and AppleSDXC (#9, Emobility1040);
  platform row, CPUID table and ADL/RPL recommended setup updated (I219 ULP
  flags, new card reader row: keep the reader's own driver where there is
  one).
- FINDINGS §17: finding the last SLP_S0 requirements from the BIOS LPM
  table (`PEPD.L0IX`): card reader (`SPC_PG`, Gen2 PLL, ModPHY) and I219
  ULP (`GBE_PG`).

## 0.6.24 (2026-12-06)

- New `-s0ixlanulp` (experimental, with `-s0ixlans0ix`; #9, Emobility1040):
  PHY ULP (ultra low power) for an ADP-or-newer I219 with valid ME firmware,
  as Linux `e1000_enable_ulp_lpt_lp()` does before the S0ix entry flow: at
  sleep `H2ME` ULP + enforce settings, then the DPG request; at wake, after
  the DPG exit, ULP cleared with enforce and `FWSM.ULP_CFG_DONE` waited for
  (up to 1 s) as in `e1000_disable_ulp_lpt_lp(force)`. Only the ME path; the
  driver (PHY over MDIC) path is not implemented and is reported as such.
  `LAN PCI power state` shows whether the ME confirmed ULP and how long the
  exit took. On a Latitude 5540 (RPL-U, I219-LM 0dc5) `GBE_PG` was the last
  S0i2.0 requirement missing besides one unnamed clock bit.

## 0.6.23 (2026-12-06)

- New `macos/wex-csb-failure.sh`: after a natural GPU hang on WhateverXe
  (TGL, `tgl-s0-csb` builds), before reboot, reports whether
  `TGLCSB12Live`, `TGLCSBFailure0`, `TGLHangPreStopReady` and
  `TGLHangBatchCaptureReady` are on the registry root and decodes the
  first-hang CSB record (schema 307) per engine: software head, error,
  lastRaw, native head, HWSP CSB entries and tail, and whether each copy
  is complete. Kernel addresses print as `<kptr>` (WhateverXe #203).

## 0.6.22 (2026-12-06)

- README: Huawei MateBook 16s 2023 (i9-13900H, RPL-H) report and CPUID
  table row: Ice Lake spoof, PC10 99 %, S0i3.0 ~98 % (#25, guojunwh).
- README: "Recommended setup (Alder / Raptor Lake + WhateverXe)": the two
  fixes RPL needs (Ice Lake spoof, display power wells released for sleep
  via WhateverXe #299 / `bmac/086-s0ix`), S0ixStandby flags, Wi-Fi driver,
  checks, and the results so far (#9, #23, #25, WhateverXe #286).

## 0.6.21 (2026-12-06)

- New `-s0ixrtsxpm` (experimental, with `-s0ixd3`; #23, coolchenK): for a
  driverless Realtek RTS522A card reader (`10ec:522a`), Linux's
  `rts522a_force_power_down` over BAR0 `HAIMR` (clock PM, no forced CLKREQ,
  D3 delink mode, wake PME off, all power down) before it goes to D3hot,
  at boot and after each wake. D3hot alone left its root port (`SPA`)
  powered and SLP_S0 at 0 at PC10 99 % on an LG gram Style 16 (RPL-P);
  with it SLP_S0 ~100 %, S0i3.0 97.7 %. `RTS522A PM` shows the registers
  before and after. Applied with memory space only (no bus mastering) for
  the register access.

## 0.6.20 (2026-12-06)

- README, CPUID spoof table: Raptor Lake-U (Dell Latitude 5540) with the
  Ice Lake spoof reaches CC7 99 % / PC10 99 %; with Comet Lake it stayed at
  CC6 / PC2 (#9, Emobility1040).
- README, Wi-Fi driver row: the AirportItlwm build used on Tahoe
  (laobamac/itlwm fork).

## 0.6.19 (2026-12-04)

- README: new "CPUID spoof and Deep Idle" section (the spoof's idle-state
  table decides how deep the core goes; TGL → Ice Lake verified, Coffee Lake
  caps the core at C6; ADL/RPL open). `s0ix-status.sh` notes when the boot
  core stayed in C6 (CC7 0 %) in the halt (#9).
- README brought up to date with 0.5.19–0.6.19: status, power (S0i3.0 97 %,
  0.62 %/h over 19.3 h), keyboard full wake, recommended setup on the 0.8.7
  #203 branch with the S0i3.0 flags, the awake GPU stall (CSB read pointer
  at 11) and "don't sleep on a hung GPU", platform reports #19 (itlwm) and
  #9 (RPL display wells / DMC, WhateverXe #286), test scripts, documents.

- `sleep-loop.sh`: refuses to start when a GPU restart report exists for this
  boot (a sleep on a hung GPU timed out on the IOGraphics gate and panicked);
  `FORCE=1` overrides. Notes when the ISH is not up yet (first rounds then
  show S0i2.0). Copies each new report to `~/gpu-reports` of the sudo user,
  since macOS keeps only a few `.gpuRestart` files.
- `s0ix-test.sh`: "new reports this boot" no longer lists a `.panic` (it is
  always from the previous boot, and `kern.boottime` moves with Deep Idle,
  so a panic minutes before the reboot looked newer than the boot); a panic
  within the hour before the boot is shown as "previous boot ended in a
  panic".

## 0.6.18 (2026-12-04)

- `-s0ixlans0ix` (#14): on the I219-V the PHY stopped answering right after
  the K1 writes (PM_CTRL, CGFREG); the SMB_CTRL write failed and so did the
  rollback (its first page select, MDIC `0x543f6040`), so the K1 changes
  stayed and the package stayed at PC8 although the entry was "skipped".
  Now all four PHY registers are read before anything is written, a failed
  write puts back the values read (newest first, three tries 10 ms apart)
  and the note says `PHY rolled back` or `PHY rollback FAILED`; the exit
  also writes back the driver's own values instead of Linux's fixed ones.
- `-s0ixlansmbfirst` (experiment, with `-s0ixlans0ix`): force SMBus (PHY,
  then MAC) before the K1 writes, to test whether the order is what loses
  the PHY.

## 0.6.17 (2026-12-03)

- `-s0ixlans0ix` (#14): when the PHY steps fail, the I219 S0ix entry is now
  skipped as a whole (and nothing is undone at wake). The MAC part alone
  (power gating without K1 / forced SMBus / PLL off) kept an I219-V at PC8
  instead of PC10 with `-s0ixlanpm` only. The note says which step failed
  (SWFLAG not granted, or which PHY read/write) with MDIC, EXTCNF_CTRL,
  FWSM, CTRL (LANPHYPC override/value) and STATUS (PHY reset); a PHY write
  that already went through is put back first.

## 0.6.16 (2026-12-03)

- `s0ix-test.sh night`: a sleep that started on AC and ended on battery (or
  the reverse) gets its drain only over the battery part, from the first
  `Using Batt` log line to the first `Using AC` line or the wake; a start at
  99-100 % is flagged as a lower bound (the gauge sits at full for a while).
- DeepIdleInputWake README: HP 840 G8 one-key full wake with 1.1.1.

## 0.6.15 (2026-12-03)

- DeepIdleInputWake 1.1.1: no reply to the scan-enable command (0xF4) no
  longer disarms keyboard wake. 1.1.0 (#20) required the ACK, but on the HP
  840 G8 it never arrives in time during the sleep call (VoodooPS2's IRQ 1
  handler can take it), so the keyboard was not armed at all (`KbdErrors`
  64, `KbdAck` 0, `KbdStatusAtWake`/`KbdWakeByte` never set). A timeout is
  recorded (`KbdErrors` 64) and the keyboard is armed, as before 1.1.0; an
  explicit non-ACK reply still disarms it (`KbdErrors` 0xC0).

## 0.6.14 (2026-12-02)

- Release asset names: the build used plain `git describe`, which skips the
  lightweight tag ref actions/checkout creates for the pushed tag, so the
  0.6.12/0.6.13 kext zips were named after the previous tag
  (`S0ixStandby-0.6.13-v0.6.12-1-g…`). Now `describe --tags`, and a build of
  the release tag itself is just `S0ixStandby-<version>-<config>.zip`.

## 0.6.13 (2026-12-02)

DeepIdleInputWake 1.1.0 (#20, #21, agostino64 / Agustin627):

- One keystroke or trackpad click wakes fully. macOS
  woke dark from a keyboard or trackpad wake (no `Wake Type` from the
  platform), and the waking key or click never reached HID as user activity
  (VoodooPS2 discards the scancode at wake), so a second one was needed. At
  `picSleepWake(0)` the 8042 byte is classified (make code or `E0`/`E1`
  prefix only) and the trackpad's IOAPIC redirection entry is read (level
  entry with Remote IRR set = raised during the halt; IOAPIC from the MADT);
  an `IOPlatformWakeAction` then publishes the root domain's
  `Wake Type = User` before XNU picks DarkWake/FullWake, if the sleep was
  Deep Idle and ACPI `_LID` says the lid is open. RTC, maintenance, network,
  lid and power-button wakes are unchanged; nothing runs before or during
  the halt. Only clicks wake the trackpad (I2C-HID SLEEP power state). New
  diagnostics (`WakeActions`, `KbdWakeByte`, `KbdUserWakes`, `TpLineMap`,
  `TpLineAtWake`, `TpRteAtWake`, `TpUserWakes`, `UserWakeSource`,
  `UserWakeResult`, `UserWakePublished`, `LidAtWake`, `WakeActionEarly`),
  boot-args `-diwnofullwake` (previous behavior), `-diwnotpfullwake` and
  `-diwnolid`. A second IOKit personality (`DeepIdleInputWakeAction`, on
  IOResources) receives the wake action; the kext now links IOACPIFamily.
- Wake setup failures (#20): PS/2 setup stops at the first 8042 timeout and
  needs a valid scan-enable ACK before the keyboard IRQ is reopened;
  `diwtppin` only applies to a trackpad already in GPIO mode; a failed GPIO
  disarm stays pending and is retried after the sleep call returns or before
  the next arm (the trackpad IRQ is not reopened meanwhile); registry
  properties are retained while read, and ACPI interrupt bytes are decoded
  without alignment assumptions. README: why VoodooI2C polling mode can't
  wake.

## 0.6.12 (2026-12-02)

- `s0ix-test.sh night` / `wifi`: a dark wake promoted to a full wake
  (`Wake  DarkWake to FullWake from Deep Idle … UserActivity`, e.g. opening
  the lid during a maintenance wake) now ends the sleep too; before, `night`
  said "woke: (not yet)".

## 0.6.11 (2026-12-02)

- New property `Wi-Fi driver` (always, checked 30 s after boot): the PCI
  network function and the class names of its driver, with a note when it
  is itlwm, whose sleep doesn't stop the NIC and on Alder Lake-P kept
  SLP_S0 at 0 (#19). `s0ix-test.sh quick` prints it.
- `s0ix-test.sh night`: on AC at both ends it says so instead of printing
  a negative %/h.
- FINDINGS §16 (#19): itlwm vs AirportItlwm sleep, the `LPM_STATUS_3[8]` ->
  `LPM_STATUS_0[30]` chain from the BIOS LPMR table, and cold CNVi Bluetooth
  holding the USB2 PLL. README: Wi-Fi driver row.

## 0.6.10 (2026-12-02)

- `s0ix-test.sh night` / `wifi`: the 0.6.7 full-wake match expected spaces,
  but `pmset -g log` separates the type column with a tab, so `night`
  reported "woke: (not yet)". It now matches any whitespace, and "dark
  wakes in between" counts only those before that wake.

## 0.6.9 (2026-12-02)

- `-s0ixpcidump` (#9): `PCIe link PM at sleep` now reads L1 PM Substates
  Control 2 at the sleep action (it printed the awake value), and every
  L1SS entry decodes it as `[T_POWER_ON n us]`.
- `-s0ixl12` (#9): a link that firmware or macOS already has at PCI-PM L1.2
  is only left alone if T_POWER_ON on both ends is the value we compute;
  otherwise it is programmed like any other link (L1.2 enabled with
  T_POWER_ON 0 µs lets the link wake slower than the endpoint needs).

## 0.6.8 (2026-12-02)

- `-s0ixlanpm` / `-s0ixlans0ix` (#14): when the NIC's driver had already
  put it in D3 with Memory Space Enable off, `CTRL_EXT` read all ones and
  DRV_LOAD and the I219 S0ix entry were skipped without a word. Memory
  Space Enable is now set for the MMIO accesses at the sleep and wake
  actions (Command restored afterwards); `LAN PCI power state` shows the
  driver's Command value and `(memory space enabled for MMIO)`, and a
  `CTRL_EXT not readable (Command, PMCSR, BAR0)` note if it still fails.
  Each LAN sleep/wake step is in the `Recent log`.
- `pmc-sleep-diff.sh`: uses a prebuilt `pmtel` (release asset `pmtel.zip`)
  next to the script, in `tools/`, the current directory, `PATH` or
  `PMTEL_BIN` before trying to compile `tools/pmtel.c`.

## 0.6.7 (2026-12-01)

- `s0ix-test.sh night` / `wifi`: only full wakes count (a DarkWake line
  also contains "Wake from", so a DarkWake right after closing the lid ended
  the night at 0 h).
- `s0ixishdelay`: documented and reported as seconds **awake** since boot
  (`mach_absolute_time` stops during Deep Idle); the pending text says so.
- DeepIdleInputWake README: second tested machine, HP EliteBook 840 G8
  (keyboard wake works, no stray wakes, S0i3.0 unaffected; trackpad in
  VoodooI2C polling mode can't wake).


## 0.6.6 (2026-12-01)

Two contributions by agostino64 (Dell Latitude 3420, Tiger Lake-U):

- New `acpi/SSDT-PBTN-PRW0` and [docs/PBTN-PRW0.md](docs/PBTN-PRW0.md)
  (#18): power-button wake from Deep Idle for an ACPI control-method button
  whose `_PRW` GPE macOS doesn't arm for S0, by adding a `PRW0` on the EC's
  GPE. Firmware-specific; the guide covers verifying and adapting it.
- New `DeepIdleInputWake.kext` (#17): optional Lilu companion plugin for
  keyboard (VoodooPS2) and I2C-HID trackpad (VoodooI2C) wake from Deep
  Idle. Re-enables the 8042 keyboard and the trackpad's GPIO pin for the
  halt and reopens their IOAPIC lines after AppleACPIPlatform masks them;
  detection at runtime, boot-arg overrides, `-diwoff`. Based on rodgod-rr's
  Dell G15 implementation (WhateverXe #80). Built by CI as its own artifact
  and attached to releases.
- README: "Waking from Deep Idle" table (power button, lid, keyboard).
- `.gitignore`: `s0ix-test-*.log`, `s0ix-stall-*.txt` (machine data).

## 0.6.5 (2026-11-30)

Review of `-s0ixl12` / `-s0ixclkpm` against Linux `drivers/pci/pcie/aspm.c`:

- Every `-s0ixl12` link now follows Linux's order, not only `-s0ixclkpm`
  links: ASPM L1 off (endpoint first) and the L1.2 enables off while
  T_POWER_ON, Common_Mode_Restore and the LTR_L1.2 threshold change (PCIe
  r6.0 5.5.4), enables back upstream first, ASPM back upstream first.
- L1 PM Substates Control 1/2 are changed field by field (read-modify-write);
  before, Control 1 was written whole, which cleared any other L1 substate
  enables for the halt.
- At wake `LnkCtl` is restored port first (re-enabling ASPM upstream first);
  0.6.4 wrote the endpoint first.
- `-s0ixclkpm` only admits single-function endpoints: Clock PM must match on
  all functions of a device, and only function 0 is programmed.

## 0.6.4 (2026-11-30)

- New `-s0ixclkpm` (opt-in, with `-s0ixl12`): macOS never sets LnkCtl
  *Enable Clock Power Management* (CLKREQ#), so `-s0ixl12` skipped links
  whose endpoint had it off. With `-s0ixclkpm` a link whose endpoint
  advertises Clock PM in LnkCap is admitted: at the sleep action ASPM L1 is
  turned off on both ends while L1 PM Substates are programmed, CLKREQ# is
  enabled on the endpoint, and the ASPM bits go back; at wake everything is
  restored (endpoint first). Linux runs the same link with ClockPM+ and
  reaches S0ix (#9, SM2268XT behind a Raptor Lake CPU root port).
- `-s0ixl12`: LTR_L1.2_THRESHOLD now includes T_POWER_ON, as Linux
  `aspm_calc_l12_info()` does (2 + 4 + CMRT + T_POWER_ON µs). Before it was
  2 + 4 + CMRT; on #9's link 116 µs instead of Linux's 616 µs.
- Without `-s0ixclkpm`, the `PCI-PM L1.2 (sleep)` reason now says when the
  endpoint advertises Clock PM, pointing at the new option.

## 0.6.3

- New `-s0ixl12` (opt-in): PCI-PM L1.2 on root-port links whose endpoint is
  in D3hot at the Deep Idle sleep action, with Linux's `aspm_calc_l12_info()`
  values; restored at wake. macOS never programs L1 PM Substates, which held
  an RPL-H NVMe link (and the package) in PC3 (#7). Design and values by
  vikenzo196 (S0ixSleep, BSD-3), re-implemented here.

## 0.6.2 (2026-11-30)

- **S0i3.0 on Tiger Lake** (HP 840 G8): `-s0ixishpm` with the TGL-LP ISH
  (8086:a0fc, now marked tested) took S0i3.0 from 0 to 97 % of SLP_S0 in a
  5-min battery sleep; HDA needed nothing there (FINDINGS §15).
- `-s0ixpcidump`: also lists PCI functions without a PCI Express capability
  that have power management (power state only), e.g. the TCSS xHCI and
  Thunderbolt DMA at 00:0d.x (#7, the E16's 400 ms TCSS wakes). Up to 64
  functions.
- `s0ix-test.sh quick`: also shows `ISH PCI PM` / `ISH PCI power state` and
  `HDA PCI power state`.
- `sleep-loop.sh`: per round also the S0i2.0 / S0i3.0 split (`Last LPM
  substates`) and the ISH suspend result, when available.

## 0.6.1 (2026-11-30)

- New `macos/s0ix-test.sh`: the usual checks as subcommands (`quick`,
  `sleep`, `batt start|stop`, `night`, `pci`, `gpu`, `stall`, `wifi`, `all`);
  see TESTING.md.
- `-s0ixpcidump`: root-complex integrated devices (iGPU, VMD, telemetry)
  marked `(integrated)` instead of showing a meaningless `ASPM off`;
  `CURRENT_PLATFORM` / `AGGREGATED_SYSTEM` LTR printed raw (they don't use
  the per-IP encoding throughout).

## 0.6.0 (2026-11-30)

Stable baseline for Tiger Lake: on the HP EliteBook 840 G8 with a WhateverXe
build carrying the retained-CSB fix (WhateverXe #203), 20/20 scripted
sleep/wake cycles (half of them with video playing across the wakes), 171
Power Nap dark wakes overnight on AC, and 3 h / 6 h / 14.5 h sleeps on
battery with clean wakes, SLP_S0 99.6–99.7 % and ~0.3–0.5 W. README:
new "Recommended setup (Tiger Lake + WhateverXe)".

New, all opt-in or read-only:

- `-s0ixlans0ix` (implies `-s0ixlanpm`): Linux e1000e's S0ix entry flow for
  the PCH-integrated I219 (00:1f.6, CNP and newer) at the sleep action and its
  exit flow at the wake action. Under Linux this flow alone decides SLP_S0 on
  a Latitude 5420 (#14, ethermcman). Not yet tested on macOS hardware.
- `-s0ixpcidump`: read-only PCIe link power report per function (ASPM,
  CLKREQ, LTR enable, L1 PM substates, LTR max latencies, PMCSR), awake and at
  the sleep action, plus the PMC per-IP LTR registers before the halt, decoded
  as Linux `ltr_show` (TGL/ADL/RPL). For #9 / #14-style blockers.
- `s0ixltrignore=<mask>`: PMC `LTR_IGNORE` bits for the Deep Idle halt only,
  restored at wake (e.g. `0x100` for SOUTHPORT_C, a driverless SD reader on
  00:1d.x, #9).
- `s0ixishdelay=<s>`: earliest ISH bring-up for `-s0ixishpm` in seconds of
  uptime (default 30); some RPL ISH firmware wedges if started < ~240 s after
  a cold power-on (#7, vikenzo196).
- `s0ix-status.sh`: PCIe link PM / PMC LTR sections, `LTR ignore` lines.

Docs:

- RPL-U (X1 Carbon Gen 11) reaches S0i3.0 with `-s0ixhdapm s0ixhdapg=0`
  alone, as it has no ISH (#13); `-s0ixd3` skips devices a third-party kext
  binds to, which then has to manage their link power (#14).
- Known limitation: WhateverXe 0.8.x runtime GPU stalls on TGL without any
  sleep (independent of S0ixStandby).

## 0.5.19 (2026-11-27)

- iGPU reset at Deep Idle wake: skipped automatically when the registry root
  has `TGLS0SleepHookRouted = Yes`, i.e. a WhateverXe build with the
  retained-CSB fix (WhateverXe #203), which wakes on the GT state Deep Idle
  kept; resetting behind it led to hangs at a later sleep entry. Read before
  each sleep; `GPU reset` then shows `skipped: WhateverXe keeps the retained
  GT`. Older WhateverXe builds keep the reset. `-s0ixgpureset` forces it,
  `-s0ixnogpureset` still turns it off.
- HP EliteBook 840 G8 (TGL) with WhateverXe 0.8.6 plus the #203 fix: 20+
  sleep/wake cycles in a row, video playing across the wakes, no GPU restart.

## 0.5.18 (2026-11-27)

- New `-s0ixishpm` (experimental, opt-in): Intel ISH (00:12.0) boot once
  while awake plus ISHTP suspend / resume around each Deep Idle halt, so the
  ISH enters D0i3 (S0i3.0 requirement). Known ISH device IDs only; the ISH is
  never put into D3hot and is excluded from `-s0ixd3`.
- `-s0ixhdapm`: default `CGCTL` mask is Linux's `0x00FB09FF` (was
  `0x003F01FF`); bits 22–23 are what lets the audio PLL turn off for S0i3.0.
- New read-only `Last LPM substates`: S0i2.0 / S0i3.0 residency of the last
  halt (TGL/ADL/RPL).
- With `-s0ixhdapm s0ixhdapg=0 -s0ixishpm`: S0i3.0 for 96.5 % of a 60-min
  sleep and 97.6 % of a 5 h sleep on a ThinkPad X1 Yoga Gen 7 (ADL-P),
  ~0.15 W below S0i2.0. By brandonedley (#15, #7).

## 0.5.17 (2026-11-27)

- New `macos/sleep-loop.sh`: repeats RTC-timed Deep Idle sleeps
  (`sudo bash macos/sleep-loop.sh [seconds] [count] [pause]`) and logs per
  round the battery, SLP_S0, C-states, wake source and sleep trace; stops at
  the first new panic or GPU-restart report. The log is synced each round, so
  after a hang it shows which round it was.
- Blocker report: when the sleep reached SLP_S0, the IPs still powered at
  the halt are no longer called likely blockers (log line and
  `s0ix-status.sh`). CNVI shows up there on TGL, ADL-P and RPL-U with
  SLP_S0 at 98-99 % (#13, #7); it matters for S0i3.0, not for SLP_S0.
- Also README platform row for the ThinkPad X1 Carbon Gen 11: SLP_S0 98.4 %
  with 0.5.16 defaults + `-s0ixhdapm`, no SSDT (#13).

## 0.5.16 (2026-11-26)

- New `-s0ixlanpm` (experimental, opt-in): every wired Ethernet function
  (PCI class 0x0200, any vendor) is released for the Deep Idle halt as
  Linux does at suspend: D3hot if its driver left it in D0 (header saved,
  restored at wake), bus mastering off, and on Intel NICs (e1000e/igb/igc
  family) `CTRL_EXT.DRV_LOAD` cleared (only with No_Soft_Reset, since that
  needs a short D3hot -> D0 -> D3hot); all restored at or after the wake.
  IntelMausi only sets D3, and on a Latitude 5420 the enabled I219 kept the
  package at PC8 (#14, ethermcman). `LAN PCI PM`, `LAN PCI power state`.
  No PHY power-down yet.

## 0.5.15 (2026-11-26)

- The HPET comparator fix and the AMT SOL D3hot are now **on by default**:
  with both, real SLP_S0 is reached on Tiger Lake-U (HP EliteBook 840 G8,
  99.7 % of a 240 s halt, the first time on this machine), Alder Lake-P and
  Raptor Lake-U. `-s0ixnohpetfix` and `-s0ixnosold3` turn them off
  (`-s0ixhpetfix` / `-s0ixsold3` are no longer needed). The SOL search runs
  once; machines without an Intel serial function at 00:16.3 are unaffected.
- New `s0ixhdapg=0xNN` (with `-s0ixhdapm`): the HDA `PGCTL` value for the
  halt, instead of ADSPPGD=0 / LSRMD=1; `0` lets HDA power gate, one of the
  two S0i3.0 requirements macOS misses on the X1 Yoga Gen 7 (#7).
- `pmc-sleep-diff.sh` lists the scheduled wakes first: a macOS maintenance
  wake (`pmset -g sched`) inside the test ends it early. TESTING.md: how to
  read the battery gauge around a short sleep (brandonedley, #7).
- README: SLP_S0 moved from the limitations to what works.

## 0.5.14 (2026-11-26)

- New `-s0ixsold3` (experimental, opt-in): the Intel AMT Serial-over-LAN
  function (00:16.3) goes to D3hot for the Deep Idle halt and back to D0 at
  wake (config header restored if it was reset). Apple16X50Serial keeps it
  in D0, which keeps CSME from power gating: on a ThinkPad X1 Carbon Gen 11
  (RPL-U, vPro) SLP_S0 stayed 0 with `-s0ixhpetfix -s0ixhdapm` and reached
  99.4 % with SOL in D3hot. Found by Ivanfangsc (#13). `SOL PCI power state`.
- SLP_S0 blocker report for Alder Lake-P/H/U (CPU model 0x9A) and Raptor
  Lake-P/H/U (0xBA): same PMC power-gating map as Tiger Lake, as in Linux
  `intel_pmc_core` (#13).
- New `PM1_EN during halt`: PM1_EN as macOS left it at the last step before
  the Deep Idle halt and right after it, decoded (PWRBTN_EN, RTC_EN,
  SLPBTN_EN). Shows whether the power button was armed when it didn't wake
  the machine (#9).
- New `Power button`: the FADT power-button model (fixed feature = PM1
  PWRBTN_EN, or control method = a PNP0C0C device waking through its `_PRW`
  GPE) and the FADT flags.
- New `-s0ixpwrbtnwake` (experimental, opt-in): if macOS left PWRBTN_EN off
  for the halt with a fixed-feature button, clear a stale PWRBTN_STS and set
  PWRBTN_EN at the quiesce action; restored right after the halt.

## 0.5.13 (2026-11-25)

- New `-s0ixhpetfix` (experimental, opt-in): AppleHPET leaves the stopped
  HPET's comparators equal to its counter (all 0); that standing match keeps
  the PMC from entering S0i2.0, so SLP_S0 stays 0 at PC10 99 %. The fix sets
  matching disabled comparators to `0xFFFFFFFF` (GEN_CONF and the counter
  untouched) at start, before the `_DSM` entry and at wake. Found and written
  by brandonedley (#11); real SLP_S0 for 99 %+ of the sleep on an X1 Yoga
  Gen 7 (ADL-P). Without the boot-arg the HPET is only read: `HPET comparator
  fix` shows whether the match is there. FINDINGS §14.
- New `-s0ixhdapm` (experimental, opt-in): sets Intel HDA (00:1f.3) PCI
  `CGCTL` clock gating (`s0ixhdacg=`, default `0x003F01FF`) and `PGCTL` during
  Deep Idle, restored at wake; AppleHDAController leaves `CGCTL` at 0, which
  costs ~0.4–0.6 W of sleep power. By brandonedley (#10). `HDA PCI power state`.
- Fixed: after a forced restart, `wake-report.sh`'s log sections showed
  lines from the current boot (`log show` returned entries past `--end`);
  they're now cut at the boot time as well.
- `s0ix-status.sh` shows the HPET and HDA lines.

## 0.5.12 (2026-11-24)

- New `tools/pmtel.c` and `macos/pmc-sleep-diff.sh`: read IOReport counters
  (default `pmtelemetry_cpu` / `cstate_counter`) before and after one RTC-timed
  sleep and print the 16-bit deltas next to the awake-idle rates, to see what
  keeps the package out of PC10. Our implementation of keenerdavid18's method
  and reader (#7). Read-only. CI builds it (universal) and attaches `pmtel.zip`
  to releases.
- `.gitignore`: `pmc-diff-*/`, `tools/pmtel`.

## 0.5.11 (2026-11-24)

- Docs: PMC telemetry diff (`pmtelemetry_cpu` / `cstate_counter`, method and
  reader by keenerdavid18, #7) as a way to find what keeps the package at
  PC2/PC3: TESTING.md "Finding what blocks PC10". FINDINGS §13.1: on the
  ThinkPad E16 the blocker is PCH-side (DMI squelch wakes, PCH NACKs and PCH
  interrupts at 6–33/s during the halt, all ~0 on the X1 Yoga Gen 7 at PC10);
  the display counters follow those wakeups; the CPU spoof is ruled out. The
  X1 Yoga Gen 7 reaches PC10 99 % without `-s0ixtcssd3` (brandonedley).

## 0.5.10 (2026-11-24)

- New `s0ixtrace=0xNN` (diagnostic, opt-in): the kext writes a stage code to a
  battery-backed CMOS RAM byte at each sleep/wake step (sleep action, after the
  `_DSM` entry, last step before the Deep Idle halt, back from the halt, wake
  action, wake completed) and reports the previous boot's last stage at start
  (`Sleep trace`). Shows where a hang stopped even after a forced power-off.
  Only extended-bank bytes (0x80-0xFF) are accepted by default: writing
  standard-bank byte 0x60 on the HP 840 G8 caused a BIOS CMOS checksum error
  and a reset to defaults.
  At start the byte is read back (`write check ok` / `FAILED`), and `Sleep
  trace now` shows its value after each wake, to catch bytes the chipset
  ignores or the firmware clears. The kext refuses a byte that holds anything
  but `0x00` or a stage code (`-s0ixtraceforce` overrides), lists the bytes
  reading `0x00` (`CMOS bytes reading 0x00`, read-only), and
  `s0ixtraceset=0xVV` writes a value back once to restore a byte. On the
  HP 840 G8 byte 0xC0 works (0xF0 is cleared by the firmware at boot).
  docs/SLEEP-TRACE.md. Asked for in #9.

## 0.5.9 (2026-11-24)

- Fixed: the DMC image label was wrong outside Tiger Lake (a ThinkPad E16
  with NootedGreen's ADL-P image was labelled "Apple built-in (TGL …)", #7).
  program[0] is a header word shared by several images. The image is now named
  only on Tiger Lake (CPU model 0x8C/0x8D) and only when program[0] and the SSP
  base both match; elsewhere `Display DMC firmware` shows "loaded" and the raw
  values.
- Docs: DPOF is not the only ADL/RPL PC2/PC3 blocker; on the ThinkPad E16
  Gen 3 it was never written and the package stayed at PC3 (FINDINGS §13).
- README: Kaby Lake R report (#6): Deep Idle with power-button, keyboard
  and lid wake on a Yoga C930 with Apple graphics; drain high because the
  package stays in PC3 during sleep.

## 0.5.8 (2026-11-22)

- Docs: FINDINGS §13 and a README row: on Alder/Raptor Lake the Intel `_DSM`
  fn 5 writes the Type-C IOM's DPOF bit, which holds the package at PC2/PC3
  until a reboot; `s0ixfn=0x198` or a DPOF rename avoids it (found by
  brandonedley, lead by keenerdavid18, #7). Tiger Lake writes it too but
  reaches PC10.

## 0.5.7 (2026-11-22)

- **Fixed:** possible kernel stack overflow when formatting properties after
  a wake (PR #8 by brandonedley). `n += snprintf(...)` could push `n` past the
  buffer when output was truncated, and the next `size - n` wrapped around;
  most exposed was the GPE list in `Last wake source` / `Wake GPEs armed
  during halt`, whose inner loop had no bound. All 8 sites now clamp through
  a helper (`snAdd`, and `snAddG` in S0ixGPU.cpp). Found as a stack-canary
  panic during an RTC dark wake.
- Docs: FINDINGS §12.2 (lid wake and the long-dark-wake trigger): the
  `GFX0()` hang follows a ~45 s dark wake and its re-sleep, on AC or battery;
  0 s RTC dark wakes on battery never hung. README limitation reworded from
  "Freeze on AC" to that trigger; HOW-IT-WORKS documents the new properties
  and the `-s0ixecwake` limitation; PLAN and HANDOFF status updated.
- README: Alder Lake-P report (#4): accelerated Deep Idle wake works with
  WhateverXe 0.8.3's `-wex-s0-csb-resync` and without `-s0ixgpureset`.
- TESTING: on the HP 840 G8 (TGL) `-wex-s0-csb-resync` coexists with the GT
  reset but doesn't fix the `GFX0()` re-sleep hang (hung after ~10 dark-wake
  re-sleeps, same range as without it). Fast reproducer for that hang: lid
  closed on AC while charging with SSDT-LIDWAKE (EC dark wake every ~80 s).

## 0.5.6 (2026-11-21): wake GPEs during the halt; SSDT-LIDWAKE

- New `Wake GPEs armed during halt`: GPE0 enable bits read right after the
  halt, before ACPI touches them. Shows which GPEs could actually wake the
  machine. A ThinkPad E16 report (#7) found that AppleACPIPlatform arms the
  wake GPEs from the devices' `_PRW` after the quiesce actions, so the bit
  `-s0ixecwake` sets there may be cleared again; this property shows it.
- New `acpi/SSDT-LIDWAKE.dsl` (experimental, per machine): a `_PRW` for the
  lid device on the EC's GPE, the way that worked on the ThinkPad E16 (#7).
  HP 840 G8 values (`\_SB.LID`, no existing `_PRW`, EC GPE 0x6E). Result there:
  lid wake works on battery (`Wake GPEs armed during halt` lists GPE 0x6e);
  on AC an EC event dark-woke it with the lid closed and the re-sleep hung
  `GFX0()` (also one `Darkwake Exit Failure`). On battery a lid wake became
  a 45 s dark wake overnight and the re-sleep hung `GFX0()` too, so it is
  not recommended on the 840 G8 at all.
  `-s0ixecwake` alone doesn't arm the GPE for the halt (cleared again).

## 0.5.5 (2026-11-20): DMC image identified; issue form

- `Display DMC firmware` now says which display microcontroller image is in
  program RAM: Apple's built-in (`0x0b004040`, SSP base `0x6fc0`), Intel's
  `tgl_dmc_ver2_12` (`0x0c004040`, SSP base `0x86fc0`), not loaded, or unknown
  (raw values always shown). New `Display DMC at sleep` and `Display DMC at
  wake action` show the same at the two sleep actions (at the wake action the
  display well is usually still off, so 0 there is expected). Values from the
  TGL-H35 investigation in #3 / WhateverXe #157.
- Issue form: new "How did the failure look?" field (GFX0() at sleep entry,
  silent hang, panic, dead display), since these are different bugs.
- Docs: #3 outcome. On TGL-H35 a silent deadlock at sleep was removed by a
  local WhateverXe patch that loads Intel's DMC image and re-uploads it at
  wake. This is not known to explain the `GFX0()` hang at sleep entry (the HP
  840 G8 has that hang with Apple's built-in image and sleeps fine otherwise).

## 0.5.4 (2026-11-12): wake sources; experimental EC wake (`-s0ixecwake`); own log ring

- New read-only report of what woke each Deep Idle sleep: `Last wake source`
  lists PM1 status (PWRBTN, RTC) and the GPE0 status bits latched right after
  the halt (e.g. `GPE 0x6e (EC)`). `EC GPE at last halt` shows whether macOS
  left the embedded controller's GPE enabled; `EC wake` shows the EC GPE and
  its enable register (FADT GPE0 block + EC `_GPE`).
- `-s0ixecwake` (experimental, opt-in): on laptops where the lid is an EC event
  (`_Qxx` → `Notify(LID)`) and the lid device has no `_PRW`, macOS leaves the
  EC's GPE off during sleep and only the power button wakes. With this flag the
  kext sets the EC GPE enable bit at the Deep Idle quiesce action (if macOS left
  it off); macOS then handles the pending
  EC event (lid open) as usual. Other EC events (battery, AC, thermal) may wake
  too: watch `EC wakes`. Off by default. The EC (`PNP0C09`) is looked up in
  the ACPI plane, not only among registered services, and retried every minute
  for 10 min; `s0ixecgpe=0xNN` sets its GPE by hand. The enable bit is not
  cleared again at wake (a first build did, which could leave the EC's runtime
  GPE off for the session and hung the 840 G8 a minute after a wake).
  `EC GPE now` reports every minute whether the EC GPE is enabled while awake.
- Result on the HP 840 G8: **no lid wake** with `-s0ixecwake`. Lid events while
  asleep are latched (`Last wake source = PWRBTN, GPE 0x6e (EC)`; power button
  alone: `PWRBTN`), but the CPU only wakes on the power button, with and
  without `_DSM` 5/6. The EC probably holds the event until the host is awake.
  The flag stays for other laptops; it is experimental.
- The display `DC5->DC6` log line is written once per wake (was twice).

## 0.5.3 (2026-11-11): own log ring ("Recent log")

- On macOS 26 the kext's IOLog output (and other third-party kexts') reaches
  neither `dmesg` nor the unified log: with `-s0ixdbg` not a single
  `S0ixStandby:` line was found, only the kernel's own
  `IOPlatformSleepAction -> S0ixStandby`. The kext now also keeps its last
  40 log lines (seconds since boot + text) in a ring buffer and publishes them
  as the `Recent log` property: after each wake, at start, and every minute.
  The sleep/wake actions only write into the buffer (no allocation, no
  registry access). IOLog is still called as before.
- `s0ix-status.sh`: new `== S0ixStandby log` section from `Recent log`; works
  without `sudo` and on any macOS. Like all properties, it's lost on a forced
  power-off.

## 0.5.2 (2026-11-10): battery "not full" on AC detected; SSDT-BATFULL

- **Cause of the AC freeze found:** on AC at 100 % the EC stops charging a few
  mAh short of full (HP 840 G8: 3620/3622). SMCBatteryManager then reports
  `IsCharging No`, `FullyCharged No` and no reason, and powerd
  (`GaugingMitigationActions`) and Optimized Charging (`com.apple.obc`)
  dark-wake the machine every ~5 min. Those cycles eventually hang the TGL
  framebuffer (`GFX0()` setPowerState) at sleep entry. The underlying hang
  is the framebuffer's re-sleep after an AC dark wake (WhateverXe).
  FINDINGS §12.1.
- New `acpi/SSDT-BATFULL.dsl` (optional, per machine): under macOS, when
  `_BST` says neither charging nor discharging and remaining is within 3 % of
  last full, it returns remaining = last full, so `FullyCharged = Yes`. Needs
  an OpenCore `_BST` → `XBST` rename; `tools/find-bst.py DSDT.aml` prints it.
  `docs/BATTERY-FULL.md` explains how to adapt it. On the 840 G8, AC sleeps
  at 100 % went from all freezing to 4/4 clean together with
  `-s0ixacnortc`, with no gauging wakes.
- Kext: new read-only property `Battery full state` (`ok: …`, or `stuck: on
  AC, not charging, cur/max, FullyCharged No …`), checked every minute from
  `IOPMPowerSource`; logged when it becomes or stops being `stuck`.
- `s0ix-status.sh`: `== Battery` section with a hint to BATTERY-FULL.md;
  `Since boot: N sleeps, N dark wakes, N h asleep` from `pmset -g log` (the
  kext only reports the last Deep Idle stretch); the kernel-log section reads
  `dmesg` first (instant; `log show --last boot` took ~1 min) and falls back to
  the last 30 min of the unified log (it was empty before).
- Display probe: new `Display power 15 s after wake` (DC_STATE_EN, power
  wells, DC counters read again once the framebuffer should have restored the
  display; `Display power now` is taken 0.5 s after the wake action). Tells a
  display engine that was never re-enabled (power wells still 0, DC9 still
  set) apart from one that is up but not scanning out.
- `-s0ixacnortc` is **recommended on AC** on the 840 G8: with SSDT-BATFULL
  alone, the re-sleep after an ordinary AC dark wake (45 s long; 0 s on
  battery) still hung GFX0. With both, AC sleeps at 100 % were clean. It
  also blocks timed wakes (`pmset relative wake`, `pmset schedule`) on AC.

## 0.5.1 (unreleased): no RTC dark wakes on AC (experiment)

- `-s0ixacnortc` (experimental, off by default): while on AC, a Deep Idle
  sleep can't be woken by the RTC alarm, so macOS's every-5-minute
  maintenance dark wakes on AC (battery management) don't happen; the power
  button, lid and other wake sources are unaffected. At the Deep Idle sleep
  action the RTC alarm interrupt enable (CMOS register B, AIE) and the ACPI
  fixed event `RTC_EN` (PM1_EN bit 10; PM1a event block from the FADT) are
  cleared, `RTC_EN` once more at the quiesce action, and both are restored
  first thing at the wake action (a stale alarm flag is dropped). AC state
  comes from `IOPMPowerSource` `ExternalConnected`, cached every 10 s.
  Battery sleep is unchanged. Works around the AC freeze in FINDINGS §12.
  Reported: `AC RTC wake block`, `AC RTC wake blocks`, `On AC (last check)`.
- Fixed: three stray releases in `start()` (of `liveTimer`, `wifiTimer` and
  `wifiDev`) that belonged in `free()`; `wifiTimer` could be released while
  still on the work loop when the iGPU was not yet published at start.
  `free()` now releases `wifiTimer` and `wifiDev`.

## 0.5.0 (2026-11-09)

Consolidates 0.4.3–0.4.4 and adds platform guards from the first outside
test reports. Nothing changes on Tiger Lake with the default boot-args.

- **AMD guard:** on an AMD (or Hygon) CPU the kext publishes `Deep Idle =
  unsupported on AMD …`, logs a warning and registers no sleep/wake actions
  and no `_DSM` calls. XNU's Deep Idle halt (`pmCPUHalt(PM_HALT_SLEEP)`)
  needs a CPU power-management halt handler that only Intel has (XCPM /
  AppleIntelCPUPowerManagement); without it the CPU is stopped with
  interrupts off and cannot wake. Reported on a Ryzen 5 5500U, with and
  without `-s0ixnodsm`.
- **iGPU reset default on Tiger Lake only** (CPU model 0x8C/0x8D, where it
  was developed with WhateverXe). Other Gen11/12 CPUs (Ice Lake, Alder/Raptor
  Lake, e.g. with NootedGreen) need `-s0ixgpureset` to enable it.
- `macos/lpm-status.sh` refuses to run on CPUs other than Tiger Lake-LP
  (its offsets and bit names are TGL-specific).
- README: platform support table, how to find a driver that blocks sleep
  entry (`io=0x800`: XNU panics on a `setPowerState` timeout and names the
  driver), where `-s0ixdbg` output goes, known limitations updated (SLP_S0
  investigation, sleep-entry stall on AC).

## 0.4.4 (unreleased): PCH display refclk workaround (experiment)

- `-s0ixrefclk` (experimental, off by default): at a Deep Idle sleep
  action, if Apple's framebuffer has already powered the display core down
  (`DC_STATE_EN` DC9, power wells 1/2 off), sets `SOUTH_CHICKEN1` bit 7
  (`SBCLK_RUN_REFCLK_DIS`), the "Tweaked Wa_14010685332" i915 applies after
  DC9 on suspend (cnp/icp/jsp/mcc/tgp/adp PCH); cleared at the wake action
  before any driver wakes. Linux reaches S0ix only with i915 loaded, and the
  0.4.3 probe showed this bit as the one i915 suspend step macOS skips
  (FINDINGS §11). Reported: `Display refclk workaround`.

## 0.4.3 (unreleased): display power probe

- Read-only display power report for Intel Gen11/12 iGPUs, whenever the GPU
  is mapped (default): `Display DMC firmware` (whether the display
  microcontroller firmware is loaded: first program word, SSP base, HTP),
  `Display power now` (60 s after setup and after each wake),
  `Display power at sleep` / `at wake` (`DC_STATE_EN`, DC3→DC5, DC5→DC6 and
  DC3CO counters, power well control, `SOUTH_CHICKEN1`). Same registers as Linux's
  `i915_dmc_info`. Linux bisection showed that without i915 the SLP_S0
  counter stays at 0, as on macOS (FINDINGS §11). Nothing is written.
- `macos/s0ix-status.sh`: new Display section.

## 0.4.2 (unreleased)

- `-s0ixpmcdump`: a third PMC page snapshot right after the Deep Idle halt
  (`PMC page after halt`, taken in `IOPlatformActiveAction`). The PMC's
  latched LPM status (latched at package C10 entry) is only meaningful
  there.
- `macos/lpm-status.sh` rewritten: latched registers (`PWRM+0x1C3C`) after
  the halt vs Linux after s2idle, live registers (`PWRM+0x1C5C`) awake and
  before the halt vs Linux awake. Register locations confirmed with Linux
  `/dev/mem` dumps.

## 0.4.1 (unreleased): Wi-Fi to D3 for sleep (experiment)

- `-s0ixwifipm` (experimental): 30 s after boot, calls
  `IOPCIDevice::enablePCIPowerManagement(D3)` for the Wi-Fi PCI function
  (class 0x0280, with a driver), the call Apple's own drivers make.
  IOPCIFamily then puts the function into D3 during sleep, runs its ACPI
  `_PS3`, and restores its config space before the driver wakes, which
  AirportItlwm does not ask for (it leaves CNVi Wi-Fi in D0). Unlike the
  removed `-s0ixd3net` (0.1.11), nothing writes PMCSR behind IOPCIFamily.
  Reported: `Wi-Fi PCI PM` (result of the call) and `Wi-Fi PCI power state`
  (PMCSR at the sleep and wake actions). Tested: Wi-Fi in D3 for the whole
  sleep, back by itself after wake; CNVI unchanged.
- `macos/lpm-status.sh`: decodes the PMC low-power-mode requirement status
  registers (Tiger Lake-LP: `PWRM+0x1C5C`) from a `-s0ixpmcdump` snapshot at
  the halt and compares them bit by bit, by name, with Linux at S0ix entry.
- `wake-report.sh`: a start time without seconds works (`log show` returned
  nothing).

## 0.4.0 (2026-11-05): accelerated graphics across sleep

- The GPU reset at a Deep Idle wake is now **the default** on Intel
  Gen11/Gen12 iGPUs (Ice Lake, Tiger Lake, Rocket Lake, Alder Lake, Raptor
  Lake). It acts only when the GPU kept its state (an accelerator such as
  WhateverXe was running), and only after Deep Idle (S3 wakes are left
  alone). `-s0ixnogpureset` turns it off; `-s0ixgpureset` is still accepted.
- Without an active accelerator at sleep (e.g. `-wex-noaccel`) the GPU is not
  touched at wake at all.
- `-s0ixgpuprobe` is now a debugging option only: it also probes an idle GPU
  (canary) and keeps the NVRAM record. No NVRAM writes by default.
- Verified with WhateverXe 0.7.0: 4/4 accelerated wakes (1–40 min), then a
  4 h 8 min idle sleep on battery with 5 RTC/maintenance dark wakes: 6/6 GPU
  resets, all clean, no panic, ~0.5 W (36 % → 31 %).
- Includes 0.3.0–0.3.4 below: the GPU probe and reset, `macos/wake-report.sh`
  (one redacted report per sleep/wake) and the wake failure protocol in
  docs/TESTING.md.

Known limitations: SLP_S0 (real S0ix) not reached yet: CNVi (Intel
Wi-Fi/BT) stays powered, sleep draws ~1 W. One unexplained freeze after a
30 min sleep (without acceleration), not reproduced in 3 identical runs.

## 0.3.4 (unreleased)

**Accelerated graphics survive Deep Idle** with `-s0ixgpureset` (WhateverXe
0.7.0 on Tiger Lake, first time): with acceleration the iGPU keeps its
state through Deep Idle (`retained`), and Apple's S3-style wake path
restarted it on top of that, ending in WhateverXe's
`ElementSwitch-second-item-null` panic. The GT reset at the wake action
(54–94 us) fixes it; 3/3 short sleeps clean.

- NVRAM record: macOS 26 ignores the sync-now property key as well (0.3.3
  reported `stored, commit refused`); the record is now committed with
  `IODTNVRAM::sync()`, as Lilu does.
- `wake-report.sh`: finds the sleep start in pmset logs that use tabs,
  skips maintenance re-sleeps, lists only lines from the window; after a
  panic/forced restart the log window ends at this boot (previous boot's
  wake); panic text extraction fixed (`grep: maximum repetition`).

## 0.3.3 (unreleased)

- `macos/wake-report.sh`: one redacted report per sleep/wake (pmset log,
  panics, NVRAM records, S0ixStandby/GPU state, the log around the wake),
  also after a forced restart. TESTING.md: wake failure protocol.

- Fix: the NVRAM commit used the private `IONVRAM-FORCESYNCNOW-PROPERTY`
  key, which macOS 26 stores as a plain variable (nothing committed, junk
  variable left). Now the public `IONVRAM-SYNCNOW-PROPERTY` key; a leftover
  of either key is removed at boot, and `GPU NVRAM record` reports whether
  the record was stored and committed.

## 0.3.2 (unreleased)

- GPU probe result is also written to NVRAM 0.5 s after each wake
  (`nvram s0ix-gpu-last`), committed immediately, so it survives a graphics
  panic a few seconds later. Only with `-s0ixgpuprobe`/`-s0ixgpureset`.

## 0.3.1 (unreleased)

- GPU probe: at the wake action the iGPU is in D0 but its PCI memory decode
  is still off (`cmd 0x400`; seen on the EliteBook). If BAR0 still matches the
  sleep action, decode is enabled just for the probe/reset and the original
  command register restored; a changed BAR0 is reported as `lost power (PCI
  config space reset)`. Reports now include `cmd`, `pmcsr` and BAR0.
- `s0ix-status.sh`: fixed `grep: empty (sub)expression` in the GPU section.

## 0.3.0 (unreleased): GPU state across Deep Idle

- `-s0ixgpuprobe` (Intel Gen11/Gen12 iGPU: Ice Lake, Tiger Lake, Rocket
  Lake, Alder Lake, Raptor Lake): reads a few GPU engine registers in the
  sleep action and again in the wake action, before any driver wakes, and
  publishes whether the GPU kept its state across the sleep (`GPU state after
  sleep`). Without graphics acceleration a canary is written to a render
  engine general purpose register. Read-only otherwise.
- `-s0ixgpureset` (experimental): probe + a full GPU engine reset (GDRST) at
  wake when the GPU kept its state, so the graphics driver finds the blank GPU
  its S3-style wake path expects (as Linux does on resume). Display untouched.
- `s0ix-status.sh` shows the GPU section.
- Cleanup: removed a stray (harmless) timer release in the `-s0ixd3` setup.

## 0.2.0 (2026-11-03): first pre-release

First usable release: real sleep (macOS Deep Idle) on a Tiger Lake laptop at
**~0.7–1.0 W**, session kept, wake on power button and RTC, 26 maintenance
dark wakes overnight without a failure (HP EliteBook 840 G8, macOS 26.7.1).

- Fix: per-sleep figures are snapshotted at wake. A dark wake that goes back
  to sleep within the same second no longer mixes two cycles in the published
  properties; total residency accumulates every cycle.
- Includes everything below (0.1.0–0.1.12).

Known limitations: SLP_S0 (real S0ix) not reached yet, CNVi (Intel Wi-Fi/BT)
stays powered (driver-side); WhateverXe graphics acceleration panics on wake
(`-wex-noaccel` needed); see README.

## 0.1.12 (unreleased)

- Platform data `Non-blocking IPs`: IPs proven not to block S0ix are left out
  of the blocker report. Tiger Lake-LP: ISH (Linux s2idle 96 % with
  `intel_ish_ipc` never loaded).
- Removed `-s0ixd3net` (0.1.11): CNVi stayed powered and Wi-Fi did not
  resume.

## 0.1.11 (unreleased)

- `-s0ixd3net`: network-class PCI functions **with** a driver (e.g. CNVi Wi-Fi)
  go to D3hot in the sleep action (drivers already asleep) and back to D0 in
  the wake action (before drivers wake), as the Linux PCI core does on
  suspend. AirportItlwm stops the NIC on sleep but leaves the PCI function in
  D0. List in `D3 sleep network devices`.

## 0.1.10 (unreleased)

- `-s0ixd3`: driverless endpoints are now kept in D3hot from the boot scan on
  (re-applied before each Deep Idle), so firmware-managed blocks like ISH get
  time to power down. Memory-class devices are excluded.
- `Live SLP_S0 blockers`: the gating report refreshed every 10 s while awake.
- `DSM function filter` shown in hex.

## 0.1.9 (unreleased)

- **SLP_S0 blocker report:** reads the PCH IP power-gating status inside the
  Deep Idle halt and names the IPs still powered (`Last SLP_S0 blockers at
  halt`, raw `Last gating status at halt`, kernel log line). Infrastructure
  IPs (PMC, OPI, SBR, PSF, CSME, NPK_AON, reserved) are not reported.
  Platform data (register offset relative to the LPIT counter, IP names) lives
  in Info.plist `S0ixPlatforms`, keyed by CPU model; first entry: Tiger
  Lake-LP (`cpu-8c`). Platforms without data: report `unavailable`.

## 0.1.8 (unreleased)

- `-s0ixd3`: PCI endpoints without a driver (e.g. an Intel Integrated Sensor
  Hub, for which macOS has no driver) are put in D3hot for each Deep Idle and
  back to D0 on wake. Bridges and display devices are never touched. List in
  `D3 devices`; scanned 60 s after start and after each wake.
- Depends on IOPCIFamily.

## 0.1.7 (unreleased)

- `-s0ixpmcdump`: snapshot of the 4 KB PMC page holding the SLP_S0 counter
  (IP power-gating status, LTRs, ...) at boot and inside the Deep Idle halt
  (`PMC page at boot` / `at halt`); `macos/pmc-dump.sh` saves them as text.
  The counter mapping now covers its whole page.

## 0.1.6 (unreleased)

- Halt-window meter: `IOPlatformQuiesceAction` / `IOPlatformActiveAction` run
  on the boot CPU right around the Deep Idle halt (interrupts off, MSR reads
  only) and record boot-core CC6/CC7 plus package C-states for exactly that
  window (`Last halt C-state percent`, `Last halt TSC ticks`).

## 0.1.5 (unreleased)

- Read MSR 0xE2 (`PKG_CST_CONFIG_CONTROL`) at start and at each sleep: package
  C-state limit, CFG lock, demotion bits (`PKG_CST_CONFIG_CONTROL`,
  `Last 0xE2 at sleep`).
- Core CC6/CC7 removed from the meter (per-core MSRs; the sleep and wake
  actions may run on different cores, which produced garbage).

## 0.1.4 (unreleased)

- **Fix:** MSRs are only read on a whitelist of Intel client models (Haswell-ULT
  to Meteor Lake); 0.1.2/0.1.3 read MSR 0x632 on any family-6 CPU, which
  panics CPUs without it.
- C-state meter: PC2/3/6/7/8/9/10 and core CC6/CC7 share of each sleep
  (`Last C-state percent`); `-s0ixnocst` disables it. Replaces the PC10-only
  properties.

## 0.1.3 (unreleased)

- `s0ixfn=<mask>` boot-arg: only run the listed `_DSM` functions (bisecting
  wake problems), shown as `DSM function filter`. `-s0ixdbg` logs each call.

## 0.1.2 (unreleased)

- Package C10 meter (Intel MSR 0x632 vs TSC, GenuineIntel family 6 with LPIT
  only; `-s0ixnopc10` disables it): `Last PC10 percent`, `Last TSC ticks`.
  `s0ix-status.sh` computes sleep length, PC10 % and S0ix % from them.
- `Residency counter address` now shows the LPIT physical address (the
  map's address was IOMMU-translated with VT-d on); new `Residency counter at
  start` / `at wake` show the raw counter.
- `sleep-power-test.sh`: survives SSH drops (ignores HUP), writes
  `sleep-power-<date>.log`, warns on runs under 10 min, prints the kext's
  residency.
- `s0ix-status.sh`: kernel log through the unified log (IOLog does not reach
  `dmesg` on Tahoe).

## 0.1.1 (unreleased)

- Meter: read LPIT through `IOACPIPlatformExpert::getACPITableData()` (Tahoe
  does not publish an "ACPI Tables" registry property); the property lookup
  stays as a fallback.
- New properties `LPIT source` / `LPIT status` explain a disabled meter.
- `s0ix-status.sh`: kernel log through `dmesg` (run with sudo).
- CI: `kextlibs` symbol check skipped (notice) on runners without x86_64 KPI
  libraries; `actions/checkout@v5`.

## 0.1.0 (unreleased)

- First kext: binds to any `PNP0D80` LPS0 device, probes Intel / Microsoft /
  AMD LPS0 `_DSM` masks, calls display-off/entry and exit/display-on from
  `IOPlatformSleepAction` / `IOPlatformWakeAction` on Deep Idle sleeps only.
- Built-in SLP_S0 residency meter from ACPI LPIT, published in the IORegistry.
- Boot-args `-s0ixoff`, `-s0ixnodsm`, `-s0ixdbg`.
- `SSDT-DEEPIDLE` enables macOS Deep Idle (AppleACPIPlatform `LPS0`/`LXEN`).
- GitHub Actions: privacy scan, ShellCheck, iasl, kext build + symbol check,
  release on tag.
