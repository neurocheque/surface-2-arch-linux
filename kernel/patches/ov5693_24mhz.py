#!/usr/bin/env python3
# OV5693: accept a 24 MHz XVCLK (Surface 2 feeds vi_sensor = pll_p/17). The driver's PLL
# settings assume 19.2 MHz; for 24 MHz use pre-divider 3 / multiplier 30, which gives the
# same 240 MHz SCLK (values from the Surface 2 Windows driver, via UniSphere Systems' kit).
import sys
p = sys.argv[1] + "/drivers/media/i2c/ov5693.c"
s = open(p).read()
if "ov5693_24mhz_pll_regs" in s:
    sys.exit(0)

def rep(old, new):
    global s
    assert old in s, old[:60]
    s = s.replace(old, new, 1)

rep("#define OV5693_XVCLK_FREQ			19200000\n",
    "#define OV5693_XVCLK_FREQ			19200000\n#define OV5693_XVCLK_FREQ_24M			24000000\n")
rep("	struct clk *xvclk;\n", "	struct clk *xvclk;\n	u32 xvclk_rate;\n")
rep("static const struct cci_reg_sequence ov5693_global_regs[] = {",
    """/* PLL for a 24 MHz XVCLK: same 240 MHz SCLK as 19.2 MHz / 2 * 25 */
static const struct cci_reg_sequence ov5693_24mhz_pll_regs[] = {
	{CCI_REG8(0x3098), 0x03},
	{CCI_REG8(0x3099), 0x1e},
	{CCI_REG8(0x30b3), 0x68},
};

static const struct cci_reg_sequence ov5693_global_regs[] = {""")
rep("""				  ARRAY_SIZE(ov5693_global_regs), NULL);
	if (ret)
		return dev_err_probe(ov5693->dev, ret,
				     "global settings error\\n");
""", """				  ARRAY_SIZE(ov5693_global_regs), NULL);
	if (!ret && ov5693->xvclk_rate == OV5693_XVCLK_FREQ_24M)
		ret = cci_multi_reg_write(ov5693->regmap, ov5693_24mhz_pll_regs,
					  ARRAY_SIZE(ov5693_24mhz_pll_regs), NULL);
	if (ret)
		return dev_err_probe(ov5693->dev, ret,
				     "global settings error\\n");
""")
rep("""	xvclk_rate = clk_get_rate(ov5693->xvclk);
	if (xvclk_rate != OV5693_XVCLK_FREQ)""", """	xvclk_rate = clk_get_rate(ov5693->xvclk);
	ov5693->xvclk_rate = xvclk_rate;
	if (xvclk_rate != OV5693_XVCLK_FREQ && xvclk_rate != OV5693_XVCLK_FREQ_24M)""")
open(p, "w").write(s)
print("ov5693: 24 MHz XVCLK")
