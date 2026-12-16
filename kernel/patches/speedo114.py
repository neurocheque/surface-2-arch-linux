#!/usr/bin/env python3
"""soc/tegra: fuse: speedo-tegra114: store the CPU and SoC speedo values.

tegra114_init_speedo_data() computes cpu_speedo_val/soc_speedo_val but never stores them
in tegra_sku_info, unlike Tegra124/Tegra210. The Tegra114 DFLL CVB tables are evaluated
with speedo 0, the c0 terms (>2,147,483 at voltage_scale 1000) overflow mv * 1000 in
round_cvb_voltage(), and every OPP is clamped to the 1000 mV minimum. The closed-loop
DFLL then cannot exceed what 1.0 V allows (1.45 GHz on a Surface 2, requested 1.9125 GHz).
Usage: speedo114.py <tree>
"""
import os, sys
p = os.path.join(sys.argv[1], "drivers/soc/tegra/fuse/speedo-tegra114.c")
s = open(p).read()
if "sku_info->cpu_speedo_value = cpu_speedo_val" in s:
    sys.exit(0)
a = "\tsoc_speedo_val = tegra_fuse_read_early(0x134);\n"
assert s.count(a) == 1, "speedo114 pattern"
s = s.replace(a, a + "\n\tsku_info->cpu_speedo_value = cpu_speedo_val;\n\tsku_info->soc_speedo_value = soc_speedo_val;\n", 1)
open(p, "w").write(s)
print("tegra114 speedo values fix applied")
