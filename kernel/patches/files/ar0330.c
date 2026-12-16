// SPDX-License-Identifier: GPL-2.0
/*
 * onsemi/Aptina AR0330 V4L2 subdev driver — Surface 2 ("Covington") front
 * camera, Tegra114.
 *
 * Base: Rockchip develop-4.4 ar0330.c (GPL-2.0), trimmed and ported to the
 * mainline-style v4l2_subdev_state pad-ops API used by this 5.17-next tree
 * (see ref/ar0330-rockchip-4.4.c for the untouched original). Changes vs.
 * the Rockchip original:
 *   - removed rkmodule/rk-camera-module.h, sysfs, compat ioctl, HDR macro;
 *   - removed the RAW12/1920x1080 "588 Mbps" mode; replaced with the single
 *     mode Windows actually programs on Covington's front camera (see
 *     camera_sensor_tables.c: ar0330_front_init), RAW10, 2 lanes;
 *   - of_device_id "onnn,ar0330" instead of Rockchip's "Aptina,ar0330"
 *     module-info id_table (no DT binding exists upstream yet — this is a
 *     provisional compatible string, see ref/ov5693.yaml for the sibling
 *     OV5693 binding style to follow when writing onnn,ar0330.yaml);
 *   - regulator names vaa/vdd/vddio to match the DT draft in CAMERA_PLAN.md
 *     (Palmas LDO2 = vaa 2.8V, system 1.8V rail = vdd/vddio);
 *   - clock name "extclk" (not "xvclk") to match the DT draft;
 *   - v4l2_subdev_state-based pad ops (Rockchip 4.4 used the older
 *     v4l2_subdev_pad_config directly as a 4th ioctl-style arg).
 *
 * NOT done yet (see TODOs below and CAMERA_PLAN.md section 5.2):
 *   - exposure/gain/blanking control ranges are carried over from the
 *     Rockchip file's generic formulas and are NOT verified against the
 *     AR0330 datasheet or the Windows ISP tuning files in the isp/ directory;
 *   - only register-table streaming is implemented; no runtime black-box
 *     verified mode switching (only 1 mode exists so ar0330_find_best_fit()
 *     always returns it);
 *   - v4l2_fwnode device-properties (rotation/orientation) parsing, like
 *     ov5693.c does, is not wired up;
 *   - PIXEL_RATE/LINK_FREQ below are derived from the Windows PLL registers
 *     (VCO 640 MHz from EXTCLK 24MHz * mult 80 / pre_div 3, vt_pix_clk =
 *     VCO / vt_sys_div(2) / vt_pix_div(5) = 64 MHz, per-lane bit rate
 *     640 Mbps => link_frequency 320 MHz per the usual CSI-2 D-PHY
 *     convention of half the per-lane bit rate) but have NOT been checked
 *     against a live CSI capture (no VI/CSI driver exists for T114 yet).
 */

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#ifndef V4L2_CID_DIGITAL_GAIN
#define V4L2_CID_DIGITAL_GAIN		V4L2_CID_GAIN
#endif

#define AR0330_XVCLK_FREQ		24000000
/* See file header: VCO 640MHz, vt_pix_clk 64MHz, per-lane bit rate 640Mbps */
#define AR0330_LINK_FREQ		320000000U
/*
 * vt_pix_clk is 64 MHz, but LINE_LENGTH_PCK (0x300c) counts 2-pixel clocks
 * (1264 * 2 = 2528 > 2320 active pixels). V4L2 wants HBLANK in pixels at
 * PIXEL_RATE, so report 2 x 64 MHz: line = 2528 / 128 MHz = 19.75 us,
 * frame = 1570 lines = 31.0 ms (32.2 fps, as measured by 0x303A). With
 * 64 MHz userspace (libcamera) computed a 39.5 us line and reported twice
 * the real ExposureTime/FrameDuration.
 */
#define AR0330_PIXEL_RATE		128000000U

#define CHIP_ID				0x2604
#define AR0330_REG_CHIP_ID		0x3000

#define AR0330_REG_CTRL_MODE		0x301A
#define AR0330_MODE_SW_STANDBY		0x0058
#define AR0330_MODE_STREAMING		0x005C

#define AR0330_REG_EXPOSURE		0x3012
#define AR0330_EXPOSURE_MIN		4
#define AR0330_EXPOSURE_STEP		1
#define AR0330_VTS_MAX			0x0fff

#define AR0330_REG_ANALOG_GAIN		0x3060
#define ANALOG_GAIN_MIN			0x64
#define ANALOG_GAIN_MAX			0x320
#define ANALOG_GAIN_STEP		1
#define ANALOG_GAIN_DEFAULT		0xC8

#define AR0330_REG_VTS			0x300a

#define REG_NULL			0xFFFF
#define REG_DELAY			0xFFFE

/* Windows programs RAW10 (0x31ac=0x0a0a), 2 lanes (0x31ae=0x0202) */
#define PIX_FORMAT			MEDIA_BUS_FMT_SGRBG10_1X10

#define AR0330_NAME			"ar0330"

static const char * const ar0330_supply_names[] = {
	"vaa",		/* Analog power, Palmas LDO2 2.8V per CAMERA_PLAN.md */
	"vdd",		/* Digital core power, system 1.8V rail */
	"vddio",	/* Digital I/O power, system 1.8V rail */
};

#define AR0330_NUM_SUPPLIES ARRAY_SIZE(ar0330_supply_names)

struct regval {
	u16 addr;
	u16 val;
};

struct ar0330_mode {
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	const struct regval *reg_list;
};

struct ar0330 {
	struct i2c_client	*client;
	struct clk		*extclk;
	struct gpio_desc	*reset_gpio;
	struct regulator_bulk_data supplies[AR0330_NUM_SUPPLIES];

