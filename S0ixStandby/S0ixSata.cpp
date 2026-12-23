// S0ixSata.cpp — read-only AHCI link state for the SATA blocker (-s0ixpcidump).
//
// On Tiger Lake and later the PMC lists SATA as powered at the halt while an
// AHCI port is not in a deep link state. Linux enables DevSleep for S0ix by
// default on platforms with ACPI LPS0 (libata: min_power_with_partial and
// DEVSLP), since SATA otherwise keeps SLP_S0 at 0 (#30). macOS's AHCI driver
// does ALPM (Partial / Slumber); whether it uses DevSleep here is unknown.
//
// With -s0ixpcidump this reads, for the PCH AHCI controller (class 01 06):
//   CAP, CAP2 (SDS: DevSleep supported, SADM: aggressive DevSleep), GHC, PI
//   per implemented port: PxCMD (ALPE, ASP), PxSSTS (DET, SPD, IPM),
//   PxSCTL (IPM transitions disallowed), PxDEVSLP (ADSE, DSP, DITO, MDAT)
// at the sleep action, at the halt (MMIO only) and when awake again, and
// publishes "SATA link PM". Nothing is written.
//
// -s0ixsataslumber (opt-in, 0.10.3, #30): with ALPE set but ASP clear, the
// HBA's aggressive link PM goes to Partial only, and with CAP2.DESO (DevSleep
// entry from Slumber only) the port never reaches DevSleep, so SATA stays
// powered (G83/HS: Partial at the halt, DSP 1, ADSE 1, SLP_S0 0). Linux's
// min_power policy sets ASP (Slumber) and aggressive DevSleep. At the sleep
// action, for each port with a device, ALPE set and ASP clear: set ASP, then
// move the idle link Active -> Slumber (Partial -> Slumber is not a direct
// transition), so aggressive DevSleep can follow after DITO. At wake: ASP back
// as it was. The HBA leaves DevSleep / Slumber by itself at the next command.

#include "S0ixStandby.hpp"
#include <IOKit/IOLib.h>

#define LOG(fmt, ...)  s0ixLog(fmt, ##__VA_ARGS__)

static inline void snAdd(size_t &n, size_t cap, int r)
{
	if (r <= 0 || cap == 0 || n >= cap) return;
	size_t add = (size_t)r;
	n = (add < cap - n) ? (n + add) : (cap - 1);
}

namespace {
constexpr uint32_t kCap = 0x00, kGhc = 0x04, kPi = 0x0C, kCap2 = 0x24;
constexpr uint32_t kPortBase = 0x100, kPortStride = 0x80;
constexpr uint32_t kPxCmd = 0x18, kPxSsts = 0x28, kPxSctl = 0x2C, kPxDevslp = 0x44;
constexpr uint32_t kPxIs = 0x10, kPxTfd = 0x20, kPxSerr = 0x30, kPxSact = 0x34, kPxCi = 0x38;

const char *ipmName(uint32_t ipm)
{
	switch (ipm) {
	case 0: return "no device";
	case 1: return "active";
	case 2: return "Partial";
	case 6: return "Slumber";
	case 8: return "DevSleep";
	default: return "?";
	}
}
}

