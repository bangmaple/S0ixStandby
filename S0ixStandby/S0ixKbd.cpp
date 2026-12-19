//
//  S0ixKbd.cpp
//  S0ixStandby (HP ProBook 4 G1i sleep plan, not upstream), HP patch 10b/10c: early display-off (keyboard light).
//
//  Firmware (acpi-dump 12-17): LPS0 _DSM Intel fn 3 (display off) -> MSNT (1) -> EC0.ECNT (1): EC SLPT = 6, ECUP = 0.
//  Measured 12-17 (patch 10 probe): after that _DSM the EC reports KBBL 0x1e (light off); 0x5e with the light on
//  (bit 6). So the firmware's own display-off already switches the keyboard light off; S0ixStandby just sent it late
//  (IOPlatformSleepAction, after every driver slept). Patch 10's s0ixkbbl=N write is dropped as unnecessary.
//  SSDT-KBDLT: PEPD.KBLQ () read-only (bit0 Darwin, bit1 \MSND, bit2 EC up, 8-15 KBBL, 16-19 SLPT, 24 ECUP).
//  Boot-args (opt-in):
//    -s0ixkbdprobe     publish "Keyboard light" / "Keyboard light last sleep" (KBLQ readouts), read-only
//    -s0ixdispoffearly display-off _DSMs right after kIOMessageSystemWillSleep instead of at the sleep action;
//                      display-on unchanged (wake action, after the exit _DSM)
//  10b, after the 12-17 12:04 boot panic with patch 10 + -s0ixdispoffearly (cause unproven; the only difference from
//  the good probe boot was the priority sleep/wake interest, registered from the scan timer at ~31 s):
//    * the interest is registered from a thread call 90 s after setup, never from a work-loop action;
//    * the callback does no ACPI and takes no lock: on kIOMessageSystemWillSleep it sets kbdState 0->1 and queues
//      kbdCall; on WillNotSleep / HasPoweredOn it queues an undo only if an early display-off really ran (state 3)
//      and no wake action followed; every other message (boot capability changes, ...) is ignored;
//    * the sleep action cancels/waits for the thread call first, so the _DSM sequence never runs twice or in parallel.
//  10c (12:20 test: the light stayed on): also on kIOMessageSystemCapabilityChange graphics removed -> display-off,
//  graphics added back with no real sleep in between -> display-on. HasPoweredOn no longer undoes anything.
//
//  SPDX-License-Identifier: BSD-3-Clause
//

#include "S0ixStandby.hpp"
#include <IOKit/IOLib.h>
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/RootDomain.h>
#include <kern/thread_call.h>
#include <libkern/OSAtomic.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>

#define LOG(fmt, ...)  s0ixLog(fmt, ##__VA_ARGS__)

static void kbdBits(UInt32 q, char *out, size_t cap)
{
	if (q == 0xFFFFFFFF) { snprintf(out, cap, "n/a"); return; }
	snprintf(out, cap, "0x%08x (MSND %u, EC %s, KBBL 0x%02x light %s, SLPT %u, ECUP %u)", (unsigned)q,
	         (unsigned)((q >> 1) & 1), (q & 4) ? "up" : "down", (unsigned)((q >> 8) & 0xFF), (q & 0x4000) ? "on" : "off",
	         (unsigned)((q >> 16) & 0xF), (unsigned)((q >> 24) & 1));
}

void S0ixStandby::setupKbd()
{
	if (kbdSearched) return;
	kbdSearched = true;
	int dummy = 0;
	kbdProbe = PE_parse_boot_argn("-s0ixkbdprobe", &dummy, sizeof(dummy));
	kbdEarly = PE_parse_boot_argn("-s0ixdispoffearly", &dummy, sizeof(dummy));
	if (!kbdProbe && !kbdEarly) return;
	UInt32 q = 0xFFFFFFFF;
	kbdHave = kbdProbe && lps0 && lps0->evaluateInteger("KBLQ", &q) == kIOReturnSuccess && q != 0xFFFFFFFF;
	kbdQBefore = kbdHave ? q : 0xFFFFFFFF;
	if (kbdEarly) {
		kbdCall = thread_call_allocate(&S0ixStandby::kbdWork, this);
		kbdRegCall = thread_call_allocate(&S0ixStandby::kbdRegister, this);
		if (kbdCall && kbdRegCall) {
			uint64_t dl;
			clock_interval_to_deadline(90, kSecondScale, &dl);
			thread_call_enter_delayed(kbdRegCall, dl);
		} else kbdEarly = false;
	}
	char b[112], buf[256];
	kbdBits(kbdQBefore, b, sizeof(b));
	snprintf(buf, sizeof(buf), "%s%s; KBLQ at setup %s; sleep/wake interest %s", kbdProbe ? "-s0ixkbdprobe " : "",
	         kbdEarly ? "-s0ixdispoffearly" : "no early display-off", b, kbdEarly ? "registered in 90 s" : "not used");
	setProperty("Keyboard light", buf);
	LOG("kbd: %s", buf);
}

void S0ixStandby::kbdRegister(thread_call_param_t p, thread_call_param_t)
{
	S0ixStandby *self = static_cast<S0ixStandby *>(p);
	if (self && !self->kbdNotifier)
		self->kbdNotifier = registerPrioritySleepWakeInterest(&S0ixStandby::kbdPowerHandler, self, nullptr);
	if (self) LOG("kbd: sleep/wake interest %s", self->kbdNotifier ? "registered" : "FAILED");
}