	struct v4l2_subdev	subdev;
	struct media_pad	pad;
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl	*exposure;
	struct v4l2_ctrl	*anal_gain;
	struct v4l2_ctrl	*hblank;
	struct v4l2_ctrl	*vblank;
	struct mutex		mutex;
	bool			streaming;
	bool			power_on;
	ktime_t			off_time;
	const struct ar0330_mode *cur_mode;
};

#define to_ar0330(sd) container_of(sd, struct ar0330, subdev)

/*
 * Single mode: Covington front camera (AR0330) as programmed by the
 * Windows driver. From camera_sensor_tables.c (ar0330_front_init):
 *   X_ADDR_START=6 (0x3004), X_ADDR_END=0x915=2325 (0x3008)  -> width 2320
 *   Y_ADDR_START=6 (0x3002), Y_ADDR_END=0x615=1557 (0x3006)  -> height 1552
 *   LINE_LENGTH_PCK (HTS, 0x300c) = 0x04f0 = 1264
 *   FRAME_LENGTH_LINES (VTS, 0x300a) = 0x0622 = 1570
 *   COARSE_INTEGRATION_TIME (0x3012, exposure default) = 0x0621 = 1569
 * Surface 2: with the Windows Y_ADDR_END 0x615 the last 8 rows (1550..1557)
 * read ~1015 of 1023 whatever the scene (outside the active array), so the
 * window ends at 0x60d: 1544 rows (772 with 2x2 skipping).
 * At vt_pix_clk (64 MHz): 64e6 / (1264 * 1570) ~= 32 fps, consistent
 * with the "30fps" the Windows ISP tuning files (isp/ directory) target.
 */
static const struct regval ar0330_front_regs[] = {
	{0x301a, 0x0058}, /* software standby */
	{REG_DELAY, 100},
	{0x31ae, 0x0202}, /* MIPI 2-lane */
	{0x31ac, 0x0a0a}, /* RAW10 */
	{0x31b0, 0x0028},
	{0x31b2, 0x000e},
	{0x31b4, 0x2743},
	{0x31b6, 0x114e},
	{0x31b8, 0x2049},
	{0x31ba, 0x0186},
	{0x31bc, 0x8005},
	{0x31be, 0x2003},
	/* PLL: EXTCLK 24MHz, pre_div 3, mult 80 -> VCO 640MHz */
	{0x302a, 0x0005}, /* VT_PIX_CLK_DIV */
	{0x302c, 0x0002}, /* VT_SYS_CLK_DIV */
	{0x302e, 0x0003}, /* PRE_PLL_CLK_DIV */
	{0x3030, 0x0050}, /* PLL_MULTIPLIER = 80 */
	{0x3036, 0x000a}, /* OP_PIX_CLK_DIV */
	{0x3038, 0x0001}, /* OP_SYS_CLK_DIV */
	{0x3012, 0x0621}, /* COARSE_INTEGRATION_TIME */
	{0x3014, 0x0000}, /* FINE_INTEGRATION_TIME */
	{0x300c, 0x04f0}, /* LINE_LENGTH_PCK (HTS) */
	{0x300a, 0x0622}, /* FRAME_LENGTH_LINES (VTS) */
	{0x3004, 0x0006}, /* X_ADDR_START */
	{0x3002, 0x0006}, /* Y_ADDR_START */
	{0x3008, 0x0915}, /* X_ADDR_END */
	{0x3006, 0x060d}, /* Y_ADDR_END: 1549, see below */
	{0x30a6, 0x0001}, /* X_ODD_INC */
	{0x30a2, 0x0001}, /* Y_ODD_INC */
	{0x3056, 0x0080},
	{0x3058, 0x0080},
	{0x305a, 0x0080},
	{0x305c, 0x0080},
	{0x305e, 0x0080},
	{0x3040, 0x0000}, /* READ_MODE */
	{0x30ba, 0x002c},
	{0x3060, 0x1010}, /* ANALOG_GAIN default */
	/* Context B mirrors context A (Windows programs both) */
	{0x3016, 0x0621},
	{0x3018, 0x0000},
	{0x303e, 0x04f0},
	{0x30aa, 0x0622},
	{0x308a, 0x0006},
	{0x308c, 0x0006},
	{0x308e, 0x0915},
	{0x3090, 0x060d},
	{0x30a8, 0x0001},
	{0x30ae, 0x0001},
	{0x30bc, 0x0080},
	{0x30be, 0x0080},
	{0x30c0, 0x0080},
	{0x30c2, 0x0080},
	{0x30c4, 0x0080},
	{0x3042, 0x0000},
	{0x3064, 0x1802},
	{0x3ed2, 0x0146},
	{0x3070, 0x0000},
	{REG_NULL, 0x0000},
};

/*
 * 2x2 skipping of the same 2320x1552 window (full FOV): x_odd_inc (0x30a2)
 * = y_odd_inc (0x30a6) = 3 in both contexts (datasheet tables 29/30: skip
 * 2x, Bayer order kept). Row time and frame length unchanged (~32 fps);
 * frame 1160x776, 4x less data for VI/CMA and the software ISP.
 */