void S0ixStandby::setupSata()
{
	if (!pciDump && !sataSlumber && !sataD3) return;
	if (sataReg) return;
	OSDictionary *match = serviceMatching("IOPCIDevice");
	OSIterator *it = match ? getMatchingServices(match) : nullptr;
	OSSafeReleaseNULL(match);
	if (!it) return;
	IOPCIDevice *found = nullptr;
	while (OSObject *o = it->getNextObject()) {
		IOPCIDevice *dev = OSDynamicCast(IOPCIDevice, o);
		if (!dev || dev->getBusNumber() != 0) continue;
		if (dev->configRead16(kIOPCIConfigVendorID) != 0x8086) continue;
		if ((dev->configRead32(kIOPCIConfigRevisionID) >> 8) != 0x010601) continue;   // AHCI 1.0
		found = dev;
		break;
	}
	if (found) found->retain();
	it->release();
	if (!found) return;
	sataDev = found;
	sataBdf = (uint16_t)((found->getDeviceNumber() << 3) | found->getFunctionNumber());
	sataId = found->configRead32(kIOPCIConfigVendorID);
	const uint32_t bar5 = found->configRead32(kIOPCIConfigBaseAddress5);
	const uint64_t abar = bar5 & ~0xFULL;
	sataAbar = abar;
	if (!abar || bar5 == 0xFFFFFFFF) { setProperty("SATA link PM", "AHCI BAR5 not assigned"); return; }
	if (IOMemoryDescriptor *md = IOMemoryDescriptor::withPhysicalAddress(abar, 0x800, (sataSlumber || sataD3) ? kIODirectionInOut : kIODirectionIn)) {
		sataMap = md->map(kIOMapInhibitCache);
		md->release();
	}
	if (!sataMap) { setProperty("SATA link PM", "AHCI registers not mappable"); return; }
	sataReg = reinterpret_cast<volatile uint32_t *>(sataMap->getVirtualAddress());
	{ UInt8 pm = 0; if (found->findPCICapability(kIOPCIPowerManagementCapability, &pm)) sataPmCap = pm; }
	sataPi = sataReg[kPi / 4] & 0xFF;   // ports 0-7 fit the 2 KB mapped
	sataCapture(sataAwake);
	if (pciDump) publishSata();
	if (sataD3)
		setProperty("SATA D3", !sataPmCap ? "on (-s0ixsatad3), but the controller has no PCI PM capability"
		            : (found->configRead16(sataPmCap + 4) & 8) ? "on (-s0ixsatad3): not run yet"
		            : "on (-s0ixsatad3), but PMCSR No_Soft_Reset is 0: D3hot would reset the controller, not used");
	if (sataSlumber)
		setProperty("SATA Slumber", (sataAwake.cap >> 26) & 1 ? "on (-s0ixsataslumber): not run yet"
		                                                         : "on (-s0ixsataslumber), but the HBA has no ALPM (CAP.SALP 0)");
}

namespace {
bool waitIpm(volatile uint32_t *ssts, uint32_t ipm, uint32_t us)
{
	for (uint32_t i = 0; i <= us / 10; i++) {
		if (((*ssts >> 8) & 0xF) == ipm) return true;
		IODelay(10);
	}
	return false;
}
}

