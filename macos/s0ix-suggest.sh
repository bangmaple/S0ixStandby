#!/bin/bash
# s0ix-suggest.sh — suggestions for what keeps this machine out of PC10 /
# SLP_S0 / S0i3.0, from S0ixStandby's properties, the boot-args, the loaded
# kexts and the PCI devices. Read-only. Also run at the end of s0ix-status.sh.
# Every line is a hint from what worked on other machines (README, FINDINGS),
# not a verdict: test one change at a time.
#   ./macos/s0ix-suggest.sh           text
#   ./macos/s0ix-suggest.sh --json    JSON for the S0ixStandby app:
#     {"suggestions":[{"id":1,"text":"…","more":["…"]}],"already_set":["…"]}
# Offline / testing: S0IX_IOREG=<ioreg -rd1 -c S0ixStandby -w0 output>,
# S0IX_PCI=<ioreg -rc IOPCIDevice -w0 -d1 -l output>, S0IX_BOOTARGS="...",
# S0IX_KEXTS=<kextstat output>, S0IX_NVRAM="..." (nvram boot-args),
# S0IX_LATEST=x.y.z (skip the GitHub lookup).
# Network: one request to api.github.com for the latest release tag (3 s
# timeout, skipped when offline). It sends nothing about this machine;
# S0IX_NO_NET=1 turns it off.
set -u

