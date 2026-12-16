#!/usr/bin/env python3
# Surface 2 digital mics: GPIO2=DMICCLK, GPIO5=DMICDAT (DT gpio-cfg). The DMIC clock leaves
# through the CLKOUT2 pin, which must run undivided (CLKOUT2_DIV=0; reset value divides by 2).
# Mainline already selects the CLKOUT2 mux for GPIO2 and CLKOUT2_OE resets to 1.
# Derived from UniSphere Systems' surface-dmic module (GPL-2.0).
import sys
p = sys.argv[1] + "/sound/soc/codecs/wm8962.c"
s = open(p).read()
if "CLKOUT2 pin, undivided" in s:
    sys.exit(0)
anchor = """				     wm8962->pdata.gpio_init[i] & 0xffff);
		}
"""
assert anchor in s, "wm8962 gpio_init loop not found"
s = s.replace(anchor, anchor + """
	/* A DMIC clock on GPIO2 is driven out of the CLKOUT2 pin, undivided */
	if ((wm8962->pdata.gpio_init[1] & WM8962_GP2_FN_MASK) == WM8962_GPIO_FN_DMICCLK)
		regmap_update_bits(wm8962->regmap, WM8962_ANALOGUE_CLOCKING2,
				   WM8962_CLKOUT2_DIV, 0);
""", 1)
open(p, "w").write(s)
print("wm8962: DMIC CLKOUT2 divider fix")