void S0ixStandby::sataSlumberSleep()
{
	sataAspSet = 0;
	sataDevslpSet = 0;
	if (!sataReg || !sataSlumber) return;
	const uint32_t cap = sataReg[kCap / 4], cap2 = sataReg[kCap2 / 4];
	if (cap == 0xFFFFFFFF || !((cap >> 26) & 1)) return;      // not decoding / no ALPM
	static char buf[1500];   // sleep action only: off the kernel stack
	size_t n = 0;
	buf[0] = 0;
	for (uint32_t p = 0; p < 8; p++) {
		if (!(sataPi & (1u << p))) continue;
		volatile uint32_t *r = sataReg + (kPortBase + p * kPortStride) / 4;
		volatile uint32_t *cmd = r + kPxCmd / 4, *ssts = r + kPxSsts / 4;
		const uint32_t c = *cmd, st = *ssts;
		const uint32_t det = st & 0xF, ipm = (st >> 8) & 0xF;
		// Linked: DET 3, or a link power state reported. Some HBAs (Tiger Lake
		// 8086:a0d3, #30) read DET 1 while the link is in Partial (SSTS 0x231).
		const bool linked = det == 3 || ipm == 1 || ipm == 2 || ipm == 6 || ipm == 8;
		if (!linked) {
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "%sport %u: no link, skipped (SSTS 0x%x, PxCMD 0x%08x)",
			      n ? "; " : "", p, st, c));
			continue;
		}
		if (!((c >> 26) & 1)) {                                 // ALPE off: the driver's choice
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "%sport %u: ALPE off, left alone (SSTS 0x%x, PxCMD 0x%08x)",
			      n ? "; " : "", p, st, c));
			continue;
		}
		const uint32_t keep = c & ~0xF0000000u;                 // never echo ICC
		if (!((c >> 27) & 1)) { *cmd = keep | (1u << 27); sataAspSet |= 1u << p; }
		const uint32_t asp = keep | (1u << 27);
		// Partial -> Active -> Slumber
		bool act = ((st >> 8) & 0xF) == 1;
		if (!act) { *cmd = asp | (1u << 28); act = waitIpm(ssts, 1, 10000); }
		bool slm = false, back = false;
		const char *devNote = nullptr;
		uint32_t pre[6] = {}, post[6] = {};                     // PxCMD, PxCI, PxSACT, PxTFD, PxSERR, PxIS
		auto snapRegs = [&](uint32_t *v) {
			v[0] = *cmd; v[1] = r[kPxCi / 4]; v[2] = r[kPxSact / 4];
			v[3] = r[kPxTfd / 4]; v[4] = r[kPxSerr / 4]; v[5] = r[kPxIs / 4];
		};
		if (act) {
			for (int t = 0; t < 5000 && (*cmd >> 28); t++) IODelay(10);   // ICC back to idle (50 ms)
			snapRegs(pre);
			*cmd = asp | (6u << 28);
			slm = waitIpm(ssts, 6, 50000);
			snapRegs(post);
			if (slm && sataDevslp) {
				// -s0ixsatadevslp: Slumber -> DevSleep by software (PxCMD.ICC 8,
				// AHCI 1.3.1 3.3.7), for HBAs where aggressive DevSleep never
				// fires (G83/HS: Slumber through a 13 min sleep, DITO 10 s).
				const uint32_t dv = r[kPxDevslp / 4];
				if (!((cap2 >> 3) & 1) || !((dv >> 1) & 1)) {
					devNote = (cap2 >> 3) & 1 ? "DevSleep: port not DevSleep-capable (PxDEVSLP.DSP 0)" : "DevSleep: HBA has no DevSleep (CAP2.SDS 0)";
				} else {
					for (int t = 0; t < 5000 && (*cmd >> 28); t++) IODelay(10);
					*cmd = asp | (8u << 28);
					if (waitIpm(ssts, 8, 50000)) { sataDevslpSet |= 1u << p; devNote = "DevSleep taken"; }
					else devNote = "DevSleep request not taken, left in Slumber";
				}
			}
			if (!slm) {
				// Don't leave the link Active for the halt: an idle link only
				// re-enters a low-power state after a command completes (#30).
				for (int t = 0; t < 5000 && (*cmd >> 28); t++) IODelay(10);
				*cmd = asp | (2u << 28);
				back = waitIpm(ssts, 2, 50000);
			}
		}
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "%sport %u: ASP %s, %s%s (SSTS 0x%x -> 0x%x, PxCMD 0x%08x, ST %u)",
		      n ? "; " : "", p, (sataAspSet >> p) & 1 ? "set" : "was set",
		      slm ? "Slumber" : act ? "Slumber request not taken" : "didn't wake from Partial",
		      (act && !slm) ? (back ? ", link back to Partial" : ", Partial request not taken either") : "",
		      st, *ssts, c, c & 1));
		if (devNote) snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, ", %s (SSTS 0x%x)", devNote, *ssts));
		if (act)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
			      " [before Slumber: ICC %u CI 0x%x SACT 0x%x TFD 0x%x SERR 0x%x IS 0x%x;"
			      " after: ICC %u CI 0x%x SACT 0x%x TFD 0x%x SERR 0x%x IS 0x%x]",
			      pre[0] >> 28, pre[1], pre[2], pre[3], pre[4], pre[5],
			      post[0] >> 28, post[1], post[2], post[3], post[4], post[5]));
	}
	static char out[1560];
	snprintf(out, sizeof(out), "-s0ixsataslumber at the last sleep action: %s", n ? buf : "no implemented port");
	setProperty("SATA Slumber", out);
	LOG("SATA %s", out);
}

void S0ixStandby::sataSlumberWake()
{
	if (!sataReg || !sataAspSet) return;
	for (uint32_t p = 0; p < 8; p++) {
		if (!((sataAspSet >> p) & 1)) continue;
		volatile uint32_t *cmd = sataReg + (kPortBase + p * kPortStride + kPxCmd) / 4;
		const uint32_t c = *cmd;
		if (c != 0xFFFFFFFF) *cmd = (c & ~0xF0000000u) & ~(1u << 27);   // ASP back off
	}
	sataAspSet = 0;
}

