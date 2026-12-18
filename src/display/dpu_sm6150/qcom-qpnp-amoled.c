// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal PM6150L AMOLED AB/IBB rail bring-up for the violet LCD panel.
 *
 * The AB (positive) and IBB (negative) rails are SWIRE/hardware controlled on
 * this PMIC: there is no voltage DAC for software to program.  Turning a rail
 * on only requires clearing its pull-down bit and waiting for the AB block to
 * report VREG_OK.  This mirrors qpnp_ab_pd_control(), qpnp_ibb_pd_control()
 * and qpnp_ab_poll_vreg_ok() from the vendor qpnp-amoled-regulator driver.
 *
 * R427: the vendor violet device tree gives the shenchao NT36672A panel
 * "vddio + lab + ibb" and only these AB/IBB outputs actually reach its VSP/VSN
 * pins, so the panel cannot answer DCS reads until both rails are released.
 */

#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/workqueue.h>

#define AMOLED_PERIPH_TYPE_REG	0x04
#define AB_PERIPH_TYPE		0x24
#define IBB_PERIPH_TYPE		0x20

#define AB_STATUS1_REG		0x08
#define VREG_OK_BIT		BIT(6)
#define AB_LDO_PD_CTL_REG	0x78

#define IBB_PD_CTL_REG		0x47
#define IBB_ENABLE_PD_BIT	BIT(7)

#define VREG_OK_HIGH_TRIES	8
#define VREG_OK_STEP_US		10000

struct qcom_amoled {
	struct device *dev;
	struct regmap *regmap;
	u32 ab_base;
	u32 ibb_base;
	unsigned int ab_type;
	unsigned int ibb_type;
	bool ab_on;
	bool ibb_on;
	struct delayed_work bringup;
};

static int amoled_poll_vreg_ok(struct qcom_amoled *chip)
{
	unsigned int val;
	int i;
	int high = 0;

	for (i = 0; i < VREG_OK_HIGH_TRIES * 10; i++) {
		if (regmap_read(chip->regmap, chip->ab_base + AB_STATUS1_REG, &val))
			return -EIO;

		if (val & VREG_OK_BIT) {
			if (++high >= VREG_OK_HIGH_TRIES)
				return 0;
		} else {
			high = 0;
		}
		udelay(VREG_OK_STEP_US);
	}

	return -ETIMEDOUT;
}

static int amoled_ab_rail_on(struct qcom_amoled *chip)
{
	unsigned int status1 = 0;
	int ret;

	ret = regmap_write(chip->regmap, chip->ab_base + AB_LDO_PD_CTL_REG, 0x00);
	if (ret)
		return ret;

	ret = amoled_poll_vreg_ok(chip);
	regmap_read(chip->regmap, chip->ab_base + AB_STATUS1_REG, &status1);
	dev_err(chip->dev,
		"R427_AMOLED ab_on pd=0 poll=%d status1=%02x\n",
		ret, status1 & 0xff);
	if (ret)
		return ret;

	chip->ab_on = true;
	return 0;
}

static int amoled_ibb_rail_on(struct qcom_amoled *chip)
{
	unsigned int pd_ctl = 0;
	int ret;

	ret = regmap_update_bits(chip->regmap, chip->ibb_base + IBB_PD_CTL_REG,
				 IBB_ENABLE_PD_BIT, 0);
	if (ret)
		return ret;

	ret = regmap_read(chip->regmap, chip->ibb_base + IBB_PD_CTL_REG, &pd_ctl);
	if (ret)
		return ret;

	dev_err(chip->dev, "R427_AMOLED ibb_on pd_ctl=%02x\n", pd_ctl & 0xff);
	chip->ibb_on = true;
	return 0;
}

static int amoled_ab_enable(struct regulator_dev *rdev)
{
	return amoled_ab_rail_on(rdev_get_drvdata(rdev));
}

static int amoled_ab_disable(struct regulator_dev *rdev)
{
	struct qcom_amoled *chip = rdev_get_drvdata(rdev);

	chip->ab_on = false;
	return regmap_write(chip->regmap, chip->ab_base + AB_LDO_PD_CTL_REG,
			    BIT(7));
}

static int amoled_ab_is_enabled(struct regulator_dev *rdev)
{
	struct qcom_amoled *chip = rdev_get_drvdata(rdev);

	return chip->ab_on;
}

static int amoled_ibb_enable(struct regulator_dev *rdev)
{
	return amoled_ibb_rail_on(rdev_get_drvdata(rdev));
}

static int amoled_ibb_disable(struct regulator_dev *rdev)
{
	struct qcom_amoled *chip = rdev_get_drvdata(rdev);

	chip->ibb_on = false;
	return regmap_update_bits(chip->regmap, chip->ibb_base + IBB_PD_CTL_REG,
				  IBB_ENABLE_PD_BIT, IBB_ENABLE_PD_BIT);
}

static int amoled_ibb_is_enabled(struct regulator_dev *rdev)
{
	struct qcom_amoled *chip = rdev_get_drvdata(rdev);

	return chip->ibb_on;
}

static const struct regulator_ops amoled_ab_ops = {
	.enable		= amoled_ab_enable,
	.disable	= amoled_ab_disable,
	.is_enabled	= amoled_ab_is_enabled,
};