if [ -n "${S0IX_IOREG:-}" ]; then P=$(cat "$S0IX_IOREG"); else P=$(ioreg -rd1 -c S0ixStandby -w0 2>/dev/null); fi
if [ -n "${S0IX_PCI:-}" ]; then PCI=$(cat "$S0IX_PCI"); else PCI=$(ioreg -rc IOPCIDevice -w0 -d1 -l 2>/dev/null); fi
P=${P//$'\r'/}; PCI=${PCI//$'\r'/}
BA=${S0IX_BOOTARGS-$(sysctl -n kern.bootargs 2>/dev/null)}
# NVRAM boot-args: what the next boot gets unless OpenCore replaces them.
NV=${S0IX_NVRAM-$(nvram boot-args 2>/dev/null | cut -f2-)}
if [ -n "${S0IX_KEXTS:-}" ]; then KX=$(cat "$S0IX_KEXTS"); else KX=$(kextstat 2>/dev/null || kmutil showloaded 2>/dev/null); fi

JSON=0; [ "${1:-}" = "--json" ] && JSON=1
N=0; ITEMS=()
jesc() { local s=$1; s=${s//\\/\\\\}; s=${s//\"/\\\"}; s=${s//$'\t'/\\t}; printf '%s' "$s"; }
say() {
	N=$((N + 1))
	if [ $JSON -eq 1 ]; then
		local first=$1 more="" l; shift
		for l in "$@"; do more="$more${more:+,}\"$(jesc "$l")\""; done
		ITEMS+=("{\"id\":$N,\"text\":\"$(jesc "$first")\",\"more\":[$more]}")
	else
		printf '%2d. %s\n' "$N" "$1"; shift; for l in "$@"; do printf '    %s\n' "$l"; done
	fi
}
# Print the result and stop (every exit goes through here).
finish() {
	local set
	set=$(printf '%s\n' ${BA:-} | grep -E '^-?s0ix' | tr '\n' ' ')
	if [ $JSON -eq 1 ]; then
		local a="" f
		for f in $set; do a="$a${a:+,}\"$(jesc "$f")\""; done
		local IFS=,
		printf '{"suggestions":[%s],"already_set":[%s]}\n' "${ITEMS[*]}" "$a"
	else
		[ $N -eq 0 ] && echo " (nothing to suggest: CPU, package and SLP_S0 look fine)"
		[ -n "${set// /}" ] && echo "Already set this boot (not suggested again): ${set% }"
	fi
	exit 0
}
prop() { printf '%s\n' "$P" | grep -m1 "\"$1\" = " | sed -E 's/^[^=]*= //; s/^"//; s/"$//'; }
arg() { printf ' %s ' "$BA" | grep -q -- " $1[ =]"; }       # boot-arg present?
kext() { printf '%s\n' "$KX" | grep -qiE "$1"; }
num() { printf '%s' "$1" | grep -oE "\"$2\"=[0-9]+" | grep -oE '[0-9]+$'; }

[ $JSON -eq 0 ] && echo "== Suggestions (hints from other machines, not a verdict; one change at a time)"

# --- Versions: loaded kext, these scripts, latest release ----------------------
vnum() { printf '%s' "$1" | grep -oE '^v?[0-9]+(\.[0-9]+)*' | sed 's/^v//'; }   # 0.7.2-3-gabc -> 0.7.2
vcmp() { awk -v a="$1" -v b="$2" 'BEGIN{n=split(a,x,".");m=split(b,y,".");k=(n>m?n:m)
	for(i=1;i<=k;i++){if((x[i]+0)<(y[i]+0)){print -1;exit}if((x[i]+0)>(y[i]+0)){print 1;exit}}print 0}'; }
HERE=$(cd "$(dirname "$0")" && pwd)
KV=$(vnum "$(printf '%s\n' "$KX" | grep -m1 'com.labrouss.S0ixStandby' | grep -oE '\(([0-9][^)]*)\)' | tr -d '()')")
SV=$(vnum "$(cat "$HERE/../VERSION" 2>/dev/null)")
if [ -n "${S0IX_LATEST+x}" ]; then LV=$(vnum "$S0IX_LATEST")
elif [ -z "${S0IX_NO_NET:-}" ]; then
	LV=$(vnum "$(curl -fsS -m 3 https://api.github.com/repos/labrouss/S0ixStandby/releases/latest 2>/dev/null \
	      | grep -m1 '"tag_name"' | sed -E 's/.*"tag_name": *"([^"]+)".*/\1/')")
else LV=""; fi
if [ -n "$KV" ] && [ -n "$SV" ]; then
	case $(vcmp "$KV" "$SV") in
	-1) say "The loaded kext is $KV, these scripts are $SV: some checks read properties only a newer kext has," \
	        "so lines can be missing. Install the S0ixStandby.kext that matches the scripts." ;;
	1)  say "The loaded kext is $KV, these scripts are $SV: update the scripts (git pull, or the source of the same release)." ;;
	esac
fi
if [ -n "$KV" ] && [ -n "$LV" ] && [ "$(vcmp "$KV" "$LV")" = "-1" ]; then
	say "S0ixStandby $LV is out (this machine runs $KV): https://github.com/labrouss/S0ixStandby/releases"
fi
if [ -z "$P" ]; then say "S0ixStandby isn't loaded: check the kext is in config.plist and that a PNP0D80 device exists (ioreg -c S0ixStandby empty → SSDT-PEPFWD)."; finish; fi

# PCI devices: "bus:dev:fn vendor:device class parent" (ioreg little-endian
# data; parent = the upstream port's "dev:fn" from acpi-path, or "-").
DEVS=$(printf '%s\n' "$PCI" | awk '
	function le(h,   r,i) { r=""; for (i=length(h)-1; i>0; i-=2) r = r substr(h,i,2); return r }
	function out() { if (v!="") print loc, v ":" d, c, (par=="" ? "-" : par) }
	/\+-o / { out(); v=d=c=loc=par="" }
	/"acpi-path" = "/ { n=split($0,seg,"/"); if (n>=2) { s=seg[n-1]; i=index(s,"@"); if (i>0) { h=substr(s,i+1); sub(/[^0-9a-fA-F].*/,"",h); x=0; for (k=1;k<=length(h);k++) x=x*16+index("0123456789abcdef",tolower(substr(h,k,1)))-1; if (x>0) par=int(x/65536) ":" (x%65536) } } }
	/"vendor-id" = </ { match($0,/<[0-9a-f]+>/); v=substr(le(substr($0,RSTART+1,RLENGTH-2)),5,4) }
	/"device-id" = </ { match($0,/<[0-9a-f]+>/); d=substr(le(substr($0,RSTART+1,RLENGTH-2)),5,4) }
	/"class-code" = </ { match($0,/<[0-9a-f]+>/); c=substr(le(substr($0,RSTART+1,RLENGTH-2)),3,6) }
	/"pcidebug" = "/ { match($0,/"[0-9]+:[0-9]+:[0-9]+/); loc=substr($0,RSTART+1,RLENGTH-1) }
	END { out() }')
has_dev() { printf '%s\n' "$DEVS" | grep -qiE "$1"; }       # regex on "loc vid:did class parent"
# Root ports of a PCH PCIe group (Linux pmc_core: SPA/SPB = 00:1c.0-3/4-7,
# SPC/SPD = 00:1d.0-3/4-7, SPE/SPF = 00:1b.0-3/4-7) and what sits behind them.
sp_ports() {
	local dev lo
	case "$1" in SPA) dev=28 lo=0;; SPB) dev=28 lo=4;; SPC) dev=29 lo=0;; SPD) dev=29 lo=4;; SPE) dev=27 lo=0;; SPF) dev=27 lo=4;; *) return;; esac
	printf '%s\n' "$DEVS" | awk -v dev="$dev" -v lo="$lo" '
		{ split($1,a,":"); kids[$4] = kids[$4] (kids[$4]=="" ? "" : ", ") $2 (substr($3,1,4)=="0108" ? " (NVMe)" : "") }
		{ split($1,a,":"); if (a[1]==0 && a[2]==dev && a[3]>=lo && a[3]<lo+4 && substr($3,1,4)=="0604") ports[a[2] ":" a[3]]=1 }
		END { for (p in ports) { split(p,b,":"); printf "00:%02x.%d -> %s\n", b[1], b[2], (kids[p]=="" ? "nothing" : kids[p]) } }' | sort
}

