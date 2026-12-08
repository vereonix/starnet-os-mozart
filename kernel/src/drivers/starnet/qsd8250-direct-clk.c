// SPDX-License-Identifier: GPL-2.0
/*
 * The QSD8250's clocks set straight in its clock controller, for the HTC 7 Mozart (Starnet, 5 Dec 2026).
 *
 * The Leo kernel asks the radio side for every clock over proc_comm (clks-qsd8250.c). On the HD2 it says yes; on the
 * Mozart, at its first start (5 Dec), it answered no to every clock and pin asked of it, so I2C (the charger), USB
 * and both SD controllers (WiFi, the hidden card) never came up. Windows Phone on the Mozart does not use proc_comm
 * for these: its clkregim.dll sets about eight display clocks itself, writing the clock controller (GLBL_CLK_ENA at
 * 0xA8600000 among them, so the apps side may write it), and asks the radio for the rest over ONCRPC, a link this
 * kernel does not have.
 *
 * So this driver takes the same clock numbers (the radio side's, in qcom,clk-ids, so no node that uses a clock
 * changes), asks the radio side first, and when it says no (or nothing) sets the clock itself. Where each clock is,
 * and how sure:
 *   SD 1 to 4   MD and NS at 0xa0/0xa4, 0xa8/0xac, 0x3d4/0x3d8, 0x3dc/0x3e0, their enable bits 7, 8, 27, 28 of
 *               GLBL_CLK_ENA, and the MD/NS values for each rate: the HD2's Android kernel (clock-wince.c, its
 *               QSD8X50 table, which ran SD on the HD2), and the Mozart's own bootloader (spl.bin, its table of SD
 *               controllers at 0x1a718) uses the very same MD/NS addresses for its four slots
 *   I2C         NS at 0x64 = 0xa00, the crystal (19.2 MHz) straight through: clock-wince.c
 *   USB         NS at 0x3e8 = 0xb41 and bit 7 of GLBL_CLK_ENA_2 (0x220): clock-wince.c
 *   UART DM 1,2 NS at 0x124 and 0x12c, bits 17 and 26: clock-wince.c (Bluetooth's; nothing here uses them yet)
 *   the rest    (the SD, USB and PHY interface clocks) not known: taken as on, as the bootloader left them, and said
 * Not proved on the Mozart. /sys/module/qsd8250_direct_clk/parameters/state says how each clock went, and start what
 * the registers held before Linux touched them, for Starnet OS and for the photo of the first start.
 */
#include <linux/clk-provider.h>
#include <linux/io.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/mach-msm/msm-proc_comm.h>

#define GLBL_CLK_ENA	0x000
#define GLBL_CLK_ENA_2	0x220
#define PLL1_MODE	0x320		/* PLLn at 0x300 + 32 n on the QSD8x50; mode, L, M, N */
#define TCXO		19200000

/* an MD/NS pair for one rate (clock-wince.c's MSM_CLOCK_REG): rate = source / (pre + 1) * m / n */
struct mdns {
	u32 rate, md, ns;
	bool pll1;		/* from PLL1 (768 MHz), else the crystal */
};
#define MDNS(r, m, n, d, pre, mode, src, mne) { .rate = (r), \
	.md = ((0xffff & (m)) << 16) | (0xffff & ~((d) << 1)), \
	.ns = ((0xffff & ~((n) - (m))) << 16) | ((0xff & (0xa | (mne))) << 8) | ((0x7 & (mode)) << 5) | \
	      ((0x3 & (pre)) << 3) | (0x7 & (src)), .pll1 = (src) == 1 }

/* the SD rates, lowest first (clock-wince.c, those from the crystal and PLL1) */
static const struct mdns sd_rates[] = {
	MDNS(144000,	 3, 0x64, 0x32, 3, 3, 0, 1),
	MDNS(400000,	 1, 0x30, 0x15, 0, 3, 0, 1),
	MDNS(12000000,	 1, 0x20, 0x10, 1, 3, 1, 1),
	MDNS(19200000,	 1, 0x0a, 0x05, 3, 3, 1, 1),
	MDNS(24000000,	 1, 0x10, 0x08, 1, 3, 1, 1),
	MDNS(25000000,	14, 0xd7, 0x6b, 1, 3, 1, 1),
	MDNS(32000000,	 1, 0x0c, 0x06, 1, 3, 1, 1),
	MDNS(48000000,	 1, 0x08, 0x04, 1, 3, 1, 1),
	MDNS(50000000,	25, 0xc0, 0x60, 1, 3, 1, 1),
};

/* ASSUMED: nothing known to set; BIT: an enable bit only; FIXED: an NS value and perhaps a bit; RATED: MD/NS by rate */
enum kind { ASSUMED, BIT_ONLY, FIXED, RATED };

