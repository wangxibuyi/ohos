// SPDX-License-Identifier: GPL-2.0-only
//
// Qualcomm QPNP LCDB regulator driver

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>

#define LCDB_VREG_OK_REG		0x10
#define LCDB_VREG_OK_BIT		BIT(0)

#define LCDB_BST_VOLTAGE_REG		0x41
#define LCDB_BST_VOLTAGE_MASK		GENMASK(5, 0)
#define LCDB_MODULE_RDY_REG		0x45
#define LCDB_MODULE_RDY_BIT		BIT(7)
#define LCDB_MODULE_EN_REG		0x46
#define LCDB_MODULE_EN_BIT		BIT(7)

#define LCDB_BST_VREG_OK_REG		0x55
#define LCDB_BST_SOFT_START_REG		0x5b
#define LCDB_LDO_VOLTAGE_REG		0x71
#define LCDB_LDO_VREG_OK_REG		0x75
#define LCDB_LDO_FORCE_PD_REG		0x79
#define LCDB_LDO_FORCE_PD_EN		BIT(0)
#define LCDB_LDO_FORCE_PD_MODE		BIT(7)
#define LCDB_LDO_SOFT_START_REG		0x7f
#define LCDB_NCP_VOLTAGE_REG		0x81
#define LCDB_NCP_VREG_OK_REG		0x85
#define LCDB_NCP_SOFT_START_REG		0x8f

#define LCDB_VOLTAGE_MASK		GENMASK(4, 0)
#define LCDB_TIMING_MASK		GENMASK(1, 0)
#define LCDB_NUM_VOLTAGES		32
#define LCDB_FINE_MIN_SELECTOR		10
#define LCDB_VREG_OK_POLLS		10

#define LCDB_MIN_UV			4000000
#define LCDB_COARSE_STEP_UV		100000
#define LCDB_FINE_MIN_UV		4950000
#define LCDB_FINE_STEP_UV		50000

#define LCDB_BST_MIN_MV			4700
#define LCDB_BST_MAX_MV			6275
#define LCDB_BST_STEP_MV		25
#define LCDB_BST_HEADROOM_MV		150

#define LCDB_OFF_ON_DELAY_US		20000

enum qcom_lcdb_rail_id {
	LCDB_LDO,
	LCDB_NCP,
	LCDB_NUM_RAILS,
};

struct qcom_lcdb;

struct qcom_lcdb_rail {
	struct qcom_lcdb *lcdb;
	unsigned int reg;
	unsigned int voltage_uv;
};

struct qcom_lcdb {
	struct device *dev;
	struct regmap *regmap;
	u32 base;
	struct mutex lock;
	unsigned int users;
	unsigned int poll_delay_us;
	struct qcom_lcdb_rail rails[LCDB_NUM_RAILS];
	struct of_regulator_match matches[LCDB_NUM_RAILS];
};

static const unsigned int qcom_lcdb_soft_start_us[] = {
	0, 500, 1000, 2000,
};

static const unsigned int qcom_lcdb_debounce_us[] = {
	2, 4, 16, 32,
};

struct qcom_lcdb_timing_reg {
	unsigned int reg;
	const unsigned int *values;
};

static const struct qcom_lcdb_timing_reg qcom_lcdb_timing_regs[] = {
	{ LCDB_BST_SOFT_START_REG, qcom_lcdb_soft_start_us },
	{ LCDB_LDO_SOFT_START_REG, qcom_lcdb_soft_start_us },
	{ LCDB_NCP_SOFT_START_REG, qcom_lcdb_soft_start_us },
	{ LCDB_BST_VREG_OK_REG, qcom_lcdb_debounce_us },
	{ LCDB_LDO_VREG_OK_REG, qcom_lcdb_debounce_us },
	{ LCDB_NCP_VREG_OK_REG, qcom_lcdb_debounce_us },
};