// MMIO reads only: also used at the halt.
void S0ixStandby::sataCapture(AhciSnap &s)
{
	s.valid = false;
	if (!sataReg) return;
	s.cap = sataReg[kCap / 4];
	if (s.cap == 0xFFFFFFFF) return;   // controller not decoding (D3 or memory space off)
	s.cap2 = sataReg[kCap2 / 4];
	s.ghc = sataReg[kGhc / 4];
	for (uint32_t p = 0; p < 8; p++) {
		if (!(sataPi & (1u << p))) continue;
		volatile uint32_t *r = sataReg + (kPortBase + p * kPortStride) / 4;
		s.port[p].cmd = r[kPxCmd / 4];
		s.port[p].ssts = r[kPxSsts / 4];
		s.port[p].sctl = r[kPxSctl / 4];
		s.port[p].devslp = r[kPxDevslp / 4];
	}
	s.valid = true;
}

void S0ixStandby::sataSleep()
{
	sataAtHalt.valid = false;
	if (sataReg) sataCapture(sataAtSleep);
}

void S0ixStandby::sataHalt()
{
	if (sataReg) sataCapture(sataAtHalt);
}

// First thing at the wake action, before ASP is restored and before any
// storage I/O: did the link reach DevSleep (IPM 8) during the sleep? Also the
// controller's PCI power state. Read-only (#30).
void S0ixStandby::sataEarlyWake()
{
	sataAtWake.valid = false;
	sataPmcsrWake = 0xFFFF;
	sataCmdWake = 0xFFFF;
	sataCapWake = 0xFFFFFFFF;
	if (!sataReg) return;
	sataD3Wake();   // D0 first: nothing below answers in D3hot
	if (pciDump && !(pciDumpMask & 4) && !sataSlumber && !sataD3) return;
	if (sataDev) {
		sataCmdWake = sataDev->configRead16(kIOPCIConfigCommand);
		if (sataPmCap) sataPmcsrWake = sataDev->configRead16(sataPmCap + 4);
	}
	sataBar5Wake = sataDev ? sataDev->configRead32(kIOPCIConfigBaseAddress5) : 0xFFFFFFFF;
	sataWakeHow = 0;
	if (sataCmdWake == 0xFFFF || (sataCmdWake & 2)) {
		// Raw CAP even if the sample turns out invalid: all-ones with memory
		// decoding on means the AHCI registers themselves didn't answer (#30).
		sataCapWake = sataReg[kCap / 4];
		sataCapture(sataAtWake);
		sataDevslpWake();
		sataWakeHow = 1;
	} else if ((sataBar5Wake & ~0xFu) == (uint32_t)sataAbar) {
		// Decoding off but BAR5 intact (G83/HS: Command 0x0000 at the wake
		// action): turn memory decoding on for these reads only, then put the
		// Command register back exactly as it was. Before any driver runs.
		sataDev->configWrite16(kIOPCIConfigCommand, (uint16_t)(sataCmdWake | 2));
		(void)sataDev->configRead16(kIOPCIConfigCommand);   // post the write
		sataCapWake = sataReg[kCap / 4];
		sataCapture(sataAtWake);
		sataDevslpWake();
		sataDev->configWrite16(kIOPCIConfigCommand, sataCmdWake);
		sataWakeHow = 2;
	} else {
		sataWakeHow = 3;   // BAR5 reset too: decoding would hit a wrong address
		sataDevslpExitFail = sataDevslpSet;   // left to the driver's next command
		sataDevslpSet = 0;
	}
}

// -s0ixsatad3 (opt-in, #30): with the drivers asleep, macOS has already
// turned off the AHCI controller's decoding at wake (G83/HS: Command 0x0000)
// but leaves it in D0, so the PMC sees SATA_D3 0. Last at the Deep Idle sleep
// action: D3hot, PME disabled. Only when PMCSR No_Soft_Reset is 1, so the
// controller keeps its state across D3hot -> D0. First at the wake action,
// before any read or I/O: back to D0 with the saved PMCSR, then 10 ms (PCI PM
// 1.2: D3hot -> D0 recovery).
void S0ixStandby::sataD3Sleep()
{
	sataD3Set = false;
	sataPmcsrD3 = sataPmcsrD0 = 0xFFFF;
	sataD3Note = nullptr;
	if (!sataD3 || !sataDev || !sataPmCap) return;
	const uint16_t pm = sataDev->configRead16(sataPmCap + 4);
	sataPmcsrSaved = pm;
	if (pm == 0xFFFF) { sataD3Note = "PMCSR read all-ones, not used"; return; }
	if (!(pm & 8)) { sataD3Note = "No_Soft_Reset 0, not used"; return; }
	if (pm & 3) { sataD3Note = "already not in D0, left alone"; return; }
	sataDev->configWrite16(sataPmCap + 4, (uint16_t)((pm & ~(3 | 0x0100)) | 3 | 0x8000));
	IODelay(10000);
	sataPmcsrD3 = sataDev->configRead16(sataPmCap + 4);
	sataD3Set = (sataPmcsrD3 & 3) == 3;
	if (!sataD3Set) sataD3Note = "D3hot write not taken";
}