struct recipe {
	u8 id;			/* the radio side's number */
	u8 kind;
	s8 bit;			/* enable bit, or -1 */
	u16 ena;		/* GLBL_CLK_ENA or GLBL_CLK_ENA_2 */
	u16 ns;			/* NS register (MD is the word before it), 0 for none */
	u16 ns_on;		/* FIXED: the NS register's low 12 bits when on */
	u32 rate;		/* FIXED: its rate */
	const char *name;
};

static const struct recipe recipes[] = {
	{  9, FIXED,	-1, 0,		 0x064, 0xa00, TCXO,	 "i2c" },
	{ 19, RATED,	 7, GLBL_CLK_ENA, 0x0a4, 0, 0,		 "sdc1" },
	{ 20, ASSUMED,	-1, 0, 0, 0, 0,				 "sdc1_p" },
	{ 21, RATED,	 8, GLBL_CLK_ENA, 0x0ac, 0, 0,		 "sdc2" },
	{ 22, ASSUMED,	-1, 0, 0, 0, 0,				 "sdc2_p" },
	{ 23, RATED,	27, GLBL_CLK_ENA, 0x3d8, 0, 0,		 "sdc3" },
	{ 24, ASSUMED,	-1, 0, 0, 0, 0,				 "sdc3_p" },
	{ 25, RATED,	28, GLBL_CLK_ENA, 0x3e0, 0, 0,		 "sdc4" },
	{ 26, ASSUMED,	-1, 0, 0, 0, 0,				 "sdc4_p" },
	{ 34, BIT_ONLY,	17, GLBL_CLK_ENA, 0, 0, 0,		 "uart1dm" },
	{ 35, BIT_ONLY,	26, GLBL_CLK_ENA, 0, 0, 0,		 "uart2dm" },
	/* 0xb41 is PLL1 through M/N, the divider kept as found: on the Mozart (second start, 6 Dec) it was 0x00c40141 at
	 * start, its divider already set for 60 MHz (0xc4 is ~59, N - M for 768 x 5 / 64), only the NS root and branch
	 * enables off, and bit 7 of GLBL_CLK_ENA_2 already on (0x000040f4) */
	{ 36, FIXED,	 7, GLBL_CLK_ENA_2, 0x3e8, 0xb41, 60000000, "usb_hs" },
	{ 37, ASSUMED,	-1, 0, 0, 0, 0,				 "usb_hs_p" },
	{ 52, ASSUMED,	-1, 0, 0, 0, 0,				 "usb_phy" },
};

/* how a clock went, for /sys/.../state: '-' not asked yet, 'r' the radio side did it, 'd' done here, 'a' taken as on */
struct dclk {
	struct clk_hw hw;
	unsigned int id;
	const struct recipe *r;		/* NULL: no recipe, the radio side or nothing */
	unsigned long rate;
	bool radio_said_no;
	bool on;
	bool ns_was_on, bit_was_on;	/* as found at start: what was on before Linux is never switched off here */
	char how;
};
#define to_dclk(_hw) container_of(_hw, struct dclk, hw)

static void __iomem *ctl;
static DEFINE_SPINLOCK(ctl_lock);
static struct dclk **clks;
static int nclks;
static bool pll1_ok;
static char start_regs[160];
static struct device *dev;

static void rmw(u32 off, u32 clear, u32 set)
{
	writel((readl(ctl + off) & ~clear) | set, ctl + off);
}

/* the fastest SD rate not over the one asked for (the slowest if all are), from what PLL1 allows */
static const struct mdns *pick(unsigned long rate)
{
	const struct mdns *best = NULL;
	int i;

	for (i = 0; i < ARRAY_SIZE(sd_rates); i++) {
		if (sd_rates[i].pll1 && !pll1_ok)
			continue;
		if (!best || sd_rates[i].rate <= rate)
			best = &sd_rates[i];
	}
	return best;
}

/* an NS register's root and branch enables (bits 11 and 9), which the bootloader sets to start a clock */
#define NS_ON	0xa00

static bool ns_on(const struct recipe *r)
{
	return r->ns && (readl(ctl + r->ns) & NS_ON) == NS_ON;
}

/*
 * The clock switched on here. An NS register already running is left as it is: the bootloader or the radio side set
 * it, and its rate may be one this table does not know (USB above all, which the bootloader never touches here).
 */
static void direct_on(struct dclk *c)
{
	const struct recipe *r = c->r;
	unsigned long flags;

	spin_lock_irqsave(&ctl_lock, flags);
	if (r->kind == FIXED && !ns_on(r))
		rmw(r->ns, 0xfff, r->ns_on);
	if (r->kind == RATED && !ns_on(r)) {
		/* never given a rate: start at the slowest, as an SD card is first spoken to */
		const struct mdns *m = pick(0);

		writel(m->md, ctl + r->ns - 4);
		writel(m->ns, ctl + r->ns);
		c->rate = m->rate;
	}
	if (r->bit >= 0)
		rmw(r->ena, 0, BIT(r->bit));
	spin_unlock_irqrestore(&ctl_lock, flags);
}