// Thread call: the only place (besides the sleep/wake actions) that evaluates ACPI for the early path.
void S0ixStandby::kbdWork(thread_call_param_t p, thread_call_param_t)
{
	S0ixStandby *self = static_cast<S0ixStandby *>(p);
	if (!self) return;
	if (OSCompareAndSwap(1, 2, &self->kbdState)) {
		if (self->dsmEnabled && (self->dsmMask[kIntel] || self->dsmMask[kMicrosoft] || self->dsmMask[kAMD])) {
			self->dsmDisplayOff();
			self->kbdDispOff = true;
			self->kbdEarlyCount++;
		}
		if (self->kbdHave && self->lps0) self->lps0->evaluateInteger("KBLQ", &self->kbdQAfterOff);
		OSCompareAndSwap(2, 3, &self->kbdState);
		if (self->kbdUndo) { self->kbdUndo = false; OSCompareAndSwap(3, 4, &self->kbdState); }
	}
	if (OSCompareAndSwap(4, 0, &self->kbdState)) {
		if (self->kbdDispOff) { self->dsmDisplayOn(); self->kbdDispOff = false; self->kbdAbortCount++; }
	}
}

// Callback: no ACPI, no lock. 10c: macOS's "Sleep" first drops to DarkWake (graphics capability removed, ON->ON) and
// sends kIOMessageSystemWillSleep only for the later real ON->SLEEP, so the graphics removal is the click moment.
IOReturn S0ixStandby::kbdPowerHandler(void *target, void *, UInt32 messageType, IOService *, void *arg, vm_size_t)
{
	S0ixStandby *self = static_cast<S0ixStandby *>(target);
	if (!self || !self->kbdCall) return kIOReturnSuccess;
	bool off = false, on = false;
	// 10d: WillSleep no longer starts the early path. From a maintenance dark wake (display already off) it queued a
	// display-off _DSM next to the sleep entry; first battery clamshell/dark-wake cycle with 10c panicked (12-17 16:38,
	// "Non-monotonic time"). Those sleeps use the late display-off in dsmEntry again, as before patch 10.
	if (messageType == kIOMessageSystemWillNotSleep) on = true;
	else if (messageType == kIOMessageSystemCapabilityChange && arg) {
		const IOPMSystemCapabilityChangeParameters *cp = static_cast<const IOPMSystemCapabilityChangeParameters *>(arg);
		bool had = cp->fromCapabilities & kIOPMSystemCapabilityGraphics, has = cp->toCapabilities & kIOPMSystemCapabilityGraphics;
		if (cp->changeFlags & (kIOPMSystemCapabilityWillChange | kIOPMSystemCapabilityDidChange)) {
			off = had && !has;   // full wake -> dark (screen off); maintenance dark wakes have no graphics on either side
			on = !had && has;    // dark -> full wake without a real sleep in between (a real wake reset kbdState to 0)
		}
	}
	if (off) {
		self->kbdUndo = false;
		if (OSCompareAndSwap(0, 1, &self->kbdState)) thread_call_enter(self->kbdCall);
	} else if (on) {
		if (OSCompareAndSwap(3, 4, &self->kbdState)) thread_call_enter(self->kbdCall);
		else if (!OSCompareAndSwap(1, 0, &self->kbdState) && self->kbdState == 2) self->kbdUndo = true;   // kbdWork undoes
	}
	return kIOReturnSuccess;
}

// Sleep action (thread context, drivers asleep). after = false: before dsmEntry() reads kbdDispOff; true: after it.
void S0ixStandby::kbdSleep(bool after)
{
	if (!after) {
		if (kbdCall) {
			thread_call_cancel_wait(kbdCall);          // a queued call is dropped, a running one finishes first
			OSCompareAndSwap(1, 0, &kbdState);         // dropped before it ran: dsmEntry does the display-off
		}
		return;
	}
	if (kbdState != 3 && kbdHave && lps0) lps0->evaluateInteger("KBLQ", &kbdQAfterOff);   // late display-off path
}

// Wake action, after dsmExit() (display-on, kbdDispOff = false).
void S0ixStandby::kbdWake()
{
	if (kbdHave && lps0) lps0->evaluateInteger("KBLQ", &kbdQWake);
	if (kbdDispOff) { dsmDisplayOn(); kbdDispOff = false; }   // no _DSM exit ran (not Deep Idle)
	kbdState = 0;
}

void S0ixStandby::kbdPublish()
{
	if (!kbdProbe && !kbdEarly) return;
	char a[112], b[112], c[112], buf[460];
	UInt32 now = 0xFFFFFFFF;
	if (kbdHave && lps0) lps0->evaluateInteger("KBLQ", &now);
	kbdBits(kbdQAfterOff, a, sizeof(a)); kbdBits(kbdQWake, b, sizeof(b)); kbdBits(now, c, sizeof(c));
	snprintf(buf, sizeof(buf), "after display off: %s; at wake: %s; now: %s; early display-off %u, undone without wake %u",
	         a, b, c, kbdEarlyCount, kbdAbortCount);
	setProperty("Keyboard light last sleep", buf);
}

void S0ixStandby::kbdFree()
{
	if (kbdNotifier) { kbdNotifier->remove(); kbdNotifier = nullptr; }
	if (kbdRegCall) { thread_call_cancel_wait(kbdRegCall); thread_call_free(kbdRegCall); kbdRegCall = nullptr; }
	if (kbdCall) { thread_call_cancel_wait(kbdCall); thread_call_free(kbdCall); kbdCall = nullptr; }
	if (kbdDispOff) { dsmDisplayOn(); kbdDispOff = false; }
}