# Running boot vs NVRAM: suggestions follow this boot; a difference means a
# change made since boot (sudo nvram ...) that isn't active yet, or one that
# OpenCore will replace at the next boot (NVRAM > Delete lists boot-args).
if [ -n "$BA" ] && [ -n "$NV" ]; then
	only_nv=$(comm -13 <(printf '%s\n' $BA | sort -u) <(printf '%s\n' $NV | sort -u) | tr '\n' ' ')
	only_ba=$(comm -23 <(printf '%s\n' $BA | sort -u) <(printf '%s\n' $NV | sort -u) | tr '\n' ' ')
	if [ -n "${only_nv// /}${only_ba// /}" ]; then
		L=("The boot-args in NVRAM differ from the ones this boot used (suggestions below follow this boot).")
		[ -n "${only_nv// /}" ] && L+=("In NVRAM, not active yet: ${only_nv% }")
		[ -n "${only_ba// /}" ] && L+=("Active now, not in NVRAM: ${only_ba% }")
		L+=("Reboot to apply. With OpenCore, config.plist NVRAM > Add (7C436110-…-boot-args) is what normally")
		L+=("ends up here: if NVRAM > Delete lists boot-args, a change made with 'sudo nvram' is replaced at boot.")
		say "${L[@]}"
	fi
fi

HALT=$(prop "Last halt C-state percent"); [ -z "$HALT" ] && HALT=$(prop "Last C-state percent")
CC7=$(num "$HALT" "CC7 \\(boot core\\)"); CC6=$(num "$HALT" "CC6 \\(boot core\\)"); PC10=$(num "$HALT" "PC10")
RES=$(prop "Last residency us"); LPM=$(prop "Last LPM substates")
BLK=$(prop "Last SLP_S0 blockers at halt" | tr -d '()"' | tr ',' ' ')
WIFI=$(prop "Wi-Fi driver"); LAN=$(prop "LAN PCI PM"); ISH=$(prop "ISH PCI PM")
DISP=$(prop "Display power at sleep"); HPET=$(prop "HPET comparator fix"); PM1=$(prop "PM1_EN during halt")
REPORT=$(prop "SLP_S0 blocker report"); MODEL=$(prop "CPU model")

if [ -z "$HALT" ]; then
	say "No sleep measured since boot: sleep for a few minutes (pmset sleepnow), wake, and run this again."
	finish