/* off again, but only what was off before Linux: I2C is shared with the radio side, and much else may be */
static void direct_off(struct dclk *c)
{
	const struct recipe *r = c->r;
	unsigned long flags;

	spin_lock_irqsave(&ctl_lock, flags);
	if (r->bit >= 0 && !c->bit_was_on)
		rmw(r->ena, BIT(r->bit), 0);
	if ((r->kind == FIXED || r->kind == RATED) && r->ns && !c->ns_was_on)
		rmw(r->ns, NS_ON, 0);
	spin_unlock_irqrestore(&ctl_lock, flags);
}

static int dclk_enable(struct clk_hw *hw)
{
	struct dclk *c = to_dclk(hw);
	int ret = -EIO;

	if (!c->radio_said_no) {
		ret = pcom_clock_enable(c->id);
		if (!ret) {
			c->how = 'r';
			c->on = true;
			return 0;
		}
		c->radio_said_no = true;
	}
	if (!c->r) {
		/* nothing known to set: left as the bootloader left it */
		if (c->how != 'a')
			dev_warn(dev, "clock %u: the radio side said no (%d) and its registers are not known: taken as on\n", c->id, ret);
		c->how = 'a';
		c->on = true;
		return 0;
	}
	if (c->r->kind == ASSUMED) {
		if (c->how != 'a')
			dev_warn(dev, "clock %u (%s): the radio side said no; not known here, taken as on\n", c->id, c->r->name);
		c->how = 'a';
		c->on = true;
		return 0;
	}
	direct_on(c);
	if (c->how != 'd')
		dev_info(dev, "clock %u (%s): the radio side said no, switched on here\n", c->id, c->r->name);
	c->how = 'd';
	c->on = true;
	return 0;
}

static void dclk_disable(struct clk_hw *hw)
{
	struct dclk *c = to_dclk(hw);

	c->on = false;
	if (c->how == 'r')
		pcom_clock_disable(c->id);
	else if (c->how == 'd')
		direct_off(c);
	/* one taken as on is left on: it was not ours to switch */
}

static int dclk_is_enabled(struct clk_hw *hw)
{
	return to_dclk(hw)->on;
}

static int dclk_determine_rate(struct clk_hw *hw, struct clk_rate_request *req)
{
	struct dclk *c = to_dclk(hw);

	if (c->r && c->r->kind == RATED && c->radio_said_no) {
		const struct mdns *m = pick(req->rate);

		if (m)
			req->rate = m->rate;
	} else if (c->r && c->r->kind == FIXED && c->radio_said_no) {
		req->rate = c->r->rate;
	}
	return 0;
}

static int dclk_set_rate(struct clk_hw *hw, unsigned long rate, unsigned long parent_rate)
{
	struct dclk *c = to_dclk(hw);
	const struct recipe *r = c->r;
	const struct mdns *m;
	unsigned long flags;

	if (!c->radio_said_no) {
		if (!pcom_clock_set_rate(c->id, rate)) {
			c->rate = rate;
			return 0;
		}
		c->radio_said_no = true;
	}
	if (!r || r->kind != RATED) {
		c->rate = r && r->kind == FIXED ? r->rate : rate;
		return 0;
	}
	m = pick(rate);
	if (!m)
		return -EINVAL;
	/* as the Mozart's bootloader does it (spl.bin 0x35718 on): MD, then NS, nothing else touched. An NS written
	 * while the clock is meant to be off is written with its enables clear, so a rate alone starts nothing */
	spin_lock_irqsave(&ctl_lock, flags);
	writel(m->md, ctl + r->ns - 4);
	writel(c->on || c->ns_was_on ? m->ns : m->ns & ~NS_ON, ctl + r->ns);
	spin_unlock_irqrestore(&ctl_lock, flags);
	if (c->rate != m->rate)
		dev_info(dev, "clock %u (%s) set here to %u Hz for %lu\n", c->id, r->name, m->rate, rate);
	c->rate = m->rate;
	return 0;
}

static unsigned long dclk_recalc_rate(struct clk_hw *hw, unsigned long parent_rate)
{
	return to_dclk(hw)->rate;
}

static const struct clk_ops dclk_ops = {
	.enable = dclk_enable,
	.disable = dclk_disable,
	.is_enabled = dclk_is_enabled,
	.determine_rate = dclk_determine_rate,
	.set_rate = dclk_set_rate,
	.recalc_rate = dclk_recalc_rate,
};