void S0ixStandby::sataD3Wake()
{
	if (!sataD3Set || !sataDev) return;
	sataDev->configWrite16(sataPmCap + 4, (uint16_t)((sataPmcsrSaved & ~3) & ~0x8000));
	IODelay(10000);
	sataPmcsrD0 = sataDev->configRead16(sataPmCap + 4);
	sataD3Set = false;
	if (sataPmcsrD0 & 3) sataD3Note = "D0 write not taken at wake";
}

// -s0ixsatadevslp: leave DevSleep before any I/O (ICC 1, Active). The HBA
// would also leave it at the driver's next command; doing it here records
// whether the link comes back (DevSleep exit: DETO + MDAT, at most ~300 ms).
// Called with memory decoding on.
void S0ixStandby::sataDevslpWake()
{
	sataDevslpExit = sataDevslpExitFail = 0;
	if (!sataDevslp) return;
	// Also a port that took DevSleep late, after the request timed out
	for (uint32_t p = 0; p < 8; p++)
		if ((sataPi & (1u << p)) && ((sataReg[(kPortBase + p * kPortStride + kPxSsts) / 4] >> 8) & 0xF) == 8)
			sataDevslpSet |= 1u << p;
	if (!sataDevslpSet) return;
	for (uint32_t p = 0; p < 8; p++) {
		if (!((sataDevslpSet >> p) & 1)) continue;
		volatile uint32_t *r = sataReg + (kPortBase + p * kPortStride) / 4;
		volatile uint32_t *cmd = r + kPxCmd / 4, *ssts = r + kPxSsts / 4;
		for (int t = 0; t < 5000 && (*cmd >> 28); t++) IODelay(10);
		*cmd = (*cmd & ~0xF0000000u) | (1u << 28);
		uint32_t us = 0;
		bool ok = false;
		for (; us <= 500000; us += 100) {
			const uint32_t v = *ssts;
			if ((v & 0xF) == 3 && ((v >> 8) & 0xF) == 1) { ok = true; break; }
			IODelay(100);
		}
		sataExitUs[p] = us;
		sataExitSsts[p] = *ssts;
		if (ok) sataDevslpExit |= 1u << p; else sataDevslpExitFail |= 1u << p;
	}
	sataDevslpSet = 0;
}

// Later in the wake action (not at the early-wake hook): what D3 and the
// DevSleep exit did.
void S0ixStandby::sataPublishWake()
{
	static char buf[400];
	size_t n = 0;
	if (sataD3) {
		if (sataPmcsrD3 != 0xFFFF)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
			      "-s0ixsatad3 at the last Deep Idle: PMCSR 0x%04x -> D3hot 0x%04x at sleep, 0x%04x at wake (D%u)%s%s",
			      sataPmcsrSaved, sataPmcsrD3, sataPmcsrD0, sataPmcsrD0 & 3,
			      sataD3Note ? ", " : "", sataD3Note ? sataD3Note : ""));
		else if (sataD3Note)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "-s0ixsatad3 at the last Deep Idle: %s (PMCSR 0x%04x)",
			      sataD3Note, sataPmcsrSaved));
		if (n) setProperty("SATA D3", buf);
	}
	if (sataDevslp && (sataDevslpExit || sataDevslpExitFail)) {
		n = 0;
		for (uint32_t p = 0; p < 8; p++) {
			const bool ok = (sataDevslpExit >> p) & 1, bad = (sataDevslpExitFail >> p) & 1;
			if (!ok && !bad) continue;
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "%sport %u: %s (SSTS 0x%x)", n ? "; " : "", p,
			      ok ? "left DevSleep" : sataWakeHow == 3 ? "not woken here (BAR5 reset), left to the driver"
			         : "link not back after 500 ms, left to the driver", sataExitSsts[p]));
			if (ok) snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " in %u us", sataExitUs[p]));
		}
		setProperty("SATA DevSleep exit", buf);
		LOG("SATA DevSleep exit: %s", buf);
		sataDevslpExit = sataDevslpExitFail = 0;
	}
}