static int qcom_lcdb_selector_voltage(unsigned int selector)
{
	if (selector >= LCDB_NUM_VOLTAGES)
		return -EINVAL;

	if (selector < LCDB_FINE_MIN_SELECTOR)
		return LCDB_MIN_UV + selector * LCDB_COARSE_STEP_UV;

	return LCDB_FINE_MIN_UV +
	       (selector - LCDB_FINE_MIN_SELECTOR) * LCDB_FINE_STEP_UV;
}

static int qcom_lcdb_list_voltage(struct regulator_dev *rdev,
				  unsigned int selector)
{
	return qcom_lcdb_selector_voltage(selector);
}

static int qcom_lcdb_get_voltage_sel(struct regulator_dev *rdev)
{
	struct qcom_lcdb_rail *rail = rdev_get_drvdata(rdev);
	struct qcom_lcdb *lcdb = rail->lcdb;
	unsigned int val;
	int ret;

	ret = regmap_read(lcdb->regmap, lcdb->base + rail->reg, &val);
	if (ret)
		return ret;

	val &= LCDB_VOLTAGE_MASK;
	if (val >= LCDB_NUM_VOLTAGES)
		return -EINVAL;

	return val;
}

static int qcom_lcdb_set_bst_voltage(struct qcom_lcdb *lcdb);

static int qcom_lcdb_set_voltage_sel(struct regulator_dev *rdev,
				     unsigned int selector)
{
	struct qcom_lcdb_rail *rail = rdev_get_drvdata(rdev);
	struct qcom_lcdb *lcdb = rail->lcdb;
	int voltage_uv;
	int ret;

	voltage_uv = qcom_lcdb_selector_voltage(selector);
	if (voltage_uv < 0)
		return voltage_uv;

	mutex_lock(&lcdb->lock);
	ret = regmap_update_bits(lcdb->regmap, lcdb->base + rail->reg,
				 LCDB_VOLTAGE_MASK, selector);
	if (!ret) {
		rail->voltage_uv = voltage_uv;
		/* R431: the bootloader can leave LCDB enabled, so the enable op
		 * never runs and the boost keeps tracking a stale voltage.  Track
		 * the new rail voltage here and keep VSP out of force pull-down.
		 */
		regmap_write(lcdb->regmap, lcdb->base + LCDB_LDO_FORCE_PD_REG, 0);
		ret = qcom_lcdb_set_bst_voltage(lcdb);
	}
	mutex_unlock(&lcdb->lock);

	return ret;
}

static int qcom_lcdb_set_bst_voltage(struct qcom_lcdb *lcdb)
{
	unsigned int voltage_uv;
	unsigned int bst_mv;
	unsigned int selector;

	voltage_uv = max(lcdb->rails[LCDB_LDO].voltage_uv,
			 lcdb->rails[LCDB_NCP].voltage_uv);
	bst_mv = voltage_uv / 1000 + LCDB_BST_HEADROOM_MV;
	bst_mv = clamp(bst_mv, LCDB_BST_MIN_MV, LCDB_BST_MAX_MV);
	selector = DIV_ROUND_UP(bst_mv - LCDB_BST_MIN_MV, LCDB_BST_STEP_MV);

	return regmap_update_bits(lcdb->regmap,
				  lcdb->base + LCDB_BST_VOLTAGE_REG,
				  LCDB_BST_VOLTAGE_MASK, selector);
}