/* "9d 19d 20a 21d ...": each clock's number and how it went */
static int state_get(char *buf, const struct kernel_param *kp)
{
	int i, n = 0;

	for (i = 0; i < nclks && n < PAGE_SIZE - 16; i++)
		n += scnprintf(buf + n, PAGE_SIZE - n, "%s%u%c", i ? " " : "", clks[i]->id, clks[i]->how);
	return n + scnprintf(buf + n, PAGE_SIZE - n, "\n");
}
static const struct kernel_param_ops state_ops = { .get = state_get };
module_param_cb(state, &state_ops, NULL, 0444);
module_param_string(start, start_regs, sizeof(start_regs), 0444);

static int dclk_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	struct clk_hw_onecell_data *data;
	u32 l, m, n, mode;
	u64 pll1;
	int i, j, ret;

	dev = &pdev->dev;
	if (!is_pcom_probed())
		return -EPROBE_DEFER;
	nclks = of_property_count_u32_elems(np, "qcom,clk-ids");
	if (nclks <= 0)
		return -EINVAL;
	ctl = devm_of_iomap(dev, np, 0, NULL);
	if (IS_ERR(ctl))
		return PTR_ERR(ctl);

	/* PLL1 is set up by the radio side at boot; its rate decides which SD rates can be made */
	mode = readl(ctl + PLL1_MODE);
	l = readl(ctl + PLL1_MODE + 4);
	m = readl(ctl + PLL1_MODE + 8);
	n = readl(ctl + PLL1_MODE + 12);
	pll1 = (u64)TCXO * l + (n ? div_u64((u64)TCXO * m, n) : 0);
	pll1_ok = (mode & 0x7) == 0x7 && pll1 > 760000000ULL && pll1 < 776000000ULL;
	scnprintf(start_regs, sizeof(start_regs),
		  "ena %08x ena2 %08x i2c %08x sdc1 %08x sdc2 %08x usb %08x pll1 %llu%s",
		  readl(ctl + GLBL_CLK_ENA), readl(ctl + GLBL_CLK_ENA_2), readl(ctl + 0x64), readl(ctl + 0xa4),
		  readl(ctl + 0xac), readl(ctl + 0x3e8), pll1, pll1_ok ? "" : " (not 768 MHz: SD from the crystal only)");
	dev_info(dev, "at start: %s\n", start_regs);

	data = devm_kzalloc(dev, struct_size(data, hws, nclks), GFP_KERNEL);
	clks = devm_kcalloc(dev, nclks, sizeof(*clks), GFP_KERNEL);
	if (!data || !clks)
		return -ENOMEM;
	for (i = 0; i < nclks; i++) {
		struct clk_init_data init = { .ops = &dclk_ops, .flags = CLK_IGNORE_UNUSED };
		struct dclk *c = devm_kzalloc(dev, sizeof(*c), GFP_KERNEL);
		u32 id;

		if (!c)
			return -ENOMEM;
		of_property_read_u32_index(np, "qcom,clk-ids", i, &id);
		c->id = id;
		c->how = '-';
		for (j = 0; j < ARRAY_SIZE(recipes); j++)
			if (recipes[j].id == id)
				c->r = &recipes[j];
		if (c->r && c->r->kind == FIXED)
			c->rate = c->r->rate;
		/* what was already running before Linux, which direct_off then never stops */
		if (c->r && c->r->bit >= 0)
			c->bit_was_on = readl(ctl + c->r->ena) & BIT(c->r->bit);
		if (c->r && c->r->ns)
			c->ns_was_on = ns_on(c->r);
		init.name = devm_kasprintf(dev, GFP_KERNEL, "clk.%u", id);
		if (!init.name)
			return -ENOMEM;
		c->hw.init = &init;
		ret = devm_clk_hw_register(dev, &c->hw);
		if (ret)
			return dev_err_probe(dev, ret, "clock %u\n", id);
		data->hws[i] = &c->hw;
		clks[i] = c;
	}
	data->num = nclks;
	ret = devm_of_clk_add_hw_provider(dev, of_clk_hw_onecell_get, data);
	if (ret)
		return ret;
	dev_info(dev, "%d clocks: asked of the radio side first, set here when it says no\n", nclks);
	return 0;
}

static const struct of_device_id dclk_match[] = {
	{ .compatible = "starnet,qsd8250-direct-clk" },
	{ }
};

static struct platform_driver dclk_driver = {
	.probe = dclk_probe,
	.driver = {
		.name = "qsd8250-direct-clk",
		.of_match_table = dclk_match,
	},
};
module_platform_driver(dclk_driver);

MODULE_DESCRIPTION("QSD8250 clocks set in the clock controller when the radio side will not");
MODULE_LICENSE("GPL");
