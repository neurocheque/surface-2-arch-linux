#!/usr/bin/env python3
# Tegra114 camera input (VI/CSI) for the staging tegra-video driver.
#
# T114's VI and CSI use the Tegra20/30 register map, so this reuses tegra20.c with three
# T114 differences, as found by UniSphere Systems (Surface 2 kit, GPL-2.0) and NVIDIA's
# downstream T11x driver:
#  - CSI port B gets its lanes from the CIL-C brick, not CIL-B; UEFI leaves CIL-C powered
#    down (pad config 0x128 bits 2:0), and its control register is at 0xf8.
#  - MIPI pad calibration is a separate block (mipi@700e3000, host1x tegra114-mipi), used
#    through the DT "nvidia,mipi-calibrate" property instead of the in-CSI calibration.
#  - CSI clocks are csi + cilab/cilcd/cile.
import sys
K = sys.argv[1] + "/drivers/staging/media/tegra-video/"


def edit(name, old, new, marker):
    p = K + name
    s = open(p).read()
    if marker in s:
        return
    assert old in s, (name, old[:60])
    open(p, "w").write(s.replace(old, new, 1))


T114 = "defined(CONFIG_ARCH_TEGRA_114_SOC)"

edit("Makefile", "tegra-video-$(CONFIG_ARCH_TEGRA_3x_SOC)  += tegra20.o\n",
     "tegra-video-$(CONFIG_ARCH_TEGRA_3x_SOC)  += tegra20.o\n"
     "tegra-video-$(CONFIG_ARCH_TEGRA_114_SOC) += tegra20.o\n", "TEGRA_114_SOC")

for f in ("vi.h", "vip.h", "vip.c"):
    edit(f, "#if defined(CONFIG_ARCH_TEGRA_2x_SOC) || defined(CONFIG_ARCH_TEGRA_3x_SOC)",
         "#if defined(CONFIG_ARCH_TEGRA_2x_SOC) || defined(CONFIG_ARCH_TEGRA_3x_SOC) || " + T114, T114)

edit("vi.c", """#if defined(CONFIG_ARCH_TEGRA_210_SOC)
	{ .compatible = "nvidia,tegra210-vi\"""", """#if defined(CONFIG_ARCH_TEGRA_114_SOC)
	{ .compatible = "nvidia,tegra114-vi", .data = &tegra20_vi_soc },
#endif
#if defined(CONFIG_ARCH_TEGRA_210_SOC)
	{ .compatible = "nvidia,tegra210-vi\"""", "tegra114-vi")

edit("csi.c", """#if defined(CONFIG_ARCH_TEGRA_210_SOC)
	{ .compatible = "nvidia,tegra210-csi\"""", """#if defined(CONFIG_ARCH_TEGRA_114_SOC)
	{ .compatible = "nvidia,tegra114-csi", .data = &tegra114_csi_soc },
#endif
#if defined(CONFIG_ARCH_TEGRA_210_SOC)
	{ .compatible = "nvidia,tegra210-csi\"""", "tegra114-csi")

edit("csi.h", "#if defined(CONFIG_ARCH_TEGRA_210_SOC)\nextern const struct tegra_csi_soc tegra210_csi_soc;",
     "#if defined(CONFIG_ARCH_TEGRA_114_SOC)\nextern const struct tegra_csi_soc tegra114_csi_soc;\n#endif\n"
     "#if defined(CONFIG_ARCH_TEGRA_210_SOC)\nextern const struct tegra_csi_soc tegra210_csi_soc;", "tegra114_csi_soc")

edit("video.c", """#if defined(CONFIG_ARCH_TEGRA_210_SOC)
	{ .compatible = "nvidia,tegra210-csi", },""", """#if defined(CONFIG_ARCH_TEGRA_114_SOC)
	{ .compatible = "nvidia,tegra114-csi", },
	{ .compatible = "nvidia,tegra114-vi", },
#endif
#if defined(CONFIG_ARCH_TEGRA_210_SOC)
	{ .compatible = "nvidia,tegra210-csi", },""", "tegra114-csi")