fi
SLP=0; [ -n "$RES" ] && [ "$RES" -gt 0 ] 2>/dev/null && SLP=1
# Sleep length from the TSC: under a minute, entry and exit dominate the
# percentages, so the PC10 hints below would read too much into them.
TSC=$(prop "Last TSC ticks"); TSCF=$(sysctl -n machdep.tsc.frequency 2>/dev/null)
SECS=""; [ -n "$TSC" ] && [ -n "$TSCF" ] && [ "$TSCF" -gt 0 ] 2>/dev/null && SECS=$(( TSC / TSCF ))
SHORT=0
if [ -n "$SECS" ] && [ "$SECS" -lt 60 ]; then
	SHORT=1
	say "The last sleep lasted only ${SECS} s (woken by: $(prop "Last wake source")). Under a minute, entering and leaving" \
	    "the sleep weigh too much in the PC10 / SLP_S0 percentages: sleep at least 4 minutes (pmset relative wake 240; pmset sleepnow)" \
	    "before comparing. The package hints are skipped for this sleep."
fi

# --- CPU / package -----------------------------------------------------------
if [ -n "$CC7" ] && [ -n "$CC6" ] && [ "$CC7" -eq 0 ] && [ "$CC6" -ge 50 ]; then
	say "The boot core stopped at C6 (CC7 0 %): XCPM didn't ask for C7, so the package can't reach PC10." \
	    "Use the Ice Lake CPUID spoof (Cpuid1Data E5060700 00000000 00000000 00000000) on Tiger/Alder/Raptor Lake." \
	    "docs/SETUP.md \"CPUID spoof and Deep Idle\"."
fi
if [ "$SHORT" -eq 0 ] && [ -n "$PC10" ] && [ "$PC10" -lt 90 ]; then
	W1=$(printf '%s' "$DISP" | grep -oE 'PWR_WELL_CTL1 0x[0-9a-f]+' | grep -oE '0x[0-9a-f]+$')
	W2=$(printf '%s' "$DISP" | grep -oE 'CTL2 0x[0-9a-f]+' | grep -oE '0x[0-9a-f]+$')
	if [ -n "$W1$W2" ] && [ $(( ${W1:-0} | ${W2:-0} )) -ne 0 ]; then
		say "PC10 only ${PC10} %: the display power wells were still on at sleep (CTL1 ${W1:-?}, CTL2 ${W2:-?})." \
		    "That's for the display driver: WhateverXe with the display sleep wells patch (-wex-d13-sleep-wells, #299)," \
		    "or with NootedGreen the eDP / DMC / HPD steps from #7. docs/SETUP.md \"Recommended setup\"."
	elif arg -s0ixpcidump; then
		say "PC10 only ${PC10} % with -s0ixpcidump set: that flag can itself keep the package shallow (E16: PC3 with it, PC10 99 % without, #14)." \
		    "Compare a sleep without it first; if PC10 recovers, narrow it down with -s0ixpcidump s0ixpcidumpmask=1, =2, =4 (BOOT-ARGS)."
	else
		say "PC10 only ${PC10} %: something keeps the package shallow (display, a PCIe link without L1.2, an LTR)." \
		    "Check \"Display power at sleep\", and boot once with -s0ixpcidump for the link and LTR sections."
	fi
	# Devices without a driver stay in D0 without -s0ixd3. On Alder/Raptor Lake
	# the CPU-side ones (IPU 00:05.0, GNA 00:08.0, DPTF 00:04.0, VMD 00:0e.0,
	# Type-C xHCI / TBT DMA 00:0d.x) can hold the package out of PC6+ without
	# showing in the PCH blocker list (#28).
	if ! arg -s0ixd3; then
		say "PCI devices without a macOS driver stay in D0 through the sleep: add -s0ixd3." \
		    "On Alder/Raptor Lake the CPU-side ones (IPU, GNA, DPTF, VMD, Type-C xHCI / Thunderbolt DMA) can keep" \
		    "the package at PC2/PC3 without appearing in the PCH blocker list."
	fi
fi
if printf '%s' "$HPET" | grep -q 'can keep SLP_S0 at 0'; then
	say "HPET comparator fix is off and a stopped HPET has comparator == counter: that keeps SLP_S0 at 0 even at PC10." \
	    "Remove -s0ixnohpetfix."
fi