static void r419_lcdb_dump(struct qcom_lcdb *lcdb, const char *tag)
{
	unsigned int vreg_ok = 0, rdy = 0, moden = 0;
	unsigned int bst = 0, ldo = 0, ncp = 0;
	int e1, e2, e3, e4, e5, e6;

	e1 = regmap_read(lcdb->regmap, lcdb->base + LCDB_VREG_OK_REG, &vreg_ok);
	e2 = regmap_read(lcdb->regmap, lcdb->base + LCDB_MODULE_RDY_REG, &rdy);
	e3 = regmap_read(lcdb->regmap, lcdb->base + LCDB_MODULE_EN_REG, &moden);
	e4 = regmap_read(lcdb->regmap, lcdb->base + LCDB_BST_VOLTAGE_REG, &bst);
	e5 = regmap_read(lcdb->regmap, lcdb->base + LCDB_LDO_VOLTAGE_REG, &ldo);
	e6 = regmap_read(lcdb->regmap, lcdb->base + LCDB_NCP_VOLTAGE_REG, &ncp);

	pr_err("R419_LCDB %s base=%04x err=%d%d%d%d%d%d vreg_ok=%02x rdy=%02x moden=%02x bst=%02x ldo=%02x ncp=%02x ldo_uv=%d ncp_uv=%d users=%u\n",
	       tag, lcdb->base, e1, e2, e3, e4, e5, e6,
	       vreg_ok, rdy, moden, bst, ldo, ncp,
	       qcom_lcdb_selector_voltage(ldo & LCDB_VOLTAGE_MASK),
	       qcom_lcdb_selector_voltage(ncp & LCDB_VOLTAGE_MASK),
	       lcdb->users);
}

static int qcom_lcdb_module_disable(struct qcom_lcdb *lcdb)
{
	int ret;
	int err;

	ret = regmap_write(lcdb->regmap, lcdb->base + LCDB_LDO_FORCE_PD_REG,
			   LCDB_LDO_FORCE_PD_MODE | LCDB_LDO_FORCE_PD_EN);
	if (ret)
		dev_err(lcdb->dev, "failed to enable LDO force pull-down: %d\n",
			ret);

	err = regmap_update_bits(lcdb->regmap, lcdb->base + LCDB_MODULE_EN_REG,
				 LCDB_MODULE_EN_BIT, 0);
	if (err) {
		dev_err(lcdb->dev, "failed to disable LCDB module: %d\n", err);
		if (!ret)
			ret = err;
	}

	usleep_range(10000, 11000);

	err = regmap_write(lcdb->regmap, lcdb->base + LCDB_LDO_FORCE_PD_REG, 0);
	if (err) {
		dev_err(lcdb->dev, "failed to clear LDO force pull-down: %d\n",
			err);
		if (!ret)
			ret = err;
	}

	return ret;
}

static int qcom_lcdb_module_enable(struct qcom_lcdb *lcdb)
{
	unsigned int val;
	int ret;
	int disable_ret;

	/* R430: the bootloader can leave the LDO force pull-down asserted, which
	 * shorts VSP to ground even though every LCDB status bit still reads OK.
	 */
	ret = regmap_write(lcdb->regmap, lcdb->base + LCDB_LDO_FORCE_PD_REG, 0);
	if (ret) {
		dev_err(lcdb->dev, "failed to clear LDO force pull-down: %d\n", ret);
		return ret;
	}

	ret = qcom_lcdb_set_bst_voltage(lcdb);
	if (ret) {
		dev_err(lcdb->dev, "failed to set boost voltage: %d\n", ret);
		return ret;
	}

	ret = regmap_update_bits(lcdb->regmap, lcdb->base + LCDB_MODULE_EN_REG,
				 LCDB_MODULE_EN_BIT, LCDB_MODULE_EN_BIT);
	if (ret) {
		dev_err(lcdb->dev, "failed to enable LCDB module: %d\n", ret);
		return ret;
	}

	ret = regmap_read_poll_timeout(lcdb->regmap,
				       lcdb->base + LCDB_VREG_OK_REG, val,
				       val & LCDB_VREG_OK_BIT,
				       lcdb->poll_delay_us,
				       lcdb->poll_delay_us * LCDB_VREG_OK_POLLS);
	if (!ret) {
		unsigned int ldo_ok = 0, ncp_ok = 0, bst_ok = 0, ldo_pd = 0;

		regmap_read(lcdb->regmap, lcdb->base + LCDB_LDO_VREG_OK_REG, &ldo_ok);
		regmap_read(lcdb->regmap, lcdb->base + LCDB_NCP_VREG_OK_REG, &ncp_ok);
		regmap_read(lcdb->regmap, lcdb->base + LCDB_BST_VREG_OK_REG, &bst_ok);
		regmap_read(lcdb->regmap, lcdb->base + LCDB_LDO_FORCE_PD_REG, &ldo_pd);
		pr_err("R430_RAIL ldo_ok=%02x ncp_ok=%02x bst_ok=%02x ldo_pd=%02x\n",
		       ldo_ok, ncp_ok, bst_ok, ldo_pd);
		r419_lcdb_dump(lcdb, "enable");
		return 0;
	}

	dev_err(lcdb->dev, "LCDB VREG_OK polling failed: %d\n", ret);
	disable_ret = qcom_lcdb_module_disable(lcdb);
	if (disable_ret)
		dev_err(lcdb->dev, "failed to roll back LCDB enable: %d\n",
			disable_ret);

	return ret;
}

