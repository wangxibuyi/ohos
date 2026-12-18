#!/usr/bin/env python3
"""Cancel idle/thermal timers and the idle-check work when the ported kgsl
module is removed.  Without this a pending timer fires after rmmod and takes
the kernel down in __run_timers (observed 2026-12-06 21:16, #595)."""
import pathlib
import sys

base = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else
                    "/root/ohos50/OpenHarmony-v5.0.3-Release/OpenHarmony/kernel/linux/linux-6.6/drivers/gpu/kgsl_port")
f = base / "kgsl_pwrctrl.c"
s = f.read_text()

anchor = """void kgsl_pwrctrl_close(struct kgsl_device *device)
{
	struct kgsl_pwrctrl *pwr = &device->pwrctrl;

	KGSL_PWR_INFO(device, "close device %d\\n", device->id);
"""
add = """	struct kgsl_pwrctrl *pwr = &device->pwrctrl;

	KGSL_PWR_INFO(device, "close device %d\\n", device->id);

	/*
	 * VK_PORT: the idle timer, the thermal timer and the idle-check work are
	 * armed whenever the device goes ACTIVE.  If any of them is still pending
	 * when the module is removed the callback runs after the module memory is
	 * gone and the kernel dies in __run_timers (seen 2026-12-06 21:16, #595:
	 * "Unable to handle kernel paging request" in __run_timers with
	 * Modules linked in: [last unloaded: kgsl_port]).  Cancel them before the
	 * clocks/regulators/power domains are released.
	 */
	del_timer_sync(&device->idle_timer);
	del_timer_sync(&pwr->thermal_timer);
	cancel_work_sync(&device->idle_check_ws);
	kgsl_pwrscale_midframe_timer_cancel(device);
	if (device->ftbl && device->ftbl->stop_fault_timer)
		device->ftbl->stop_fault_timer(device);

"""
assert anchor in s, "anchor not found"
assert s.count(anchor) == 1
s = s.replace(anchor, add)
f.write_text(s)
print("patched", f, len(s))
