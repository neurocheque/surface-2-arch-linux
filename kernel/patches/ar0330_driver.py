#!/usr/bin/env python3
# Front camera sensor: onsemi AR0330. UniSphere Systems' port of the GPL-2.0 Rockchip driver
# (patches/files/ar0330.c), updated here for the 7.4 V4L2 subdev API.
import os, shutil, sys
K = sys.argv[1]
here = os.path.dirname(os.path.abspath(__file__))
shutil.copy(os.path.join(here, "files/ar0330.c"), K + "/drivers/media/i2c/ar0330.c")
mk = K + "/drivers/media/i2c/Makefile"
s = open(mk).read()
if "CONFIG_VIDEO_AR0330" not in s:
    s += "obj-$(CONFIG_VIDEO_AR0330) += ar0330.o\n"
    open(mk, "w").write(s)
kc = K + "/drivers/media/i2c/Kconfig"
s = open(kc).read()
if "config VIDEO_AR0330\n" not in s:
    anchor = "config VIDEO_AR0521\n"
    assert anchor in s
    s = s.replace(anchor, """config VIDEO_AR0330
	tristate "onsemi AR0330 sensor support"
	depends on OF
	select V4L2_FWNODE
	help
	  Driver for the onsemi AR0330 3.4 MP camera sensor (Surface 2 front camera).

""" + anchor, 1)
    open(kc, "w").write(s)
print("ar0330 driver installed")