static int qcom_lcdb_enable(struct regulator_dev *rdev)
{
	struct qcom_lcdb_rail *rail = rdev_get_drvdata(rdev);
	struct qcom_lcdb *lcdb = rail->lcdb;
	int ret = 0;

	mutex_lock(&lcdb->lock);
	if (lcdb->users) {
		lcdb->users++;
	} else {
		ret = qcom_lcdb_module_enable(lcdb);
		if (!ret)
			lcdb->users = 1;
	}
	mutex_unlock(&lcdb->lock);

	return ret;
}

static int qcom_lcdb_disable(struct regulator_dev *rdev)
{
	struct qcom_lcdb_rail *rail = rdev_get_drvdata(rdev);
	struct qcom_lcdb *lcdb = rail->lcdb;
	int ret = 0;

	mutex_lock(&lcdb->lock);
	if (lcdb->users > 1) {
		lcdb->users--;
	} else if (lcdb->users == 1) {
		ret = qcom_lcdb_module_disable(lcdb);
		if (!ret)
			lcdb->users = 0;
	}
	mutex_unlock(&lcdb->lock);

	return ret;
}

static int qcom_lcdb_is_enabled(struct regulator_dev *rdev)
{
	struct qcom_lcdb_rail *rail = rdev_get_drvdata(rdev);
	struct qcom_lcdb *lcdb = rail->lcdb;
	unsigned int val;
	int ret;

	ret = regmap_read(lcdb->regmap, lcdb->base + LCDB_MODULE_EN_REG, &val);
	if (ret)
		return ret;

	pr_err("R419_LCDB is_enabled val=%02x\n", val);
	r419_lcdb_dump(lcdb, "is_enabled");
	{
		unsigned int ldo_ok = 0, ncp_ok = 0, bst_ok = 0, ldo_pd = 0;

		regmap_read(lcdb->regmap, lcdb->base + LCDB_LDO_VREG_OK_REG, &ldo_ok);
		regmap_read(lcdb->regmap, lcdb->base + LCDB_NCP_VREG_OK_REG, &ncp_ok);
		regmap_read(lcdb->regmap, lcdb->base + LCDB_BST_VREG_OK_REG, &bst_ok);
		regmap_read(lcdb->regmap, lcdb->base + LCDB_LDO_FORCE_PD_REG, &ldo_pd);
		pr_err("R431_RAIL ldo_ok=%02x ncp_ok=%02x bst_ok=%02x ldo_pd=%02x\n",
		       ldo_ok, ncp_ok, bst_ok, ldo_pd);
	}
	return !!(val & LCDB_MODULE_EN_BIT);
}

