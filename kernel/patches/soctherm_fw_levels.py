#!/usr/bin/env python3
"""thermal: tegra: soctherm: don't keep throttle levels armed by firmware.

soctherm_init() programs only the hardware throttle levels that DT trips map to
(tegra_soctherm_set_hwtrips(), called after it in probe and resume). Any other level
keeps whatever the bootloader left there. The Microsoft Surface 2 UEFI leaves level 1
armed as a LIGHT CPU throttle at 30 C up / 22 C down, so the CPU is permanently held at
50% by the CCLK_G skipper (SUPER_CCLKG_DIVIDER 0x40007fff): perf measured 727 MHz at a
reported 1912.5 MHz. Clear the throttle levels (1..3) before DT trips are programmed.
Usage: soctherm_fw_levels.py <tree>
"""
import os, sys
p = os.path.join(sys.argv[1], "drivers/thermal/tegra/soctherm.c")
s = open(p).read()
if "left armed by firmware" in s:
    sys.exit(0)
a = "\twritel(pdiv, tegra->regs + SENSOR_PDIV);\n\twritel(hotspot, tegra->regs + SENSOR_HOTSPOT_OFF);\n"
assert s.count(a) == 1, "soctherm_init pattern"
s = s.replace(a, a + '''
	/*
	 * Disarm hardware throttle levels left armed by firmware; only the
	 * levels programmed from DT trips (tegra_soctherm_set_hwtrips(),
	 * called after this) should throttle. Level 0 is the trip interrupt.
	 */
	for (i = 0; i < tegra->soc->num_ttgs; ++i) {
		u32 off = ttgs[i]->thermctl_lvl0_offset;
		int lv;

		for (lv = 1; lv < 4; lv++) {
			u32 r = readl(tegra->regs + THERMCTL_LVL_REG(off, lv));

			r = REG_SET_MASK(r, THERMCTL_LVL0_CPU0_EN_MASK, 0);
			r = REG_SET_MASK(r, THERMCTL_LVL0_CPU0_CPU_THROT_MASK, 0);
			r = REG_SET_MASK(r, THERMCTL_LVL0_CPU0_GPU_THROT_MASK, 0);
			r = REG_SET_MASK(r, THERMCTL_LVL0_CPU0_MEM_THROT_MASK, 0);
			writel(r, tegra->regs + THERMCTL_LVL_REG(off, lv));
		}
	}
''', 1)
open(p, "w").write(s)
print("soctherm firmware throttle levels fix applied")
