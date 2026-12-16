#!/usr/bin/env python3
"""power: supply: sbs-battery: tolerate a bad PEC on the optional serial number.

The Microsoft Surface 2 battery pack returns a bad PEC for SERIAL_NUMBER while every
operating measurement reads fine. The -EBADMSG then fails the power_supply uevent, so
userspace (upower) never sees the battery. Report the serial as unavailable instead.
From UniSphere Systems' Surface 2 kit (GPL-2.0), re-applied to mainline 7.4.
Usage: sbs_serial_pec.py <tree>
"""
import os, sys
p = os.path.join(sys.argv[1], "drivers/power/supply/sbs-battery.c")
s = open(p).read()
if "optional serial unavailable" in s:
    sys.exit(0)
a = "\tsprintf(chip->serial, \"%04x\", (u16)ret);\n"
assert s.count(a) == 1, "sbs serial pattern"
i = s.rfind("\tret = sbs_read_word_data(client, sbs_data[REG_SERIAL_NUMBER].addr);", 0, s.index(a))
assert i > 0, "sbs serial read"
blk = s[i:s.index(a)]
new_blk = blk.replace("\tif (ret < 0)\n\t\treturn ret;\n",
    "\tif (ret == -EBADMSG) {\n"
    "\t\t/* Some packs (Surface 2) send a bad PEC for this optional word only */\n"
    "\t\tdev_warn_once(&client->dev,\n"
    "\t\t\t      \"serial number PEC invalid; optional serial unavailable\\n\");\n"
    "\t\treturn -ENODATA;\n"
    "\t}\n"
    "\tif (ret < 0)\n\t\treturn ret;\n", 1)
assert new_blk != blk, "sbs serial error check"
s = s[:i] + new_blk + s[i+len(blk):]
open(p, "w").write(s)
print("sbs serial PEC tolerance applied")