static const struct regulator_ops qcom_lcdb_ops = {
	.enable = qcom_lcdb_enable,
	.disable = qcom_lcdb_disable,
	.is_enabled = qcom_lcdb_is_enabled,
	.list_voltage = qcom_lcdb_list_voltage,
	.map_voltage = regulator_map_voltage_ascend,
	.get_voltage_sel = qcom_lcdb_get_voltage_sel,
	.set_voltage_sel = qcom_lcdb_set_voltage_sel,
};

static const struct regulator_desc qcom_lcdb_descs[LCDB_NUM_RAILS] = {
	[LCDB_LDO] = {
		.name = "lcdb_ldo",
		.of_match = "qcom,lcdb-ldo",
		.owner = THIS_MODULE,
		.type = REGULATOR_VOLTAGE,
		.n_voltages = LCDB_NUM_VOLTAGES,
		.off_on_delay = LCDB_OFF_ON_DELAY_US,
		.ops = &qcom_lcdb_ops,
	},
	[LCDB_NCP] = {
		.name = "lcdb_ncp",
		.of_match = "qcom,lcdb-ncp",
		.owner = THIS_MODULE,
		.type = REGULATOR_VOLTAGE,
		.n_voltages = LCDB_NUM_VOLTAGES,
		.off_on_delay = LCDB_OFF_ON_DELAY_US,
		.ops = &qcom_lcdb_ops,
	},
};

static int qcom_lcdb_read_rail_voltage(struct qcom_lcdb_rail *rail)
{
	struct qcom_lcdb *lcdb = rail->lcdb;
	unsigned int val;
	int ret;

	ret = regmap_read(lcdb->regmap, lcdb->base + rail->reg, &val);
	if (ret)
		return ret;

	val &= LCDB_VOLTAGE_MASK;
	if (val >= LCDB_NUM_VOLTAGES)
		return -EINVAL;

	rail->voltage_uv = qcom_lcdb_selector_voltage(val);
	return 0;
}

static int qcom_lcdb_read_timing(struct qcom_lcdb *lcdb, unsigned int reg,
				 const unsigned int *values)
{
	unsigned int val;
	int ret;

	ret = regmap_read(lcdb->regmap, lcdb->base + reg, &val);
	if (ret)
		return ret;

	lcdb->poll_delay_us += values[val & LCDB_TIMING_MASK];
	return 0;
}

static int qcom_lcdb_hw_init(struct qcom_lcdb *lcdb)
{
	unsigned int val;
	int ret;
	int i;

	for (i = 0; i < LCDB_NUM_RAILS; i++) {
		ret = qcom_lcdb_read_rail_voltage(&lcdb->rails[i]);
		if (ret)
			return dev_err_probe(lcdb->dev, ret,
					     "failed to read rail %d voltage\n", i);
	}

	for (i = 0; i < ARRAY_SIZE(qcom_lcdb_timing_regs); i++) {
		ret = qcom_lcdb_read_timing(lcdb, qcom_lcdb_timing_regs[i].reg,
					    qcom_lcdb_timing_regs[i].values);
		if (ret)
			return dev_err_probe(lcdb->dev, ret,
					     "failed to read timing register 0x%x\n",
					     qcom_lcdb_timing_regs[i].reg);
	}

	ret = regmap_read(lcdb->regmap, lcdb->base + LCDB_MODULE_EN_REG, &val);
	if (ret)
		return dev_err_probe(lcdb->dev, ret,
				     "failed to read module enable state\n");

	if (val & LCDB_MODULE_EN_BIT)
		return 0;

	ret = regmap_read(lcdb->regmap, lcdb->base + LCDB_MODULE_RDY_REG, &val);
	if (ret)
		return dev_err_probe(lcdb->dev, ret,
				     "failed to read module ready state\n");

	if (!(val & LCDB_MODULE_RDY_BIT)) {
		ret = regmap_update_bits(lcdb->regmap,
					 lcdb->base + LCDB_MODULE_RDY_REG,
					 LCDB_MODULE_RDY_BIT, LCDB_MODULE_RDY_BIT);
		if (ret)
			return dev_err_probe(lcdb->dev, ret,
					     "failed to set module ready\n");
	}

	return 0;
}