void S0ixStandby::publishSata()
{
	if (!sataReg) return;
	sataCapture(sataAwake);
	static char buf[1400];
	size_t n = 0;
	const AhciSnap &a = sataAwake;
	snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "00:%02x.%x %04x:%04x",
	      sataBdf >> 3, sataBdf & 7, sataId & 0xFFFF, sataId >> 16));
	if (a.valid)
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
		      ": CAP 0x%08x (SALP %s), CAP2 0x%08x (DevSleep %s, aggressive %s), PI 0x%02x",
		      a.cap, (a.cap >> 26) & 1 ? "yes" : "no", a.cap2,
		      (a.cap2 >> 3) & 1 ? "yes" : "no", (a.cap2 >> 4) & 1 ? "yes" : "no", sataPi));
	for (uint32_t p = 0; p < 8 && n + 1 < sizeof(buf); p++) {
		if (!(sataPi & (1u << p))) continue;
		const AhciSnap *pts[4] = { &sataSnapSleep, &sataSnapHalt, &sataAtWake, &sataAwake };
		static const char *const kWhen[4] = { "sleep", "halt", "wake (before I/O)", "awake" };
		// Skip ports with no device in every capture.
		bool any = false;
		for (const AhciSnap *s : pts) if (s->valid && (s->port[p].ssts & 0xF)) any = true;
		if (!any) continue;
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, "; port %u:", p));
		for (int w = 0; w < 4; w++) {
			const AhciSnap *s = pts[w];
			if (!s->valid || (w < 2 && !sataSnapValid)) continue;
			const uint32_t ssts = s->port[p].ssts;
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " %s %s (SSTS 0x%x)",
			      kWhen[w], ipmName((ssts >> 8) & 0xF), ssts));
		}
		const AhciSnap &s = sataSnapValid && sataSnapSleep.valid ? sataSnapSleep : sataAwake;
		const uint32_t cmd = s.port[p].cmd, dv = s.port[p].devslp, sctl = s.port[p].sctl;
		// Effective DevSleep idle timeout: DITO x (DM + 1) (AHCI 1.3.1, 3.3.17).
		const uint32_t dito = (dv >> 15) & 0x3FF, dm = (dv >> 25) & 0xF;
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
		      ", PxCMD ALPE %u ASP %u, PxSCTL IPM-disallowed 0x%x, PxDEVSLP 0x%08x (DSP %u, ADSE %u, DITO %u ms x (DM %u + 1) = %u ms idle, MDAT %u)",
		      (cmd >> 26) & 1, (cmd >> 27) & 1, (sctl >> 8) & 0xF, dv,
		      (dv >> 1) & 1, dv & 1, dito, dm, dito * (dm + 1), (dv >> 10) & 0x1F));
	}
	if (sataPmcsrWake != 0xFFFF || sataCmdWake != 0xFFFF) {
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
		      "; controller at wake (before I/O): D%u (PMCSR 0x%04x), Command 0x%04x (memory decoding %s), CAP 0x%08x",
		      sataPmcsrWake & 3, sataPmcsrWake, sataCmdWake, (sataCmdWake & 2) ? "on" : "off", sataCapWake));
		snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, ", BAR5 0x%08x", sataBar5Wake));
		if (sataWakeHow == 3)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
			      " -> port registers not read: memory decoding off and BAR5 reset (config space lost across the sleep)"));
		else if (sataWakeHow == 0)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " -> port registers not read"));
		if (sataWakeHow == 2)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " (decoding off: enabled for this read only, Command restored)"));
		if (sataWakeHow == 3 || sataWakeHow == 0) {
		} else if (sataCapWake == 0xFFFFFFFF)
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, " -> AHCI registers read all-ones with decoding on"));
		else if (sataAtWake.valid) {
			const AhciSnap &w = sataAtWake;
			snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n, ", GHC 0x%08x", w.ghc));
			for (uint32_t p = 0; p < 8; p++)
				if (sataPi & (1u << p))
					snAdd(n, sizeof(buf), snprintf(buf + n, sizeof(buf) - n,
					      ", port %u SSTS 0x%x CMD 0x%08x DEVSLP 0x%08x",
					      p, w.port[p].ssts, w.port[p].cmd, w.port[p].devslp));
		}
	}
	setProperty("SATA link PM", buf);
}