static const struct regval ar0330_front_regs_skip2[] = {
	{0x301a, 0x0058}, /* software standby */
	{REG_DELAY, 100},
	{0x31ae, 0x0202}, /* MIPI 2-lane */
	{0x31ac, 0x0a0a}, /* RAW10 */
	{0x31b0, 0x0028},
	{0x31b2, 0x000e},
	{0x31b4, 0x2743},
	{0x31b6, 0x114e},
	{0x31b8, 0x2049},
	{0x31ba, 0x0186},
	{0x31bc, 0x8005},
	{0x31be, 0x2003},
	/* PLL: EXTCLK 24MHz, pre_div 3, mult 80 -> VCO 640MHz */
	{0x302a, 0x0005}, /* VT_PIX_CLK_DIV */
	{0x302c, 0x0002}, /* VT_SYS_CLK_DIV */
	{0x302e, 0x0003}, /* PRE_PLL_CLK_DIV */
	{0x3030, 0x0050}, /* PLL_MULTIPLIER = 80 */
	{0x3036, 0x000a}, /* OP_PIX_CLK_DIV */
	{0x3038, 0x0001}, /* OP_SYS_CLK_DIV */
	{0x3012, 0x0621}, /* COARSE_INTEGRATION_TIME */
	{0x3014, 0x0000}, /* FINE_INTEGRATION_TIME */
	{0x300c, 0x04f0}, /* LINE_LENGTH_PCK (HTS) */
	{0x300a, 0x0622}, /* FRAME_LENGTH_LINES (VTS) */
	{0x3004, 0x0006}, /* X_ADDR_START */
	{0x3002, 0x0006}, /* Y_ADDR_START */
	{0x3008, 0x0915}, /* X_ADDR_END */
	{0x3006, 0x060d}, /* Y_ADDR_END: 1549, see below */
	{0x30a6, 0x0003}, /* X_ODD_INC */
	{0x30a2, 0x0003}, /* Y_ODD_INC */
	{0x3056, 0x0080},
	{0x3058, 0x0080},
	{0x305a, 0x0080},
	{0x305c, 0x0080},
	{0x305e, 0x0080},
	{0x3040, 0x0000}, /* READ_MODE */
	{0x30ba, 0x002c},
	{0x3060, 0x1010}, /* ANALOG_GAIN default */
	/* Context B mirrors context A (Windows programs both) */
	{0x3016, 0x0621},
	{0x3018, 0x0000},
	{0x303e, 0x04f0},
	{0x30aa, 0x0622},
	{0x308a, 0x0006},
	{0x308c, 0x0006},
	{0x308e, 0x0915},
	{0x3090, 0x060d},
	{0x30a8, 0x0003},
	{0x30ae, 0x0003},
	{0x30bc, 0x0080},
	{0x30be, 0x0080},
	{0x30c0, 0x0080},
	{0x30c2, 0x0080},
	{0x30c4, 0x0080},
	{0x3042, 0x0000},
	{0x3064, 0x1802},
	{0x3ed2, 0x0146},
	{0x3070, 0x0000},
	{REG_NULL, 0x0000},
};

#define HTS_DEF 1264
#define VTS_DEF 1570
static const struct ar0330_mode supported_modes[] = {
	{
		.width = 2320,
		.height = 1544,
		.max_fps = {
			.numerator = 1,
			.denominator = 30,
		},
		.exp_def = 0x0621,
		.hts_def = HTS_DEF,
		.vts_def = VTS_DEF,
		.reg_list = ar0330_front_regs,
	},
	{
		.width = 1160,
		.height = 772,
		.max_fps = {
			.numerator = 1,
			.denominator = 30,
		},
		.exp_def = 0x0621,
		.hts_def = HTS_DEF,
		.vts_def = VTS_DEF,
		.reg_list = ar0330_front_regs_skip2,
	},
};

static const s64 link_freq_menu_items[] = {
	AR0330_LINK_FREQ
};

/* sensor register write */
static int ar0330_write(struct i2c_client *client, u16 reg, u16 val)
{
	struct i2c_msg msg;
	u8 buf[4];
	int ret;

	buf[0] = reg >> 8;
	buf[1] = reg & 0xFF;
	buf[2] = val >> 8 & 0xff;
	buf[3] = val & 0xff;

	msg.addr = client->addr;
	msg.flags = client->flags;
	msg.buf = buf;
	msg.len = sizeof(buf);

	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret >= 0)
		return 0;

	dev_err(&client->dev, "write reg(0x%x val:0x%x) failed: %d\n",
		reg, val, ret);

	return ret;
}

static int ar0330_write_array(struct i2c_client *client,
			      const struct regval *regs)
{
	int i, ret = 0;

	for (i = 0; regs[i].addr != REG_NULL; i++) {
		if (regs[i].addr == REG_DELAY) {
			usleep_range(1000 * regs[i].val, 1000 * regs[i].val + 100);
			continue;
		}
		ret = ar0330_write(client, regs[i].addr, regs[i].val);
		if (ret)
			return ret;
	}

	return ret;
}

static int ar0330_read_reg(struct i2c_client *client, u16 reg, u16 *val)
{
	struct i2c_msg msg[2];
	u8 buf[2];
	int ret;

	buf[0] = (reg >> 8) & 0xff;
	buf[1] = reg & 0xFF;

	msg[0].addr = client->addr;
	msg[0].flags = client->flags;
	msg[0].buf = buf;
	msg[0].len = sizeof(buf);

	msg[1].addr = client->addr;
	msg[1].flags = client->flags | I2C_M_RD;
	msg[1].buf = buf;
	msg[1].len = 2;

	ret = i2c_transfer(client->adapter, msg, 2);
	if (ret >= 0) {
		*val = (buf[0] << 8) | buf[1];
		return 0;
	}

	dev_err(&client->dev, "read reg 0x%x failed: %d\n", reg, ret);

	return ret;
}