# --- Wi-Fi (also checked when it isn't listed: itlwm blocks SLP_S0 on CNVi) ---
WIFI_ITLWM=0
if printf '%s' "$WIFI" | grep -qiE '(^|[^a-z])itlwm' || { [ -z "$WIFI" ] && kext 'zxystd\.itlwm'; }; then WIFI_ITLWM=1; fi
if [ $WIFI_ITLWM -eq 1 ]; then
	say "Wi-Fi uses itlwm: its power-off doesn't stop the card's firmware, which holds the CNVi and keeps SLP_S0 at 0" \
	    "(LPM_STATUS_3[8] → 0[30]). Switch to AirportItlwm or ForbiddenItlwm, with -s0ixwifipm (#19, #9)."
elif has_dev ' 8086:[0-9a-f]{4} 0280' && ! arg -s0ixwifipm; then
	say "Intel Wi-Fi without -s0ixwifipm: add it so the card is put in D3 for sleep."
fi

# --- PCH blocks still powered at the halt -----------------------------------
ctx="blocks SLP_S0"; [ $SLP -eq 1 ] && ctx="still on at the halt (SLP_S0 was reached; matters only for a deeper substate)"
S0I3_EN=0; LE=$(printf '%s' "$LPM" | grep -oE 'LPM_EN 0x[0-9a-f]+' | grep -oE '0x[0-9a-f]+$')
[ -n "$LE" ] && [ $(( LE & 0x8 )) -ne 0 ] && S0I3_EN=1
S0I3=$(printf '%s' "$LPM" | grep -oE 'S0i3\.0 [0-9.]+' | grep -oE '[0-9.]+$')
if [ $SLP -eq 1 ] && { [ $S0I3_EN -eq 0 ] || awk -v s="${S0I3:-0}" 'BEGIN{exit !(s>0)}'; }; then
	BLK=""     # SLP_S0 reached and no deeper substate missing: nothing to chase
elif [ "$SHORT" -eq 1 ] && [ -n "$BLK" ]; then
	BLK=""     # too short to judge: the short-sleep hint already says so
elif [ -n "$PC10" ] && [ "$PC10" -lt 90 ] && [ -n "$BLK" ]; then
	say "PCH blocks still on at the halt ($(echo $BLK | tr ' ' ',')) are skipped until the package reaches PC10: fix the above first."
	BLK=""
fi
# ISH not ready yet when the last sleep started (s0ixishdelay): it can't be
# suspended then, which on Tiger Lake keeps the package out of S0i3.0.
RLOG=$(prop "Recent log" | sed 's/^(//; s/)$//; s/","/\n/g; s/"//g')
T_SLEEP=$(printf '%s\n' "$RLOG" | grep -E '^[0-9.]+ sleep: type' | tail -1 | cut -d' ' -f1)
T_ISH=$(printf '%s\n' "$RLOG" | grep -E '^[0-9.]+ ISH .*: ready' | tail -1 | cut -d' ' -f1)
if arg -s0ixishpm && [ -n "$T_SLEEP" ] && { [ $SLP -eq 0 ] || { [ $S0I3_EN -eq 1 ] && ! awk -v s="${S0I3:-0}" 'BEGIN{exit !(s>0)}'; }; }; then
	# The log keeps only recent entries: without a "ready" line, go by the state now.
	if { [ -n "$T_ISH" ] && awk -v a="$T_ISH" -v b="$T_SLEEP" 'BEGIN{exit !(a>b)}'; } || \
	   { [ -z "$T_ISH" ] && printf '%s' "$ISH" | grep -qi pending; }; then
		say "The last sleep started ${T_SLEEP} s after boot, before the ISH was ready${T_ISH:+ (at ${T_ISH} s)}: it couldn't be" \
		    "suspended, which can keep the package out of S0i3.0. Wait until \"ISH PCI PM\" shows ready, then sleep again."
		[ $SLP -eq 1 ] && BLK=""     # that explains the missing S0i3.0: don't chase the rest
	fi
fi

