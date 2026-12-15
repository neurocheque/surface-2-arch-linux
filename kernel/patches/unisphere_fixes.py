#!/usr/bin/env python3
"""Surface 2 fixes from UniSphere Systems' research
(https://unisphere.systems/en/articles/linux-on-surface-2), re-implemented from their
published description (their kit carries no license, so no code was copied).

1. CPU clock skipper: the Surface UEFI can leave SUPER_CCLKG_DIVIDER (CAR+0x36c) at
   0x40000203, a 3/4 skipper handed to SOC_THERM (SUPER_CDIV_USE_THERM_CONTROLS). With
   nothing releasing it, the CPU runs at 3/4 of the reported rate. NVIDIA's downstream
   tegra11_super_clk_init() clears it at boot.
2. mwifiex with the Windows RT FP62 combo firmware (14.62.x, the one with UART Bluetooth):
   it has no SCAN_EXT before 14.66, and it answers NOT_SUPPORT to CHAN_REGION_CFG and
   MGMT_FRAME_REG, which otherwise fails init.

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

# 2. mwifiex
M = "drivers/net/wireless/marvell/mwifiex/"
a = "\tadapter->fw_api_ver = (adapter->fw_release_number >> 16) & 0xff;\n"
edit(M + "cmdevt.c", "has no SCAN_EXT", a,
     a + "\t/* 14.x firmware before 14.66 (e.g. Windows RT's 14.62) has no SCAN_EXT */\n"
         "\tif (adapter->fw_api_ver == 14 &&\n"
         "\t    ((adapter->fw_release_number >> 8) & 0xff) < 66)\n"
         "\t\tadapter->ext_scan = false;\n")
a = "#define HostCmd_RESULT_OK                     0x0000\n"
edit(M + "fw.h", "HostCmd_RESULT_NOT_SUPPORT", a,
     a + "#define HostCmd_RESULT_NOT_SUPPORT            0x0002\n")
a = ("\tif (resp->result != HostCmd_RESULT_OK) {\n"
     "\t\tmwifiex_process_cmdresp_error(priv, resp);\n"
     "\t\treturn -1;\n"
     "\t}\n")
edit(M + "sta_cmdresp.c", "not supported by firmware, ignored", a,
     "\tif (le16_to_cpu(resp->result) == HostCmd_RESULT_NOT_SUPPORT &&\n"
     "\t    (cmdresp_no == HostCmd_CMD_CHAN_REGION_CFG ||\n"
     "\t     cmdresp_no == HostCmd_CMD_MGMT_FRAME_REG)) {\n"
     "\t\tmwifiex_dbg(adapter, INFO,\n"
     "\t\t\t    \"cmd %#x not supported by firmware, ignored\\n\",\n"
     "\t\t\t    cmdresp_no);\n"
     "\t\treturn 0;\n"
     "\t}\n" + a)
print("unisphere fixes applied (cclkg skipper clear, mwifiex FP62 compat)")