static int ar0330_set_fmt(struct v4l2_subdev *sd,
			  const struct v4l2_subdev_client_info *ci,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct ar0330 *ar0330 = to_ar0330(sd);
	const struct ar0330_mode *mode;
	s64 h_blank, vblank_def;

	mode = v4l2_find_nearest_size(supported_modes,
				      ARRAY_SIZE(supported_modes),
				      width, height,
				      fmt->format.width, fmt->format.height);

	mutex_lock(&ar0330->mutex);

	fmt->format.code = PIX_FORMAT;
	fmt->format.width = mode->width;
	fmt->format.height = mode->height;
	fmt->format.field = V4L2_FIELD_NONE;

	/*
	 * Only one mode exists (see supported_modes[]), so unlike the
	 * Rockchip original there is nothing to actually negotiate: TRY and
	 * ACTIVE both just report/apply that one mode. This also means we
	 * never need v4l2_subdev_get_try_format() here (it is only declared
	 * under CONFIG_VIDEO_V4L2_SUBDEV_API, which is off on this kernel's
	 * .config) - same approach as drivers/media/i2c/ov2685.c upstream.
	 */
	if (fmt->which != V4L2_SUBDEV_FORMAT_TRY) {
		ar0330->cur_mode = mode;
		/* AR0330 line_length_pck (HTS_DEF) is counted in 2-pixel clocks; V4L2
		 * HBLANK is in pixels at PIXEL_RATE, so convert before subtracting the
		 * active width (1264 * 2 = 2528 > 2320). */
		h_blank = mode->hts_def * 2 - mode->width;
		__v4l2_ctrl_modify_range(ar0330->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(ar0330->vblank, vblank_def,
					 AR0330_VTS_MAX - mode->height,
					 1, vblank_def);
	}

	mutex_unlock(&ar0330->mutex);

	return 0;
}

static int ar0330_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct ar0330 *ar0330 = to_ar0330(sd);
	const struct ar0330_mode *mode = ar0330->cur_mode;

	mutex_lock(&ar0330->mutex);
	fmt->format.width = mode->width;
	fmt->format.height = mode->height;
	fmt->format.code = PIX_FORMAT;
	fmt->format.field = V4L2_FIELD_NONE;
	mutex_unlock(&ar0330->mutex);

	return 0;
}

static int ar0330_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index != 0)
		return -EINVAL;
	code->code = PIX_FORMAT;

	return 0;
}

static int ar0330_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(supported_modes))
		return -EINVAL;

	if (fse->code != PIX_FORMAT)
		return -EINVAL;

	fse->min_width  = supported_modes[fse->index].width;
	fse->max_width  = supported_modes[fse->index].width;
	fse->max_height = supported_modes[fse->index].height;
	fse->min_height = supported_modes[fse->index].height;

	return 0;
}

static int ar0330_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval_enum *fie)
{
	if (fie->index >= ARRAY_SIZE(supported_modes))
		return -EINVAL;

	if (fie->code != PIX_FORMAT)
		return -EINVAL;

	fie->width = supported_modes[fie->index].width;
	fie->height = supported_modes[fie->index].height;
	fie->interval = supported_modes[fie->index].max_fps;

	return 0;
}

/*
 * Surface 2 bring-up: the front camera streams (0x303A counts) but at ~12 fps
 * instead of the 32 fps implied by the Windows PLL (EXTCLK 24 MHz / 3 * 80 ->
 * vt_pix_clk 64 MHz), and no MIPI packet reaches CSI-B. These overrides
 * (0 = keep table) let one boot test whether the PLL is running at all:
 * fps printed at stream stop must scale with pll_mult if it is.
 */
static uint pll_mult;
module_param(pll_mult, uint, 0644);
MODULE_PARM_DESC(pll_mult, "Surface2 debug: override PLL_MULTIPLIER 0x3030 (0 = table)");
static uint pll_prediv;
module_param(pll_prediv, uint, 0644);
MODULE_PARM_DESC(pll_prediv, "Surface2 debug: override PRE_PLL_CLK_DIV 0x302E (0 = table)");
static uint stream_mode = AR0330_MODE_STREAMING;
module_param(stream_mode, uint, 0644);
MODULE_PARM_DESC(stream_mode, "Surface2 debug: value written to 0x301A to start streaming");
static ktime_t ar0330_stream_t0;

/*
 * Surface2 debug: rk_init=1 wraps the Windows mode table with the AR0330
 * recommended base init used by the Rockchip driver (soft reset, OTPM V5,
 * analog/sequencer reserved registers). The Windows table alone brings the
 * sensor up (0x303A counts at 32 fps) but no MIPI packet reaches CSI-B.
 */
static bool rk_init;
module_param(rk_init, bool, 0644);
MODULE_PARM_DESC(rk_init, "Surface2 debug: add AR0330 recommended base init (soft reset, OTPM, reserved regs)");

static const struct regval ar0330_rk_pre[] = {
	{0x31ae, 0x0202},
	{0x301a, 0x0058},
	{REG_DELAY, 50},
	{0x3064, 0x1802},
	{0x3078, 0x0001},
	{0x31e0, 0x0003},
	{0x31e0, 0x0203},	/* OTPM V5 */
	{0x3ed2, 0x0146},
	{0x3eda, 0x88bc},
	{0x3edc, 0xaa63},
	{0x305e, 0x00a0},
	{REG_NULL, 0x0000},
};

static const struct regval ar0330_rk_post[] = {
	{0x30fe, 0x0080},
	{0x31e0, 0x0703},
	{0x3ece, 0x08ff},
	{0x3ed0, 0xe4f6},
	{0x3ed2, 0x0146},
	{0x3ed4, 0x8f6c},
	{0x3ed6, 0x66cc},
	{0x3ed8, 0x8c42},
	{0x3eda, 0x889b},
	{0x3edc, 0x8863},
	{0x3ede, 0xaa04},
	{0x3ee0, 0x15f0},
	{0x3ee6, 0x008c},
	{0x3ee8, 0x2024},
	{0x3eea, 0xff1f},
	{0x3f06, 0x046a},
	{REG_NULL, 0x0000},
};

static int __ar0330_power_on(struct ar0330 *ar0330);
static void __ar0330_power_off(struct ar0330 *ar0330);

static int __ar0330_start_stream(struct ar0330 *ar0330)
{
	int ret;

	if (rk_init) {
		/* soft reset: the sensor resets mid-transfer and NACKs - ignore */
		ar0330_write(ar0330->client, AR0330_REG_CTRL_MODE, 0x0059);
		msleep(100);
		ret = ar0330_write_array(ar0330->client, ar0330_rk_pre);
		if (ret)
			return ret;
	}
	ret = ar0330_write_array(ar0330->client, ar0330->cur_mode->reg_list);
	if (!ret && rk_init)
		ret = ar0330_write_array(ar0330->client, ar0330_rk_post);
	if (ret)
		return ret;
	if (pll_prediv)
		ret = ar0330_write(ar0330->client, 0x302e, pll_prediv);
	if (!ret && pll_mult)
		ret = ar0330_write(ar0330->client, 0x3030, pll_mult);
	if (ret)
		return ret;

	mutex_unlock(&ar0330->mutex);
	ret = v4l2_ctrl_handler_setup(&ar0330->ctrl_handler);
	mutex_lock(&ar0330->mutex);
	if (ret)
		return ret;

	ar0330_stream_t0 = ktime_get();
	return ar0330_write(ar0330->client, AR0330_REG_CTRL_MODE, stream_mode);
}