done_sp=0; done_hda=0; other=""
for b in $BLK; do
	case "$b" in
	CNVI)
		[ $WIFI_ITLWM -eq 1 ] && continue
		if ! arg -s0ixwifipm; then say "CNVI $ctx: add -s0ixwifipm."
		else say "CNVI $ctx. Wi-Fi is already set up as recommended (AirportItlwm-type driver, -s0ixwifipm set): nothing to change there." \
		         "The CNVi also carries Bluetooth (USB). On two Raptor Lake laptops CNVI stayed listed while S0i2.0 was reached," \
		         "so it may not be the real blocker."; fi ;;
	GBE)
		if ! arg -s0ixlanpm && ! arg -s0ixlans0ix; then
			say "GBE $ctx: the Intel Ethernet controller isn't gated. Add -s0ixlanpm -s0ixlans0ix (I219 S0ix flow)."
		elif printf '%s' "$LAN" | grep -q 'ADP+' && ! arg -s0ixlanulp; then
			say "GBE $ctx with the I219 ADP+ flow: add -s0ixlanulp (PHY ULP through the ME; GBE_PG on the Latitude 5540, #9)."
		elif prop "LAN PCI power state" | grep -q 'PHY not reachable' && ! arg -s0ixlanphyreach; then
			say "GBE $ctx: the I219 S0ix entry was skipped because its PHY doesn't answer. Try -s0ixlanphyreach" \
			    "(LANPHYPC toggle first, as e1000e does at probe; #14, #7)."
		else say "GBE $ctx although the I219 flow runs: check \"LAN PCI power state\" for a skipped or failed step (#14)."; fi ;;
	HDA_PGD*)
		[ $done_hda -eq 1 ] && continue; done_hda=1
		if ! arg -s0ixhdapm; then say "$b $ctx: add -s0ixhdapm (audio controller clock and power gating)."
		elif printf ' %s ' "$BA" | grep -q ' s0ixhdapg=0 '; then
			say "HDA power domains $ctx with s0ixhdapg=0, which turns the controller's power gating off (PGCTL 0)." \
			    "Try without s0ixhdapg=0 (keep -s0ixhdapm), then check audio after wake. Tiger Lake needed it; other platforms may not."
		fi ;;
	ISH)
		if ! arg -s0ixishpm; then say "ISH $ctx: add -s0ixishpm s0ixishdelay=240 (ISHTP suspend for the sensor hub)."
		elif printf '%s' "$ISH" | grep -qi pending; then say "ISH $ctx and \"ISH PCI PM\" was still pending: wait until it shows ready before sleeping."
		fi ;;
	XHCI)
		BT=""; kext 'IntelBluetooth|BlueToolFixup' && BT=" (Intel Bluetooth kexts are loaded)"
		say "XHCI $ctx: a USB device isn't suspended. Usually Bluetooth${BT}, the camera or the fingerprint reader." \
		    "Test: turn them off in the BIOS for one sleep and see if XHCI drops off the list." ;;
	SPA|SPB|SPC|SPD|SPE|SPF)
		PORTS=$(sp_ports "$b")
		if [ -z "$PORTS" ]; then
			say "$b $ctx, but macOS shows no root port of this group: the firmware likely enables a port for hardware" \
			    "that is off or absent (WWAN, card reader, Thunderbolt). Look for such options in the BIOS and disable unused ones."
			continue
		fi
		L=("$b $ctx: a PCIe root-port group with a link that isn't in L1.2 or a device that isn't in D3. In this group:")
		while IFS= read -r l; do L+=("  $l"); done <<< "$PORTS"
		[ $done_sp -eq 1 ] && { say "${L[@]}"; continue; }; done_sp=1
		has_dev ' 10ec:522a' && ! arg -s0ixrtsxpm && L+=("RTS522A card reader found: add -s0ixrtsxpm.")
		has_dev ' 10ec:524a' && ! arg -s0ixrtsxpm && L+=("RTS524A card reader found: add -s0ixrtsxpm.")
		has_dev ' 10ec:525a' && ! arg -s0ixrtsxpm && L+=("RTS525A card reader found: add -s0ixrtsxpm.")
		has_dev ' 17a0:9755' && L+=("GL9755 card reader found: keep AppleSDXC for it, don't exclude it (#9: SPC cleared with its own driver).")
		arg -s0ixd3 || L+=("Devices without a driver: -s0ixd3.")
		arg -s0ixl12 || L+=("Links whose endpoint sits in D3hot reach L1.2 only with -s0ixl12.")
		arg -s0ixpcidump || L+=("Boot once with -s0ixpcidump to see each link's D-state, ASPM and L1SS.")
		say "${L[@]}" ;;
	SATA)
		SL=$(prop "SATA link PM")
		if [ -z "$SL" ]; then
			say "SATA $ctx: an AHCI link or disk isn't idle. If there is no SATA disk, turn SATA off in the BIOS for a test." \
			    "With a SATA disk, boot once with -s0ixpcidump (unless set): \"SATA link PM\" then shows each port's link state at the halt."
		elif printf '%s' "$SL" | grep -q 'halt DevSleep' && arg -s0ixsatad3; then
			say "SATA $ctx although the port was in DevSleep at the halt: compare with the BIOS requirement table (FINDINGS §17)."
		elif printf '%s' "$SL" | grep -q 'halt Partial' && printf '%s' "$SL" | grep -q 'DSP 1' && ! arg -s0ixsataslumber; then
			say "SATA $ctx: the port stayed in Partial at the halt, and DevSleep (wired: DSP 1) is entered from Slumber only." \
			    "Try -s0ixsataslumber (experimental): Slumber for the sleep, as Linux's min_power policy, so DevSleep can follow (#30)."
		elif printf '%s' "$SL" | grep -q 'halt Slumber' && printf '%s' "$SL" | grep -q 'DSP 1' && ! arg -s0ixsatadevslp; then
			say "SATA $ctx: the port stayed in Slumber at the halt; aggressive DevSleep didn't fire." \
			    "Try -s0ixsatadevslp (experimental: DevSleep requested at sleep), then add -s0ixsatad3 (controller in D3hot) (#30). Check the SSD supports DevSleep first (smartctl -x)."
		elif printf '%s' "$SL" | grep -q 'halt DevSleep\|halt Slumber' && ! arg -s0ixsatad3; then
			say "SATA $ctx with the link idle at the halt: try -s0ixsatad3 (experimental), which puts the AHCI controller in D3hot for the sleep (#30)."
		else
			say "SATA $ctx: the port wasn't in DevSleep at the halt (see \"SATA link PM\" and \"SATA Slumber\"). Linux enables DevSleep for S0ix" \
			    "on such platforms; without it SATA blocks SLP_S0 (#30). If there is no SATA disk, turn SATA off in the BIOS."
		fi ;;
	LPSS)
		L=("LPSS $ctx: an I2C/UART/SPI controller is on, usually the I2C touchpad or touchscreen.")
		D0=$(prop "PCIe link PM at sleep" | sed 's/^(//; s/)$//; s/","/\n/g; s/"//g' | grep -E '^00:(15|19|1e)\.[0-9] [^,]* D0' | awk '{print $1}' | tr '\n' ' ')
		[ -n "${D0// /}" ] && L+=("Still in D0 at the sleep: ${D0% } (00:15.x / 00:19.x are the I2C controllers).")
		if arg -s0ixlpssd3; then
			L+=("-s0ixlpssd3 is set: see 'LPSS PCI power state' for what was in D3hot during the halt.")
		else
			kext 'VoodooI2C' && L+=("VoodooI2C is loaded, so -s0ixd3 skips its controller: try -s0ixlpssd3 (experimental) for D3hot during the halt.")
		fi
		[ -z "${D0// /}" ] && ! arg -s0ixpcidump && L+=("Boot once with -s0ixpcidump to see which controller stays in D0.")
		say "${L[@]}" ;;
	SDX|EMMC) say "$b $ctx: the SD/eMMC controller. Give it its driver, or -s0ixd3 if it has none." ;;
	CSE)
		# The CSME stays powered. Intel PTT (firmware TPM) runs on it, and
		# macOS never releases the TPM's locality as Linux tpm_crb does (#22).
		TPM=$(prop "TPM CRB")
		if printf '%s' "$TPM" | grep -q -e 'TPM2 table' -e '-s0ixtpmidle at start'; then
			if arg -s0ixtpmidle; then
				say "CSE $ctx with -s0ixtpmidle set: check \"TPM CRB\" (locality relinquished? TPM idle?)." \
				    "If it reports both and CSE stays, disable PTT in the BIOS once to see whether the TPM is the cause."
			else
				say "CSE $ctx: the CSME stays powered. A firmware TPM (Intel PTT) runs on it, and macOS never releases it (#22)." \
				    "On a macOS-only machine, disable PTT (\"Intel Platform Trust Technology\" / \"Security Chip\") in the BIOS." \
				    "To keep it (BitLocker, Windows Hello), try -s0ixtpmidle (experimental)."
			fi
		else
			say "CSE $ctx: the CSME stays powered, and there is no firmware TPM (TPM2 table) to release. Compare with the BIOS requirement table (FINDINGS §17)."
		fi ;;
	*) other="$other $b" ;;
	esac
