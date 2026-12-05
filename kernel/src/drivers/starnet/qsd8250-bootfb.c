// SPDX-License-Identifier: GPL-2.0-only
/*
 * The screen the bootloader left lit, for Starnet OS on a QSD8250 phone (2 Dec 2026).
 *
 * HTC's bootloader (SPL) on these phones leaves the display engine (the MDP) scanning a picture in RAM before it
 * starts the OS; HtcLeoPkg's UEFI draws on that same picture rather than driving the panel. This reads from the
 * MDP where the picture is and how its pixels are laid out (DMA_P's config, size, buffer and stride registers,
 * as on the HD2 and in qemu-hd2's model of it) and hands it to simplefb, so it becomes /dev/fb0 with nothing
 * known about the panel. It refuses a picture that lies in the kernel's own memory: drawing there would wreck it.
 *
 * Not proved on the Mozart: whether its SPL leaves the picture scanned continuously (a video mode panel) or
 * needs each frame pushed, and the colour order of a 32 bit picture.
 */
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/platform_data/simplefb.h>

#define DMA_P_CONFIG		0x90000
#define DMA_P_SIZE		0x90004
#define DMA_P_IBUF_ADDR		0x90008
#define DMA_P_IBUF_Y_STRIDE	0x9000c

/*
 * Marks on the bootloader's screen (4 Dec 2026), so a dark screen still says how far the start got (Vereonix: "if the
 * screen doesn't turn on, how can we know what happening and how to fix?"). Each is a white strip right across the
 * screen, 12 rows high, 16 rows apart from the top. Starnet's loader (kernel/shim.S) paints 0 (it has
 * started) and 1 (the kernel is copied and about to start); here, 2 when the kernel is running its first start-up
 * calls, and 3 as this driver hands the screen to the console, whose text then takes their place. So: no strip, the
 * bootloader never started our file; two, the kernel died before it was properly up; three, something hung between
 * there and the console. Nothing is painted where the picture lies in the kernel's own memory.
 */
static void bootfb_mark(void __iomem *mdp, int band)
{
	u32 size = readl(mdp + DMA_P_SIZE), addr = readl(mdp + DMA_P_IBUF_ADDR), stride = readl(mdp + DMA_P_IBUF_Y_STRIDE);
	resource_size_t at;
	void __iomem *fb;

	if (!stride)
		stride = (size & 0xffff) * 2;
	if (!addr || stride < 320 || stride >= 0x4000 || (size >> 16) < 64)
		return;
	at = addr + (resource_size_t)band * 16 * stride;
	if (region_intersects(at, 12 * stride, IORESOURCE_SYSTEM_RAM, IORES_DESC_NONE) != REGION_DISJOINT)
		return;
	fb = ioremap(at, 12 * stride);
	if (!fb)
		return;
	memset_io(fb, 0xff, 12 * stride);
	iounmap(fb);
}

static int __init bootfb_early_mark(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "starnet,qsd8250-bootfb");
	void __iomem *mdp;

	if (!np)
		return 0;
	mdp = of_iomap(np, 0);
	of_node_put(np);
	if (!mdp)
		return 0;
	bootfb_mark(mdp, 2);
	iounmap(mdp);
	return 0;
}
early_initcall(bootfb_early_mark);

static int bootfb_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct simplefb_platform_data pd = { };
	struct resource res = { .flags = IORESOURCE_MEM, .name = "bootloader screen" };
	struct platform_device *fb;
	void __iomem *mdp;
	u32 cfg, size, addr, stride, bpp;

	mdp = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(mdp))
		return PTR_ERR(mdp);

	cfg = readl(mdp + DMA_P_CONFIG);
	size = readl(mdp + DMA_P_SIZE);
	addr = readl(mdp + DMA_P_IBUF_ADDR);
	stride = readl(mdp + DMA_P_IBUF_Y_STRIDE);
	bootfb_mark(mdp, 3);
	devm_iounmap(dev, mdp);

	pd.width = size & 0xffff;
	pd.height = size >> 16;
	switch ((cfg >> 25) & 3) {
	case 1:
		bpp = 2;
		pd.format = "r5g6b5";
		break;
	case 2:
		bpp = 4;
		pd.format = "x8r8g8b8";
		break;
	default:
		bpp = 3;
		pd.format = "r8g8b8";
		break;
	}
	if (!stride)
		stride = pd.width * bpp;
	pd.stride = stride;

	dev_info(dev, "the bootloader's screen: %ux%u, %s, %u bytes a line, at %#x (DMA_P config %#x)\n",
		 pd.width, pd.height, pd.format, stride, addr, cfg);

	if (!addr || !pd.width || !pd.height || pd.width > 4096 || pd.height > 4096 || stride < pd.width * bpp)
		return dev_err_probe(dev, -ENODEV, "no screen was left lit\n");

	res.start = addr;
	res.end = addr + (resource_size_t)stride * pd.height - 1;
	if (region_intersects(res.start, resource_size(&res), IORESOURCE_SYSTEM_RAM, IORES_DESC_NONE) != REGION_DISJOINT)
		return dev_err_probe(dev, -EBUSY, "the screen at %pR lies in the kernel's memory: end the memory node below it\n", &res);

	fb = platform_device_register_resndata(dev, "simple-framebuffer", 0, &res, 1, &pd, sizeof(pd));
	if (IS_ERR(fb))
		return dev_err_probe(dev, PTR_ERR(fb), "simplefb would not take it\n");
	platform_set_drvdata(pdev, fb);
	return 0;
}

static void bootfb_remove(struct platform_device *pdev)
{
	platform_device_unregister(platform_get_drvdata(pdev));
}

static const struct of_device_id bootfb_of_match[] = {
	{ .compatible = "starnet,qsd8250-bootfb" },
	{ }
};
MODULE_DEVICE_TABLE(of, bootfb_of_match);

static struct platform_driver bootfb_driver = {
	.driver = {
		.name = "qsd8250-bootfb",
		.of_match_table = bootfb_of_match,
	},
	.probe = bootfb_probe,
	.remove = bootfb_remove,
};
module_platform_driver(bootfb_driver);

MODULE_DESCRIPTION("The screen a QSD8250 phone's bootloader left lit, as a simple framebuffer");
MODULE_LICENSE("GPL");