static int __ar0330_stop_stream(struct ar0330 *ar0330)
{
	u16 frame_count = 0, mode = 0, mipi = 0;

	/* Diagnostics for the Surface 2 front-camera bring-up: did the sensor
	 * actually stream? Read through the driver (bus locking, sensor still
	 * powered) instead of poking i2c-2 from userspace during a stream. */
	ar0330_read_reg(ar0330->client, 0x303a, &frame_count);
	ar0330_read_reg(ar0330->client, AR0330_REG_CTRL_MODE, &mode);
	ar0330_read_reg(ar0330->client, 0x31ae, &mipi);
	{
		u16 pre = 0, mul = 0;
		u32 ms = (u32)ktime_ms_delta(ktime_get(), ar0330_stream_t0);

		ar0330_read_reg(ar0330->client, 0x302e, &pre);
		ar0330_read_reg(ar0330->client, 0x3030, &mul);
		dev_info(&ar0330->client->dev,
			 "stream stop: frame_count 0x303A=%u in %u ms (%u.%01u fps) pre_div %u mult %u 0x301A=0x%04x 0x31AE=0x%04x\n",
			 frame_count, ms, ms ? frame_count * 1000U / ms : 0,
			 ms ? (frame_count * 10000U / ms) % 10 : 0, pre, mul, mode, mipi);
	}

	return ar0330_write(ar0330->client, AR0330_REG_CTRL_MODE,
			    AR0330_MODE_SW_STANDBY);
}

static int ar0330_s_stream(struct v4l2_subdev *sd, int on)
{
	struct ar0330 *ar0330 = to_ar0330(sd);
	struct i2c_client *client = ar0330->client;
	int ret = 0;

	mutex_lock(&ar0330->mutex);
	on = !!on;
	if (on == ar0330->streaming)
		goto unlock_and_return;

	if (on) {
		ret = pm_runtime_get_sync(&client->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(&client->dev);
			goto unlock_and_return;
		}

		ret = __ar0330_start_stream(ar0330);
		if (ret == -EREMOTEIO || ret == -EIO || ret == -ETIMEDOUT ||
		    ret == -EAGAIN) {
			/* sensor stopped answering: full power cycle, retry once */
			dev_warn(&client->dev, "start failed (%d), power-cycling sensor\n", ret);
			__ar0330_power_off(ar0330);
			ret = __ar0330_power_on(ar0330);
			if (!ret)
				ret = __ar0330_start_stream(ar0330);
			if (!ret)
				dev_info(&client->dev, "start OK after power cycle\n");
		}
		if (ret) {
			v4l2_err(sd, "start stream failed while write regs\n");
			pm_runtime_put(&client->dev);
			goto unlock_and_return;
		}
	} else {
		__ar0330_stop_stream(ar0330);
		/* stay powered for the autosuspend delay: a quick reopen (mode
		 * switch, app restart) then needs no VAA/reset power cycle */
		pm_runtime_mark_last_busy(&client->dev);
		pm_runtime_put_autosuspend(&client->dev);
	}

	ar0330->streaming = on;
unlock_and_return:
	mutex_unlock(&ar0330->mutex);

	return ret;
}

static int ar0330_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct ar0330 *ar0330 = to_ar0330(sd);
	const struct ar0330_mode *mode = ar0330->cur_mode;

	mutex_lock(&ar0330->mutex);
	fi->interval = mode->max_fps;
	mutex_unlock(&ar0330->mutex);

	return 0;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 ar0330_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, AR0330_XVCLK_FREQ / 1000 / 1000);
}

/*
 * Surface 2: about 1 start in 3 failed with "write reg(0x301a) failed: -121"
 * (I2C NACK) on the first register write after runtime resume, typically
 * when the camera was reopened ~150 ms after the previous stream stopped:
 * runtime suspend switches VAA (vdd-cam2-en, PS1) off and asserts FCRS, and
 * the fixed 7 ms wait after reset is sometimes not enough. Make the power
 * sequence self-checking:
 *   - keep VAA off for at least AR0330_MIN_OFF_MS before powering up again,
 *     so the module rail really discharges and the sensor does a clean POR;
 *   - after releasing reset, poll CHIP_ID until the sensor ACKs (quietly);
 *   - if it never ACKs, pulse reset again (up to AR0330_POWER_TRIES times).
 */
#define AR0330_MIN_OFF_MS	100
#define AR0330_POWER_TRIES	3
#define AR0330_ID_POLLS		15

static int ar0330_read_reg_quiet(struct i2c_client *client, u16 reg, u16 *val)
{
	struct i2c_msg msg[2];
	u8 buf[2] = { reg >> 8, reg & 0xff };
	int ret;

	msg[0].addr = client->addr;
	msg[0].flags = client->flags;
	msg[0].buf = buf;
	msg[0].len = 2;
	msg[1].addr = client->addr;
	msg[1].flags = client->flags | I2C_M_RD;
	msg[1].buf = buf;
	msg[1].len = 2;

	ret = i2c_transfer(client->adapter, msg, 2);
	if (ret != 2)
		return ret < 0 ? ret : -EIO;
	*val = (buf[0] << 8) | buf[1];
	return 0;
}

/* poll CHIP_ID after reset release: 0 when the sensor answers correctly */
static int ar0330_wait_ready(struct ar0330 *ar0330, int *polls)
{
	u16 id = 0;
	int i, ret = -EREMOTEIO;

	for (i = 0; i < AR0330_ID_POLLS; i++) {
		ret = ar0330_read_reg_quiet(ar0330->client, AR0330_REG_CHIP_ID, &id);
		if (!ret && id == CHIP_ID)
			break;
		if (!ret)
			ret = -ENODEV;
		usleep_range(2000, 2500);
	}
	*polls = i;
	return (!ret && id == CHIP_ID) ? 0 : ret;
}

