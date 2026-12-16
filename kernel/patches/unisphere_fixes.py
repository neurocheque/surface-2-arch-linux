#!/usr/bin/env python3
"""Surface 2 fixes from UniSphere Systems' research
(https://unisphere.systems/en/articles/linux-on-surface-2), re-implemented from their
published description (their kit carries no license, so no code was copied).

1. CPU clock skipper: the Surface UEFI can leave SUPER_CCLKG_DIVIDER (CAR+0x36c) at
   0x40000203, a 3/4 skipper handed to SOC_THERM (SUPER_CDIV_USE_THERM_CONTROLS). With
   nothing releasing it, the CPU runs at 3/4 of the reported rate. NVIDIA's downstream
   tegra11_super_clk_init() clears it at boot.
2. (mwifiex FP62 support now comes from UniSphere's own patch: patches/unisphere/0002-*.patch)

Usage: unisphere_fixes.py <kernel-tree>   (idempotent)
"""
import os
import sys

K = sys.argv[1]


def edit(rel, marker, old, new):
    p = os.path.join(K, rel)
    s = open(p).read()
    if marker in s:
        return
    assert s.count(old) == 1, f"pattern not found once in {rel}"
    open(p, "w").write(s.replace(old, new, 1))


# 1. clk-tegra114.c
edit("drivers/clk/tegra/clk-tegra114.c", "SUPER_CCLKG_DIVIDER 0x36c",
     "#define CCLKG_BURST_POLICY 0x368\n",
     "#define CCLKG_BURST_POLICY 0x368\n#define SUPER_CCLKG_DIVIDER 0x36c\n")
anchor = ("\tnode = of_find_matching_node(NULL, pmc_match);\n"
          "\tif (!node) {\n"
          "\t\tpr_err(\"Failed to find pmc node\\n\");\n")
edit("drivers/clk/tegra/clk-tegra114.c", "clearing SUPER_CCLKG_DIVIDER", anchor,
     "\t{\n"
     "\t\tu32 cdiv = readl(clk_base + SUPER_CCLKG_DIVIDER);\n"
     "\n"
     "\t\t/* Firmware may leave a clock skipper enabled on CCLK_G */\n"
     "\t\tif (cdiv) {\n"
     "\t\t\tpr_info(\"tegra114: clearing SUPER_CCLKG_DIVIDER (was %#010x)\\n\",\n"
     "\t\t\t\tcdiv);\n"
     "\t\t\twritel(0, clk_base + SUPER_CCLKG_DIVIDER);\n"
     "\t\t}\n"
     "\t}\n"
     "\n" + anchor)

print("unisphere fixes applied (cclkg skipper clear)")