static int qcom_lcdb_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct qcom_lcdb *lcdb;
	struct regulator_dev *rdev;
	int ret;
	int i;

	lcdb = devm_kzalloc(dev, sizeof(*lcdb), GFP_KERNEL);
	if (!lcdb)
		return -ENOMEM;

	lcdb->dev = dev;
	ret = of_property_read_u32(dev->of_node, "reg", &lcdb->base);
	if (ret)
		return dev_err_probe(dev, ret, "missing LCDB base address\n");

	lcdb->regmap = dev_get_regmap(dev->parent, NULL);
	if (!lcdb->regmap)
		return dev_err_probe(dev, -ENODEV, "failed to get parent regmap\n");

	mutex_init(&lcdb->lock);
	lcdb->rails[LCDB_LDO].lcdb = lcdb;
	lcdb->rails[LCDB_LDO].reg = LCDB_LDO_VOLTAGE_REG;
	lcdb->rails[LCDB_NCP].lcdb = lcdb;
	lcdb->rails[LCDB_NCP].reg = LCDB_NCP_VOLTAGE_REG;
	lcdb->matches[LCDB_LDO].name = "qcom,lcdb-ldo";
	lcdb->matches[LCDB_LDO].desc = &qcom_lcdb_descs[LCDB_LDO];
	lcdb->matches[LCDB_NCP].name = "qcom,lcdb-ncp";
	lcdb->matches[LCDB_NCP].desc = &qcom_lcdb_descs[LCDB_NCP];
	platform_set_drvdata(pdev, lcdb);

	ret = of_regulator_match(dev, dev->of_node, lcdb->matches,
				 LCDB_NUM_RAILS);
	if (ret < 0)
		return dev_err_probe(dev, ret, "failed to match regulator nodes\n");
	if (ret != LCDB_NUM_RAILS)
		return dev_err_probe(dev, -EINVAL,
				     "both ldo and ncp nodes are required\n");

	pr_err("R419_LCDB match ldo=%s ncp=%s\n",
	       lcdb->matches[LCDB_LDO].of_node ?
	       lcdb->matches[LCDB_LDO].of_node->full_name : "(null)",
	       lcdb->matches[LCDB_NCP].of_node ?
	       lcdb->matches[LCDB_NCP].of_node->full_name : "(null)");

	ret = qcom_lcdb_hw_init(lcdb);
	if (ret)
		return ret;

	for (i = 0; i < LCDB_NUM_RAILS; i++) {
		struct regulator_config config = {
			.dev = dev,
			.init_data = lcdb->matches[i].init_data,
			.of_node = lcdb->matches[i].of_node,
			.regmap = lcdb->regmap,
			.driver_data = &lcdb->rails[i],
		};

		rdev = devm_regulator_register(dev, &qcom_lcdb_descs[i], &config);
		if (IS_ERR(rdev))
			return dev_err_probe(dev, PTR_ERR(rdev),
					     "failed to register %s regulator\n",
					     qcom_lcdb_descs[i].name);
	}

	return 0;
}

static const struct of_device_id qcom_lcdb_of_match[] = {
	{ .compatible = "qcom,qpnp-lcdb-regulator" },
	{ }
};
MODULE_DEVICE_TABLE(of, qcom_lcdb_of_match);

static struct platform_driver qcom_lcdb_driver = {
	.driver = {
		.name = "qcom-qpnp-lcdb-regulator",
		.of_match_table = qcom_lcdb_of_match,
	},
	.probe = qcom_lcdb_probe,
};
module_platform_driver(qcom_lcdb_driver);

MODULE_DESCRIPTION("Qualcomm QPNP LCDB regulator driver");
MODULE_LICENSE("GPL");