static int __ar0330_power_on(struct ar0330 *ar0330)
{
	int ret, try, polls = 0;
	u32 delay_us;
	s64 off_ms;
	struct device *dev = &ar0330->client->dev;

	ret = clk_set_rate(ar0330->extclk, AR0330_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(dev, "Failed to set extclk rate (%d)\n", AR0330_XVCLK_FREQ);
		return ret;
	}
	if (clk_get_rate(ar0330->extclk) != AR0330_XVCLK_FREQ)
		dev_warn(dev, "extclk mismatched, mode is based on %d\n",
			 AR0330_XVCLK_FREQ);

	/* let VAA discharge after a recent power-off (clean power-on reset) */
	if (ar0330->off_time) {
		off_ms = ktime_ms_delta(ktime_get(), ar0330->off_time);
		if (off_ms >= 0 && off_ms < AR0330_MIN_OFF_MS)
			msleep(AR0330_MIN_OFF_MS - off_ms);
	}

	ret = clk_prepare_enable(ar0330->extclk);
	if (ret < 0) {
		dev_err(dev, "Failed to enable extclk\n");
		return ret;
	}

	/* reset-gpios is GPIO_ACTIVE_LOW in DT; gpiod values are logical: 1 = asserted */
	gpiod_set_value_cansleep(ar0330->reset_gpio, 1);

	ret = regulator_bulk_enable(AR0330_NUM_SUPPLIES, ar0330->supplies);
	if (ret < 0) {
		dev_err(dev, "Failed to enable regulators\n");
		goto disable_clk;
	}

	for (try = 0; try < AR0330_POWER_TRIES; try++) {
		/* ACPI CAM0.CPWR front sequence: FLED=1, FCRS=0, 1.5ms, FCRS=1, 7ms */
		gpiod_set_value_cansleep(ar0330->reset_gpio, 1);
		usleep_range(1500 << try, 3000 << try);
		gpiod_set_value_cansleep(ar0330->reset_gpio, 0);
		usleep_range(7000, 10000);

		/* 8192 EXTCLK cycles prior to first SCCB transaction (datasheet) */
		delay_us = ar0330_cal_delay(8192);
		usleep_range(delay_us, delay_us * 2);

		ret = ar0330_wait_ready(ar0330, &polls);
		if (!ret)
			break;
	}
	if (ret) {
		/* not fatal here: a failed runtime resume would latch
		 * runtime_error and block the device until reload; the first
		 * register write reports the error instead */
		dev_warn(dev, "sensor does not answer after %d reset pulses (%d)\n",
			 try, ret);
		ar0330->power_on = true;
		return 0;
	}
	if (try || polls)
		dev_info(dev, "sensor ready after %d extra reset pulse(s), %d id poll(s)\n",
			 try, polls);
	ar0330->power_on = true;

	return 0;

disable_clk:
	clk_disable_unprepare(ar0330->extclk);

	return ret;
}

static void __ar0330_power_off(struct ar0330 *ar0330)
{
	gpiod_set_value_cansleep(ar0330->reset_gpio, 1);
	clk_disable_unprepare(ar0330->extclk);
	regulator_bulk_disable(AR0330_NUM_SUPPLIES, ar0330->supplies);
	ar0330->off_time = ktime_get();
	ar0330->power_on = false;
}

static int ar0330_runtime_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ar0330 *ar0330 = to_ar0330(sd);

	return __ar0330_power_on(ar0330);
}

static int ar0330_runtime_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ar0330 *ar0330 = to_ar0330(sd);

	__ar0330_power_off(ar0330);

	return 0;
}

/*
 * v4l2_subdev_get_try_format() is only declared under
 * CONFIG_VIDEO_V4L2_SUBDEV_API (include/media/v4l2-subdev.h), which is off
 * in this kernel's .config (see CAMERA_PLAN.md section 12) - guard the
 * whole open()/internal_ops the way drivers/media/i2c/ov2685.c does
 * upstream, rather than defining the macro ourselves (that would risk a
 * struct v4l2_subdev_fh ABI mismatch against the built-in videodev, which
 * was compiled with the option off).
 */
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static int ar0330_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct ar0330 *ar0330 = to_ar0330(sd);
	struct v4l2_mbus_framefmt *try_fmt =
		v4l2_subdev_state_get_format(fh->state, 0);
	const struct ar0330_mode *def_mode = &supported_modes[0];

	mutex_lock(&ar0330->mutex);
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = PIX_FORMAT;
	try_fmt->field = V4L2_FIELD_NONE;
	mutex_unlock(&ar0330->mutex);

	return 0;
}
#endif

static const struct dev_pm_ops ar0330_pm_ops = {
	SET_RUNTIME_PM_OPS(ar0330_runtime_suspend, ar0330_runtime_resume, NULL)
};

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static const struct v4l2_subdev_internal_ops ar0330_internal_ops = {
	.open = ar0330_open,
};
#endif

static const struct v4l2_subdev_video_ops ar0330_video_ops = {
	.s_stream = ar0330_s_stream,
};

/*
 * Both modes read the same 2320x1544 window (the 1160x772 mode skips 2x2),
 * so the analog crop is always the full readout window. Needed by libcamera
 * (PixelArraySize / PixelArrayActiveAreas / ScalerCrop).
 */
static int ar0330_get_selection(struct v4l2_subdev *sd,
				const struct v4l2_subdev_client_info *ci,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP_BOUNDS:
	case V4L2_SEL_TGT_NATIVE_SIZE:
		sel->r.left = 0;
		sel->r.top = 0;
		sel->r.width = supported_modes[0].width;
		sel->r.height = supported_modes[0].height;
		return 0;
	}

	return -EINVAL;
}