# tegra20.c: CIL-C for port B on T114
edit("tegra20.c", "#define TEGRA_CSI_CIL_PAD_CONFIG			0x00a4\n",
     """#define TEGRA_CSI_CIL_PAD_CONFIG			0x00a4
/* Tegra114: CSI port B is wired to the CIL-C brick */
#define TEGRA114_CSI_PHY_CILC_CONTROL0			0x00f8
#define TEGRA114_CSI_CSI_CIL_STATUS_CDE			0x0110
#define TEGRA114_CSI_CILC_PAD_CONFIG0			0x0128
#define       TEGRA114_CSI_CILC_PAD_PD			GENMASK(2, 0)
#define       TEGRA114_CSI_C_PHY_CIL_ENABLE		(0x1 << 20)
#define       TEGRA114_CSI_C_PHY_CIL_DISABLE		(0x2 << 20)
""", "TEGRA114_CSI_PHY_CILC_CONTROL0")

edit("tegra20.c", """	tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_CONTROL0(port),
			  CSI_CONTINUOUS_CLOCK_MODE_ENABLE |
			  0x5); /* Clock settle time */
""", """	if (tegra114_csi_port_b(csi_chan, port)) {
		u32 pad = tegra20_csi_read(csi_chan, TEGRA114_CSI_CILC_PAD_CONFIG0);

		/* Power up the CIL-C pads (left powered down by UEFI) */
		tegra20_csi_write(csi_chan, TEGRA114_CSI_CSI_CIL_STATUS_CDE, ~0u);
		tegra20_csi_write(csi_chan, TEGRA114_CSI_CILC_PAD_CONFIG0,
				  pad & ~TEGRA114_CSI_CILC_PAD_PD);
		tegra20_csi_write(csi_chan, TEGRA114_CSI_PHY_CILC_CONTROL0,
				  CSI_CONTINUOUS_CLOCK_MODE_ENABLE |
				  0x5); /* Clock settle time */
	} else {
		tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_CONTROL0(port),
				  CSI_CONTINUOUS_CLOCK_MODE_ENABLE |
				  0x5); /* Clock settle time */
	}
""", "Power up the CIL-C pads")

edit("tegra20.c", """	value = (port == PORT_A) ? CSI_A_PHY_CIL_ENABLE | CSI_B_PHY_CIL_DISABLE :
		CSI_B_PHY_CIL_ENABLE | CSI_A_PHY_CIL_DISABLE;
	tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_COMMAND, value);
""", """	if (tegra114_csi_port_b(csi_chan, port))
		value = TEGRA114_CSI_C_PHY_CIL_ENABLE | CSI_A_PHY_CIL_ENABLE;
	else
		value = (port == PORT_A) ? CSI_A_PHY_CIL_ENABLE | CSI_B_PHY_CIL_DISABLE :
			CSI_B_PHY_CIL_ENABLE | CSI_A_PHY_CIL_DISABLE;
	tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_COMMAND, value);
""", "TEGRA114_CSI_C_PHY_CIL_ENABLE | CSI_A")

edit("tegra20.c", """	if (csi_chan->numlanes == 4) {
		tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_COMMAND,""", """	if (tegra114_csi_port_b(csi_chan, port)) {
		tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_COMMAND,
				  TEGRA114_CSI_C_PHY_CIL_DISABLE);
	} else if (csi_chan->numlanes == 4) {
		tegra20_csi_write(csi_chan, TEGRA_CSI_PHY_CIL_COMMAND,""", "TEGRA114_CSI_C_PHY_CIL_DISABLE);")

edit("tegra20.c", "static void tegra20_csi_capture_clean(struct tegra_csi_channel *csi_chan)\n",
     """static bool tegra114_csi_port_b(struct tegra_csi_channel *csi_chan, unsigned int port)
{
#if defined(CONFIG_ARCH_TEGRA_114_SOC)
	return port == PORT_B && csi_chan->csi->soc == &tegra114_csi_soc;
#else
	return false;
#endif
}

static void tegra20_csi_capture_clean(struct tegra_csi_channel *csi_chan)
""", "static bool tegra114_csi_port_b")

edit("tegra20.c", """/* --------------------------------------------------------------------------
 * VIP
 */""", """#if defined(CONFIG_ARCH_TEGRA_114_SOC)
static const char * const tegra114_csi_clks[] = {
	"csi",
	"cilab",
	"cilcd",
	"cile",
};

/* MIPI pad calibration comes from the separate MIPI_CAL block (nvidia,mipi-calibrate) */
const struct tegra_csi_soc tegra114_csi_soc = {
	.ops = &tegra20_csi_ops,
	.csi_max_channels = 2, /* CSI-A and CSI-B */
	.clk_names = tegra114_csi_clks,
	.num_clks = ARRAY_SIZE(tegra114_csi_clks),
};
#endif

/* --------------------------------------------------------------------------
 * VIP
 */""", "tegra114_csi_clks")
print("tegra-video: Tegra114 VI/CSI")
