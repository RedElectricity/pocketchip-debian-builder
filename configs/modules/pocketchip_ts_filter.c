// SPDX-License-Identifier: GPL-2.0
/*
 * pocketchip_ts_filter - change the sun4i_ts filter on a running system.
 *
 * sun4i_ts reads "allwinner,filter-type" from the device tree only at probe
 * time.  The PocketCHIP boot DTB is stored in a read-only raw NAND slot, so
 * trying another filter normally means a FEL reflash.  This module maps the
 * touch controller and rewrites TP_CTRL3 directly, which makes filter types
 * 0..3 testable without touching the boot slot.
 *
 * The DT property stays authoritative at boot; loading this module overrides
 * it until the module is unloaded or sun4i_ts is reprobed.  Keep it as a
 * diagnostic tool rather than a permanent image default.
 */

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>

#define TP_CTRL3		0x0c
#define FILTER_TYPE_MASK	0x3
#define FILTER_MAX		3

static void __iomem *tp_base;
static DEFINE_MUTEX(ts_filter_lock);
static int filter = 1;
static int original_filter = -1;

static struct device_node *ts_node(void)
{
	struct device_node *np;

	np = of_find_compatible_node(NULL, NULL, "allwinner,sun5i-a13-ts");
	if (!np)
		np = of_find_compatible_node(NULL, NULL, "allwinner,sun4i-a10-ts");
	return np;
}

static int ts_ready(void)
{
	struct device_node *np = ts_node();
	struct platform_device *pdev;
	int ret = -ENODEV;

	if (!np)
		return -ENODEV;

	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -ENODEV;

	ret = pdev->dev.driver ? 0 : -EPROBE_DEFER;
	put_device(&pdev->dev);
	return ret;
}

static int ts_apply(unsigned int type)
{
	u32 ctrl3;

	if (!tp_base)
		return -ENODEV;

	ctrl3 = readl(tp_base + TP_CTRL3);
	ctrl3 &= ~FILTER_TYPE_MASK;
	ctrl3 |= type & FILTER_TYPE_MASK;
	writel(ctrl3, tp_base + TP_CTRL3);
	return 0;
}

static int filter_set(const char *val, const struct kernel_param *kp)
{
	int ret, type;

	ret = kstrtoint(val, 0, &type);
	if (ret)
		return ret;
	if (type < 0 || type > FILTER_MAX)
		return -EINVAL;

	/*
	 * Module parameters are parsed before module_init(), so tp_base is
	 * still NULL here when the value comes from modprobe/insmod.  Store it
	 * and let init apply it after the controller has been mapped.
	 */
	if (!tp_base) {
		filter = type;
		return 0;
	}

	mutex_lock(&ts_filter_lock);
	ret = ts_apply(type);
	if (!ret)
		filter = type;
	mutex_unlock(&ts_filter_lock);

	if (!ret)
		pr_info("pocketchip-ts-filter: filter type %d\n", type);
	return ret;
}

static const struct kernel_param_ops filter_ops = {
	.set = filter_set,
	.get = param_get_int,
};

module_param_cb(filter, &filter_ops, &filter, 0644);
MODULE_PARM_DESC(filter, "sun4i_ts filter type (0-3, default 1)");

static int __init pocketchip_ts_filter_init(void)
{
	struct device_node *np;
	struct resource res;
	unsigned int i;
	int ret;

	/*
	 * A softdep in modprobe.d loads sun4i_ts first; request_module covers
	 * a manual insmod.  Wait for the driver to bind so its probe cannot
	 * overwrite the filter we are about to set.
	 */
	(void)request_module("sun4i_ts");
	for (i = 0; i < 100; i++) {
		ret = ts_ready();
		if (ret == 0)
			break;
		msleep(20);
	}
	if (ret) {
		pr_err("pocketchip-ts-filter: sun4i_ts is not bound: %d\n", ret);
		return ret;
	}

	np = ts_node();
	if (!np) {
		pr_err("pocketchip-ts-filter: no sun4i_ts node\n");
		return -ENODEV;
	}
	ret = of_address_to_resource(np, 0, &res);
	of_node_put(np);
	if (ret) {
		pr_err("pocketchip-ts-filter: no touch controller resource: %d\n",
		       ret);
		return ret;
	}

	tp_base = ioremap(res.start, resource_size(&res));
	if (!tp_base)
		return -ENOMEM;

	mutex_lock(&ts_filter_lock);
	original_filter = readl(tp_base + TP_CTRL3) & FILTER_TYPE_MASK;
	ret = ts_apply(filter);
	mutex_unlock(&ts_filter_lock);
	if (ret) {
		iounmap(tp_base);
		tp_base = NULL;
		return ret;
	}

	pr_info("pocketchip-ts-filter: filter %d (was %d)\n",
		filter, original_filter);
	return 0;
}

static void __exit pocketchip_ts_filter_exit(void)
{
	if (!tp_base)
		return;

	mutex_lock(&ts_filter_lock);
	if (original_filter >= 0)
		ts_apply(original_filter);
	mutex_unlock(&ts_filter_lock);

	iounmap(tp_base);
	tp_base = NULL;
}

module_init(pocketchip_ts_filter_init);
module_exit(pocketchip_ts_filter_exit);

MODULE_DESCRIPTION("Runtime sun4i_ts filter override for PocketCHIP");
MODULE_LICENSE("GPL");
