# Setup

How to set S0ixStandby up for deep sleep: the CPUID spoof, the recommended
setups per platform, and how each wake source works. Install steps and the
quick start are in the [README](../README.md); every boot-arg is in
[BOOT-ARGS](BOOT-ARGS.md), machine reports in [PLATFORMS](PLATFORMS.md).

## CPUID spoof and Deep Idle

XCPM, macOS's CPU power management, takes its idle states (the MWAIT hints
for core C6/C7/C8/C10) from the table of the CPU model that `Cpuid1Data`
says it is. For Deep Idle that table has to offer the **deep core states
your real CPU supports**; a spoof that only works for booting can cap the
core at C6, and then the package can't go past PC6 (often PC2) and SLP_S0
stays 0, whatever the PCH does. The closest generation by name isn't
always the right one: what counts is the idle-state table.

| Real CPU | Spoof | Deep Idle result |
|---|---|---|
| Tiger Lake | **Ice Lake** `0x706E5` (`Cpuid1Data` `E5060700 00000000 00000000 00000000`) | core CC7 99 %, package C10 99 % (HP 840 G8) |
| Tiger Lake | Coffee Lake `0x906EA` | core stops at **C6** (CC7 0 %), package never below PC6 (FINDINGS §5) |
| Raptor Lake-U | **Ice Lake** `0x706E5` (Dell Latitude 5540, i5-1335U: `Cpuid1Data` `E5060700 00008000 00000000 00000000`, mask `FFFFFFFF 0000FF00 00000000 00000000`) | core CC7 99 %, package **PC10 99 %**, then SLP_S0 / S0i2.0 with the I219 ULP flow ([#9](https://github.com/labrouss/S0ixStandby/issues/9)) |
| Raptor Lake-U | Comet Lake `0xA0655` | core stops at **C6** (CC7 0 %), package **PC2 99 %** (same machine) |
| Raptor Lake-H/P | **Ice Lake** `0x706E5` (Huawei MateBook 16s 2023, i9-13900H, `Cpuid1Data` `E5060700 00000000 00000000 00000000`) | CC7 99 %, **PC10 99 %**, S0i3.0 ~98 %; with Comet Lake CC6 / PC2 99 % ([#25](https://github.com/labrouss/S0ixStandby/issues/25)) |
| Alder Lake, other Raptor Lake | not settled yet; Ice Lake is the first to try | please report your spoof with a `s0ix-status.sh` output |

Check after one sleep: `s0ix-status.sh` → `Halt window on the boot CPU` must
show **CC7** (not only CC6) for the boot core, and it prints a note when the
core stayed in C6; XCPM's own view is `sysctl machdep.xcpm.deep_idle_last_stats`.

## Recommended setup (Tiger Lake + WhateverXe)

What the 840 G8 runs for its stable results (scripted sleep loops of 10–20
rounds on battery and on AC, 98 dark wakes in 29.5 h on AC, 19.3 h on battery
at 0.62 %/h, S0i3.0 97 %, clean wakes):

| | |
|---|---|
| WhateverXe | a build with the retained-CSB fix from [WhateverXe #203](https://github.com/b00t0x/WhateverXe/issues/203) (until it is merged: branch `tgl-s0-csb-0.8.7` of `labrouss/WhateverXe`, the fix rebased on 0.8.7 with 91270's stack reductions, built by its CI; `tgl-s0-csb-89ee0b8-stack` for 0.8.6), boot-arg `-wex-tgl-s0-csb-resync` |
| S0ixStandby | 0.6.x, defaults (no `-s0ixnogpureset` needed) plus `-s0ixishpm s0ixishdelay=240` (S0i3.0), `-s0ixhdapm s0ixhdapg=0`, `-s0ixwifipm` |
| DeepIdleInputWake | optional, for keyboard wake (1.1.1 or later) |
| Other boot-args | `-nodisplaysleepDC6` (WhateverXe); on AC `-s0ixacnortc` optional |
| Check | `s0ix-test.sh quick`: `WhateverXe retained-GT hook (TGLS0SleepHookRouted): Yes`, after a wake `GPU reset = skipped: WhateverXe keeps the retained GT`, `S0ix (SLP_S0)` ~99 %, `Last LPM substates` mostly S0i3.0, `ISH … suspend ack=2` |

With a WhateverXe without the fix, keep the default GPU reset; that combination
woke fine but could hang `GFX0()` at a later sleep entry. The runtime GPU stall
under *Known limitations* is a WhateverXe issue independent of sleep.

## Recommended setup (Alder / Raptor Lake + WhateverXe)

From the RPL reports so far (MateBook 16s 2023 [#25](https://github.com/labrouss/S0ixStandby/issues/25), LG gram Style 16 [#23](https://github.com/labrouss/S0ixStandby/pull/23), Dell Latitude 5540 [#9](https://github.com/labrouss/S0ixStandby/issues/9)). Two independent fixes are needed before the package leaves PC2; each alone isn't enough:

| | |
|---|---|
| CPUID spoof | **Ice Lake** `0x706E5` (see [CPUID spoof and Deep Idle](#cpuid-spoof-and-deep-idle)). With Comet Lake the core stops at C6 and the package at PC2 |
| WhateverXe | a build that **releases the display power wells for sleep** (`PWR_WELL_CTL1/2` → 0, DC9): coolchenK's `-wex-d13-sleep-wells` ([WhateverXe #299](https://github.com/b00t0x/WhateverXe/issues/299), on 0.8.7) or brandonedley's `-wex-d13-dc9-pwroff` (branch `bmac/086-s0ix`, 0.8.6). For the CSB at wake, `-wex-s0-csb-resync`, or with #299 its own TGL CSB wake-ordering patch, not both: on a ThinkPad L13 Yoga Gen 4 an older local `-wex-s0-csb-resync` patch together with #299 panicked at wake (`wakeRefs` underflow); #299 alone was clean over 4+ cycles ([#9](https://github.com/labrouss/S0ixStandby/issues/9)). Background: [WhateverXe #286](https://github.com/b00t0x/WhateverXe/issues/286) |
| S0ixStandby | defaults (HPET fix on: it is what unlocks SLP_S0 at PC10), `-s0ixwifipm`, `-s0ixhdapm s0ixhdapg=0`; `-s0ixishpm s0ixishdelay=240` where there is an ISH; per device: `-s0ixd3`, `-s0ixrtsxpm` (RTS522A/524A/525A card reader), `-s0ixlans0ix -s0ixlanulp` (I219 on ADP or newer with ME firmware; `-s0ixlanpm` for other NICs). `s0ixfn=0x198` only if the DPOF latch applies (§13) |
| Card reader | keep its own driver where macOS has one (AppleSDXC for a GL9755): on the Latitude 5540, with AppleSDXC excluded and the reader in D3hot, its root-port controller (`SPC`), the PCIe/USB3.1 Gen2 PLL and the ModPHY core stayed on; with AppleSDXC they cleared. `-s0ixd3` / `-s0ixrtsxpm` are for readers without a driver |
| Devices without a driver | **`-s0ixd3`**. Alder / Raptor Lake leave CPU-side functions without a macOS driver (DPTF 00:04.0, GNA 00:08.0, IPU 00:05.0, VMD 00:0e.0, Type-C xHCI / Thunderbolt DMA 00:0d.x, often the card reader). In D0 they hold the package at **PC2** and don't show in the PCH blocker list: ThinkBook 14 G6 PC2 99 % → PC10 97 % with this flag alone ([#28](https://github.com/labrouss/S0ixStandby/issues/28), FINDINGS §19) |
| Wi-Fi | AirportItlwm or ForbiddenItlwm (stop the adapter for sleep), not itlwm ([#19](https://github.com/labrouss/S0ixStandby/issues/19)). AirportItlwm with `-s0ixwifipm` reaches S0i3.0 on the Raptor Lake CNVi too (#28) |
| DeepIdleInputWake | optional, keyboard / trackpad wake |
| Check | `s0ix-status.sh`: boot core **CC7** in the halt window, `Display power at sleep` with `PWR_WELL_CTL1/2 0x00000000` and DC9, `PC10` ~99 %, then SLP_S0 and `Last LPM substates`. If PC10 is there but SLP_S0 stays 0, compare the latched LPM status with the BIOS requirement table for the enabled substates (FINDINGS §17) |

Firmware TPM: if **CSE** stays on at the halt with SLP_S0 0, disable Intel PTT in the BIOS on a macOS-only machine, or try `-s0ixtpmidle` (FINDINGS §18). Seen on Comet Lake; the CSME works the same way on later platforms.

Results with both fixes: MateBook 16s PC10 99 %, S0i3.0 ~98 %; LG gram PC10 99 %, S0i3.0 97.7 %; Latitude 5540 PC10 97–99 %, and with `-s0ixlans0ix -s0ixlanulp` plus AppleSDXC SLP_S0 / **S0i2.0** 180 s of a 240 s test (its BIOS enables S0i2.0 only), 156 s with Wi-Fi on under ForbiddenItlwm; ThinkPad L13 Yoga Gen 4 PC10 99 %, S0i2.0 254 s of a 260 s sleep (97.8 %) with `-s0ixpwrbtnwake`; ThinkBook 14 G6 (RPL-H) PC10 99 %, SLP_S0 99.4 %, S0i3.0 97 % over 25 min with `-s0ixd3`, the I219 flow (`-s0ixlans0ix -s0ixlanphyreach`) and `-s0ixhdapm s0ixhdapg=0` (#28).

## Waking from Deep Idle: power button, lid, keyboard

| Source | How it wakes | What to use |
|---|---|---|
| Power button, fixed feature (`Power button = fixed feature`) | `PM1_EN.PWRBTN_EN` | nothing (HP 840 G8), or `-s0ixpwrbtnwake` if `PM1_EN during halt` shows it off |
| Power button, control method (`PNP0C0C`) | a GPE from its `_PRW`, which macOS may not arm for S0; on some machines the button also sets the fixed `PWRBTN_STS` | first `-s0ixpwrbtnwake` if `PM1_EN during halt` shows `PWRBTN_EN` off (ThinkPad L13 Yoga Gen 4: a real `PWRBTN` wake, [#9](https://github.com/labrouss/S0ixStandby/issues/9)); otherwise [`SSDT-PBTN-PRW0`](PBTN-PRW0.md), adapted to the machine (Dell Latitude 3420; #9 has the same `_PRW` on a 5540) |
| Lid | usually an EC event | lid device with a `_PRW` macOS doesn't arm: [`SSDT-LID-PRW0`](../acpi/SSDT-LID-PRW0.dsl) (a `PRW0` on the EC's GPE, no rename, no `-s0ixecwake`; ThinkPad L13 Yoga Gen 4, Latitude 7430, [#9](https://github.com/labrouss/S0ixStandby/issues/9)); lid device without `_PRW`: [`SSDT-LIDWAKE`](../acpi/SSDT-LIDWAKE.dsl). `macos/wake-ssdt-gen.sh` picks the case and writes the table for this machine (after one lid test). Either way every EC event can then wake it; not on the 840 G8 |
| Keyboard (PS/2), trackpad (I2C-HID) | IOAPIC interrupts, masked by macOS for the halt | [`DeepIdleInputWake.kext`](../DeepIdleInputWake/README.md); from 1.1 one key or click wakes **fully** (it reports a user wake, as a Mac's platform driver does). A trackpad in VoodooI2C polling mode can't wake |