static const struct regulator_ops amoled_ibb_ops = {
	.enable		= amoled_ibb_enable,
	.disable	= amoled_ibb_disable,
	.is_enabled	= amoled_ibb_is_enabled,
};

static const struct regulator_desc amoled_ab_desc = {
	.name		= "ab",
	.type		= REGULATOR_VOLTAGE,
	.owner		= THIS_MODULE,
	.ops		= &amoled_ab_ops,
};

static const struct regulator_desc amoled_ibb_desc = {
	.name		= "ibb",
	.type		= REGULATOR_VOLTAGE,
	.owner		= THIS_MODULE,
	.ops		= &amoled_ibb_ops,
};

static void amoled_bringup_work(struct work_struct *work)
{
	struct qcom_amoled *chip = container_of(to_delayed_work(work),
						struct qcom_amoled, bringup);
	unsigned int val = 0;
	int rc;

	/* 0xec10 is LCDB VREG_OK: proves this regmap still reads the PMIC. */
	rc = regmap_read(chip->regmap, 0xec10, &val);
	dev_err(chip->dev, "R427_AMOLED ref lcdb@ec10 rc=%d val=%02x\n",
		rc, val & 0xff);

	rc = regmap_read(chip->regmap, chip->ab_base + AMOLED_PERIPH_TYPE_REG, &val);
	dev_err(chip->dev, "R427_AMOLED ref ab@%04x type rc=%d val=%02x\n",
		chip->ab_base, rc, val & 0xff);

	if (!chip->ab_base || !chip->ibb_base)
		return;

	amoled_ab_rail_on(chip);
	amoled_ibb_rail_on(chip);
}

static int qcom_amoled_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *child;
	struct device_node *ab_node = NULL;
	struct device_node *ibb_node = NULL;
	struct qcom_amoled *chip;
	struct regulator_config config = { };
	struct regulator_dev *rdev;

	chip = devm_kzalloc(dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = dev;
	chip->regmap = dev_get_regmap(dev->parent, NULL);
	if (!chip->regmap)
		return dev_err_probe(dev, -ENODEV, "failed to get parent regmap\n");

	for_each_available_child_of_node(dev->of_node, child) {
		unsigned int type = 0;
		u32 base = 0;
		int rc;

		rc = of_property_read_u32(child, "reg", &base);
		dev_err(dev, "R427_AMOLED child=%s reg_rc=%d base=%04x\n",
			child->full_name, rc, base);
		if (rc)
			continue;

		rc = regmap_read(chip->regmap, base + AMOLED_PERIPH_TYPE_REG, &type);
		dev_err(dev, "R427_AMOLED   type_rc=%d type=%02x\n", rc, type);

		if (!rc && type == AB_PERIPH_TYPE) {
			chip->ab_base = base;
			chip->ab_type = type;
			ab_node = of_node_get(child);
		} else if (!rc && type == IBB_PERIPH_TYPE) {
			chip->ibb_base = base;
			chip->ibb_type = type;
			ibb_node = of_node_get(child);
		} else if (!chip->ab_base && of_node_name_eq(child, "ab")) {
			chip->ab_base = base;
			ab_node = of_node_get(child);
		} else if (!chip->ibb_base && of_node_name_eq(child, "ibb")) {
			chip->ibb_base = base;
			ibb_node = of_node_get(child);
		}
	}

	dev_err(dev, "R427_AMOLED ab=%04x/%02x ibb=%04x/%02x\n",
		chip->ab_base, chip->ab_type, chip->ibb_base, chip->ibb_type);

	if (!chip->ab_base || !chip->ibb_base)
		return dev_err_probe(dev, -ENODEV, "AB/IBB child not found\n");

	platform_set_drvdata(pdev, chip);

	config.dev = dev;
	config.driver_data = chip;
	config.of_node = ab_node;
	rdev = devm_regulator_register(dev, &amoled_ab_desc, &config);
	if (IS_ERR(rdev))
		return dev_err_probe(dev, PTR_ERR(rdev), "failed to register ab\n");

	config.of_node = ibb_node;
	rdev = devm_regulator_register(dev, &amoled_ibb_desc, &config);
	if (IS_ERR(rdev))
		return dev_err_probe(dev, PTR_ERR(rdev), "failed to register ibb\n");

	/* The PMIC rails are only readable once the SPMI slave is fully up, so
	 * keep bring-up out of probe and retry it 5 s later (still before the
	 * DSI panel is prepared).
	 */
	INIT_DELAYED_WORK(&chip->bringup, amoled_bringup_work);
	schedule_delayed_work(&chip->bringup, msecs_to_jiffies(5000));

	return 0;
}

static const struct of_device_id qcom_amoled_of_match[] = {
	{ .compatible = "qcom,qpnp-amoled-regulator" },
	{ }
};
MODULE_DEVICE_TABLE(of, qcom_amoled_of_match);

static struct platform_driver qcom_amoled_driver = {
	.driver = {
		.name		= "qcom-qpnp-amoled",
		.of_match_table	= qcom_amoled_of_match,
	},
	.probe	= qcom_amoled_probe,
};
module_platform_driver(qcom_amoled_driver);

MODULE_DESCRIPTION("Qualcomm PM6150L AMOLED AB/IBB regulator driver");
MODULE_LICENSE("GPL v2");