done
other=$(printf '%s' "$other" | tr ' ' '\n' | grep -vE -e '^(CSE|CSME_.*|PMC|OPI-DMI|SPI/eSPI|P2SB|PSF[0-9]|SBR[0-9]|Fuse|NPK_.*|EXI|SMB|LPC|USB3_OTG|RES_.*)$' -e '^$' | tr '\n' ' ')
[ -n "${other// /}" ] && say "Also listed:${other% }. No specific hint; compare with the BIOS requirement table (FINDINGS §17)."

if [ $SLP -eq 0 ] && [ -n "$PC10" ] && [ "$PC10" -ge 90 ]; then
	if [ -z "$REPORT" ] || [ "$REPORT" = "unavailable" ]; then
		say "PC10 ${PC10} % but no SLP_S0, and no blocker list for this CPU (model ${MODEL:-?})." \
		    "If Linux runs on this machine, compare its pmc_core substate_requirements with the macOS halt snapshot (FINDINGS §17)."
	fi
	if ! printf '%s' "$(prop "Power button")" | grep -q 'LOW_POWER_S0_IDLE yes'; then
		say "The FADT doesn't set LOW_POWER_S0_IDLE: the BIOS may be in S3 (\"Linux\") sleep mode. Choose Modern Standby /" \
		    "\"Windows\" sleep in the BIOS; without it the PMC isn't set up for S0ix."
	fi
	has_dev ' 8086:[0-9a-f]{4} 0200' && ! arg -s0ixlanpm && ! printf '%s' "$BLK" | grep -q GBE && \
		say "An Intel Ethernet controller is present and not managed: try -s0ixlanpm -s0ixlans0ix."
	has_dev '0:31:3 8086' && ! arg -s0ixhdapm && [ $done_hda -eq 0 ] && \
		say "Intel HDA present without -s0ixhdapm: try -s0ixhdapm s0ixhdapg=0."
fi

# --- Wake ---------------------------------------------------------------------
if printf '%s' "$PM1" | grep -q 'PWRBTN_EN OFF' && ! printf '%s' "$PM1" | grep -q 'by -s0ixpwrbtnwake'; then
	say "PWRBTN_EN is off during the halt: if the power button doesn't wake it, add -s0ixpwrbtnwake."
fi
LIDD=$(prop "Lid device"); ARM=$(prop "Wake GPEs armed during halt")
if [ -n "$LIDD" ] && [ -n "$ARM" ] && printf '%s' "$LIDD" | grep -q 'PRW0 none'; then
	LG=$(printf '%s' "$LIDD" | grep -oE '_PRW GPE 0x[0-9a-fA-F]+' | grep -oE '0x[0-9a-fA-F]+')
	if ! printf '%s' "$ARM" | grep -qiE "GPE ${LG:-none}([^0-9a-f]|$)|\\(EC\\)"; then
		if [ -n "$LG" ]; then W="its _PRW GPE $LG isn't armed for Deep Idle"; else W="it has no _PRW, so macOS arms no GPE for it"; fi
		say "Lid ${LIDD%%:*}: $W. If opening the lid doesn't wake it, run macos/wake-ssdt-gen.sh."
	fi
fi

finish