static const struct v4l2_subdev_pad_ops ar0330_pad_ops = {
	.enum_mbus_code = ar0330_enum_mbus_code,
	.enum_frame_size = ar0330_enum_frame_sizes,
	.enum_frame_interval = ar0330_enum_frame_interval,
	.get_fmt = ar0330_get_fmt,
	.set_fmt = ar0330_set_fmt,
	.get_selection = ar0330_get_selection,
	.get_frame_interval = ar0330_g_frame_interval,
};

static const struct v4l2_subdev_ops ar0330_subdev_ops = {
	.video	= &ar0330_video_ops,
	.pad	= &ar0330_pad_ops,
};

/*
 * TODO: this is the Rockchip driver's generic gain curve, unverified against
 * the AR0330 datasheet or the Windows ISP AE tables (isp/ directory). Good enough
 * to get streaming going; revisit before relying on AE.
 */
struct gain_range { u16 range_h; u16 val; };
static const struct gain_range gain_level[] = {
	{101, 0x00}, {104, 0x01}, {108, 0x02}, {111, 0x03}, {115, 0x04},
	{120, 0x05}, {124, 0x06}, {129, 0x07}, {134, 0x08}, {140, 0x09},
	{146, 0x0a}, {153, 0x0b}, {161, 0x0c}, {169, 0x0d}, {179, 0x0e},
	{189, 0x0f}, {201, 0x10}, {214, 0x12}, {230, 0x14}, {247, 0x16},
	{268, 0x18}, {292, 0x1a}, {321, 0x1c}, {357, 0x1e}, {401, 0x20},
	{457, 0x24}, {533, 0x28}, {641, 0x2c}, {801, 0x30}
};

static int ar0330_set_gain(struct ar0330 *ar0330, int gain)
{
	u16 again = gain_level[ARRAY_SIZE(gain_level) - 1].val;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(gain_level); i++) {
		if (gain_level[i].range_h >= gain) {
			again = gain_level[i].val;
			break;
		}
	}

	return ar0330_write(ar0330->client, AR0330_REG_ANALOG_GAIN, again);
}

static const char * const ar0330_test_pattern_menu[] = {
	"Disabled",
	"Solid Color",
	"Color Bars",
	"Fade to Gray Color Bars",
	"Walking 1s",
};

/* R0x3070 test_pattern_mode values (AR0330 datasheet table 35) */
static const u16 ar0330_test_pattern_val[] = { 0, 1, 2, 3, 256 };

static int ar0330_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ar0330 *ar0330 = container_of(ctrl->handler,
					     struct ar0330, ctrl_handler);
	struct i2c_client *client = ar0330->client;
	int ret = 0;

	if (pm_runtime_get_if_in_use(&client->dev) <= 0)
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		ret = ar0330_write(client, AR0330_REG_EXPOSURE, ctrl->val);
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		ret = ar0330_set_gain(ar0330, ctrl->val);
		break;
	case V4L2_CID_VBLANK:
		ret = ar0330_write(client, AR0330_REG_VTS,
				   ctrl->val + ar0330->cur_mode->height);
		break;
	case V4L2_CID_TEST_PATTERN:
		ret = ar0330_write(client, 0x3070,
				   ar0330_test_pattern_val[ctrl->val]);
		break;
	default:
		ret = -EINVAL;
	}

	pm_runtime_put(&client->dev);

	return ret;
}

static const struct v4l2_ctrl_ops ar0330_ctrl_ops = {
	.s_ctrl = ar0330_set_ctrl,
};

static int ar0330_initialize_controls(struct ar0330 *ar0330)
{
	const struct ar0330_mode *mode = &supported_modes[0];
	struct v4l2_ctrl_handler *handler = &ar0330->ctrl_handler;
	struct v4l2_ctrl *ctrl;
	s64 exposure_max, vblank_def;
	u32 h_blank;
	int ret;

	ar0330->cur_mode = mode;

	ret = v4l2_ctrl_handler_init(handler, 10);
	if (ret)
		return ret;
	handler->lock = &ar0330->mutex;

	ctrl = v4l2_ctrl_new_int_menu(handler, NULL, V4L2_CID_LINK_FREQ,
				      0, 0, link_freq_menu_items);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_std(handler, NULL, V4L2_CID_PIXEL_RATE,
			  0, AR0330_PIXEL_RATE, 1, AR0330_PIXEL_RATE);

	h_blank = mode->hts_def * 2 - mode->width;	/* 2-pixel clocks, see set_fmt */
	ar0330->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
				h_blank, h_blank, 1, h_blank);
	if (ar0330->hblank)
		ar0330->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	ar0330->vblank = v4l2_ctrl_new_std(handler, &ar0330_ctrl_ops,
				V4L2_CID_VBLANK, vblank_def,
				AR0330_VTS_MAX - mode->height,
				1, vblank_def);

	/* Windows table default coarse integration is 0x0621 = VTS_DEF - 1. */
	exposure_max = mode->vts_def - 1;
	ar0330->exposure = v4l2_ctrl_new_std(handler, &ar0330_ctrl_ops,
				V4L2_CID_EXPOSURE, AR0330_EXPOSURE_MIN,
				exposure_max, AR0330_EXPOSURE_STEP,
				mode->exp_def);

	ar0330->anal_gain = v4l2_ctrl_new_std(handler, &ar0330_ctrl_ops,
				V4L2_CID_ANALOGUE_GAIN, ANALOG_GAIN_MIN,
				ANALOG_GAIN_MAX, ANALOG_GAIN_STEP,
				ANALOG_GAIN_DEFAULT);

	v4l2_ctrl_new_std_menu_items(handler, &ar0330_ctrl_ops,
				     V4L2_CID_TEST_PATTERN,
				     ARRAY_SIZE(ar0330_test_pattern_menu) - 1,
				     0, 0, ar0330_test_pattern_menu);

	/* orientation / rotation from DT (libcamera: Location, Rotation) */
	{
		struct v4l2_fwnode_device_properties props;

		if (!v4l2_fwnode_device_parse(&ar0330->client->dev, &props))
			v4l2_ctrl_new_fwnode_properties(handler, &ar0330_ctrl_ops,
							&props);
	}

	if (handler->error) {
		ret = handler->error;
		dev_err(&ar0330->client->dev, "Failed to init controls(%d)\n", ret);
		v4l2_ctrl_handler_free(handler);
		return ret;
	}

	ar0330->subdev.ctrl_handler = handler;

	return 0;
}

static int ar0330_check_sensor_id(struct ar0330 *ar0330)
{
	struct device *dev = &ar0330->client->dev;
	u16 id = 0;
	int ret;

	ret = ar0330_read_reg(ar0330->client, AR0330_REG_CHIP_ID, &id);
	if (ret || id != CHIP_ID) {
		dev_err(dev, "Unexpected sensor id(0x%04x), ret(%d), expected 0x%04x\n",
			id, ret, CHIP_ID);
		return -ENODEV;
	}

	dev_info(dev, "Detected AR0330 sensor, id 0x%04x\n", id);

	return 0;
}

static int ar0330_configure_regulators(struct ar0330 *ar0330)
{
	unsigned int i;

	for (i = 0; i < AR0330_NUM_SUPPLIES; i++)
		ar0330->supplies[i].supply = ar0330_supply_names[i];

	return devm_regulator_bulk_get(&ar0330->client->dev,
				       AR0330_NUM_SUPPLIES,
				       ar0330->supplies);
}

/* Same convention as ov5693_check_hwcfg(): CSI2 endpoint, 2 data lanes */
static int ar0330_check_hwcfg(struct ar0330 *ar0330)
{
	struct device *dev = &ar0330->client->dev;
	struct fwnode_handle *fwnode = dev_fwnode(dev);
	struct v4l2_fwnode_endpoint bus_cfg = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	struct fwnode_handle *endpoint;
	int ret;

	endpoint = fwnode_graph_get_next_endpoint(fwnode, NULL);
	if (!endpoint)
		return -EPROBE_DEFER;

	ret = v4l2_fwnode_endpoint_alloc_parse(endpoint, &bus_cfg);
	fwnode_handle_put(endpoint);
	if (ret)
		return ret;

	if (bus_cfg.bus.mipi_csi2.num_data_lanes != 2) {
		dev_err(dev, "only a 2-lane CSI2 config is supported\n");
		ret = -EINVAL;
	}

	v4l2_fwnode_endpoint_free(&bus_cfg);

	return ret;
}

static int ar0330_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ar0330 *ar0330;
	struct v4l2_subdev *sd;
	int ret;

	ar0330 = devm_kzalloc(dev, sizeof(*ar0330), GFP_KERNEL);
	if (!ar0330)
		return -ENOMEM;

	ar0330->client = client;

	ret = ar0330_check_hwcfg(ar0330);
	if (ret)
		return ret;

	ar0330->extclk = devm_clk_get(dev, "extclk");
	if (IS_ERR(ar0330->extclk))
		return dev_err_probe(dev, PTR_ERR(ar0330->extclk),
				     "Failed to get extclk\n");

	ar0330->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ar0330->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ar0330->reset_gpio),
				     "Failed to get reset-gpios\n");

	ret = ar0330_configure_regulators(ar0330);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to get power regulators\n");

	mutex_init(&ar0330->mutex);

	sd = &ar0330->subdev;
	v4l2_i2c_subdev_init(sd, client, &ar0330_subdev_ops);
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	sd->internal_ops = &ar0330_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
#endif
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	ret = ar0330_initialize_controls(ar0330);
	if (ret)
		goto err_destroy_mutex;

	ar0330->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, 1, &ar0330->pad);
	if (ret < 0)
		goto err_free_handler;

	ret = __ar0330_power_on(ar0330);
	if (ret)
		goto err_clean_entity;

	ret = ar0330_check_sensor_id(ar0330);
	if (ret)
		goto err_power_off;

	pm_runtime_set_active(dev);
	pm_runtime_get_noresume(dev);
	pm_runtime_enable(dev);

	ret = v4l2_async_register_subdev_sensor(sd);
	if (ret) {
		dev_err(dev, "v4l2 async register subdev failed: %d\n", ret);
		goto err_pm_runtime;
	}

	pm_runtime_set_autosuspend_delay(dev, 2000);
	pm_runtime_use_autosuspend(dev);
	pm_runtime_put_autosuspend(dev);

	return 0;

err_pm_runtime:
	pm_runtime_disable(dev);
	pm_runtime_put_noidle(dev);
err_power_off:
	__ar0330_power_off(ar0330);
err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_free_handler:
	v4l2_ctrl_handler_free(&ar0330->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&ar0330->mutex);

	return ret;
}

static void ar0330_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ar0330 *ar0330 = to_ar0330(sd);

	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&ar0330->ctrl_handler);
	mutex_destroy(&ar0330->mutex);

	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		__ar0330_power_off(ar0330);
	pm_runtime_set_suspended(&client->dev);
}

/* TODO: no upstream DT binding exists yet; write onnn,ar0330.yaml modeled on
 * ref/ov5693.yaml before sending this anywhere near a mailing list.
 */
static const struct of_device_id ar0330_of_match[] = {
	{ .compatible = "onnn,ar0330" },
	{ },
};
MODULE_DEVICE_TABLE(of, ar0330_of_match);

static struct i2c_driver ar0330_i2c_driver = {
	.driver = {
		.name = AR0330_NAME,
		.pm = &ar0330_pm_ops,
		.of_match_table = ar0330_of_match,
	},
	.probe		= ar0330_probe,
	.remove		= ar0330_remove,
};
module_i2c_driver(ar0330_i2c_driver);

MODULE_DESCRIPTION("onsemi/Aptina AR0330 sensor driver (Surface 2 front camera)");
MODULE_LICENSE("GPL");
