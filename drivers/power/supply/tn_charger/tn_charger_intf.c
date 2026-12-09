// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 Tinno Inc.
 */

/*
 *
 * Filename:
 * ---------
 *    tn_charger.c
 *
 * Project:
 * --------
 *   Android_Software
 *
 * Description:
 * ------------
 *   This Module defines functions of Battery charging
 *
 * Author:
 * -------
 * Wy Chuang
 *
 */
#include <linux/init.h>		/* For init/exit macros */
#include <linux/module.h>	/* For MODULE_ marcros  */
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/spinlock.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include <linux/kdev_t.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/types.h>
#include <linux/wait.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/sched.h>
#include <linux/poll.h>
#include <linux/power_supply.h>
#include <linux/pm_wakeup.h>
#include <linux/time.h>
#include <linux/mutex.h>
#include <linux/kthread.h>
#include <linux/proc_fs.h>
#include <linux/platform_device.h>
#include <linux/seq_file.h>
#include <linux/scatterlist.h>
#include <linux/suspend.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/reboot.h>
#include <linux/mfd/mt6397/core.h>/* PMIC MFD core header */
#include <linux/regmap.h>
#include <linux/of_platform.h>
//#include <linux/platform_data/et64xx.h>

#include "tn_charger.h"
#if IS_ENABLED(CONFIG_CHARGER_SGM41513) || IS_ENABLED(CONFIG_CHARGER_CX2560X)
extern void get_vbus_voltage_ext(int *val);
#endif
int get_uisoc(struct tn_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret;

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 50;
	} else {
		prop.intval = EXTERNAL_GET_CAPACITY;
		ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_CAPACITY, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_uisoc);

int get_battery_voltage(struct tn_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret;

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 3999;
	} else {
		ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_VOLTAGE_NOW, &prop);
		ret = prop.intval / 1000;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_battery_voltage);

int get_battery_temperature(struct tn_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret = 0;
	int tmp_ret = 0;

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 27;
	} else {
		tmp_ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_TEMP, &prop);
		ret = prop.intval / 10;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_battery_temperature);

int get_battery_current(struct tn_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret = 0;
	int tmp_ret = 0;

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 0;
	} else {
		tmp_ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_CURRENT_NOW, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_battery_current);

static int get_pmic_vbus(struct tn_charger *info, int *vchr)
{

#if IS_ENABLED(CONFIG_CHARGER_SGM41513) || IS_ENABLED(CONFIG_CHARGER_CX2560X)
	int val;
	get_vbus_voltage_ext(&val);
	*vchr = val;
	return 0;
#else
	union power_supply_propval prop;
	static struct power_supply *chg_psy;
	int ret = 0;

	chg_psy = power_supply_get_by_name("tn_charger_type");

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s Couldn't get chg_psy\n", __func__);
	} else {
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_VOLTAGE_NOW, &prop);
	}
	*vchr = prop.intval;

	chr_debug("%s vbus:%d\n", __func__,
		*vchr);
	return ret;
#endif
}

int get_vbus(struct tn_charger *info)
{
	int ret = 0;
	int vchr = 0;

	if (info == NULL)
		return 0;
	ret = charger_dev_get_vbus(info->chg1_dev, &vchr);
	if (ret < 0) {
		ret = get_pmic_vbus(info, &vchr);
		if (ret < 0)
			chr_debug("%s: get vbus failed: %d\n", __func__, ret);
	}

	chr_debug("%s :%dmV\n", __func__, vchr);
	return vchr;
}
EXPORT_SYMBOL(get_vbus);

int get_ibat(struct tn_charger *info)
{
	int ret = 0;
	int ibat = 0;

	if (info == NULL)
		return -EINVAL;
	ret = charger_dev_get_ibat(info->chg1_dev, &ibat);
	if (ret < 0)
		chr_debug("%s: get ibat failed: %d\n", __func__, ret);

	return ibat / 1000;
}
EXPORT_SYMBOL(get_ibat);

int get_ibus(struct tn_charger *info)
{
	int ret = 0;
	int chg1_ibus = 0;
	int chg2_ibus = 0;

	if (info == NULL)
		return -EINVAL;
	ret = charger_dev_get_ibus(info->chg1_dev, &chg1_ibus);
	if (ret < 0)
		chr_debug("%s: get chg1_ibus failed: %d\n", __func__, ret);

	ret = charger_dev_get_ibus(info->chg2_dev, &chg2_ibus);
	if (ret < 0)
		chr_debug("%s: get chg2_ibus failed: %d\n", __func__, ret);

	chr_debug("%s: get_ibus:%d\n", __func__, chg1_ibus + chg2_ibus);
	return (chg1_ibus + chg2_ibus) / 1000;
}
EXPORT_SYMBOL(get_ibus);

bool is_battery_exist(struct tn_charger *info)
{
	union power_supply_propval prop;
	struct power_supply *bat_psy = NULL;
	int ret = 0;
	int tmp_ret = 0;

	bat_psy = info->bat_psy;

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s retry to get bat_psy\n", __func__);
		bat_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "gauge");
		info->bat_psy = bat_psy;
	}

	if (bat_psy == NULL || IS_ERR(bat_psy)) {
		chr_err("%s Couldn't get bat_psy\n", __func__);
		ret = 1;
	} else {
		tmp_ret = power_supply_get_property(bat_psy,
			POWER_SUPPLY_PROP_PRESENT, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(is_battery_exist);

bool is_charger_exist(struct tn_charger *info)
{
	union power_supply_propval prop;
	static struct power_supply *chg_psy;
	int ret;
	int tmp_ret = 0;
#if 0
	int rearpogo_dcp_flag = 0;
	int botpogo_dcp_flag = 0;
	int rearpogo_sdp_flag = 0;

	get_rearpogo_sdp_flag(&rearpogo_sdp_flag);
	get_rearpogo_dcp_flag(&rearpogo_dcp_flag);
	get_botpogo_dcp_flag(&botpogo_dcp_flag);
	chr_err("%s %d %d %d\n", __func__, rearpogo_sdp_flag, rearpogo_dcp_flag, botpogo_dcp_flag);
	if(rearpogo_dcp_flag == 1 || botpogo_dcp_flag == 1 || rearpogo_sdp_flag == 1) {
		return 1;
	}
#endif
	chg_psy = info->chg_psy;

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s retry to get chg_psy\n", __func__);
#if IS_ENABLED(CONFIG_CHARGER_SGM4154X) || IS_ENABLED(CONFIG_CHARGER_CX2560X)
		chg_psy = power_supply_get_by_name("cx2560x");
		if (IS_ERR_OR_NULL(chg_psy)) {
			chr_err("%s get cx2560x chg psy failed\n", __func__);
			chg_psy = power_supply_get_by_name("sgm4154x-charger");
			if (IS_ERR_OR_NULL(chg_psy)) {
				chr_err("%s get sgm41542 chg psy failed\n", __func__);
			}
		}
#else
		chg_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "charger");
#endif
		info->chg_psy = chg_psy;
	}

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		pr_notice("%s Couldn't get chg_psy\n", __func__);
		ret = -1;
	} else {
		tmp_ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_ONLINE, &prop);
		ret = prop.intval;
	}

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(is_charger_exist);

int get_charger_type(struct tn_charger *info)
{
	union power_supply_propval prop = {0};
	union power_supply_propval prop2 = {0};
	union power_supply_propval prop3 = {0};
	static struct power_supply *chg_psy;
	int ret;
#if 0
	int rearpogo_dcp_flag = 0;
	int botpogo_dcp_flag = 0;
	int rearpogo_sdp_flag = 0;

	get_rearpogo_sdp_flag(&rearpogo_sdp_flag);
	get_rearpogo_dcp_flag(&rearpogo_dcp_flag);
	get_botpogo_dcp_flag(&botpogo_dcp_flag);
	chr_err( "%s %d %d %d\n", __func__, rearpogo_sdp_flag, rearpogo_dcp_flag, botpogo_dcp_flag);
	if(rearpogo_dcp_flag == 1 || botpogo_dcp_flag == 1 || rearpogo_sdp_flag == 1) {
		return POWER_SUPPLY_TYPE_USB;
	}
#endif
	chg_psy = info->chg_psy;

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s retry to get chg_psy\n", __func__);
#if IS_ENABLED(CONFIG_CHARGER_SGM4154X) || IS_ENABLED(CONFIG_CHARGER_CX2560X)
		chg_psy = power_supply_get_by_name("cx2560x");
		if (IS_ERR_OR_NULL(chg_psy)) {
			chr_err("%s get cx2560x chg psy failed\n", __func__);
			chg_psy = power_supply_get_by_name("sgm4154x-charger");
			if (IS_ERR_OR_NULL(chg_psy)) {
				chr_err("%s get sgm41542 chg psy failed\n", __func__);
			}
		}
#else
		chg_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "charger");
#endif
		info->chg_psy = chg_psy;
	}

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s Couldn't get chg_psy\n", __func__);
	} else {
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_ONLINE, &prop);

		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_TYPE, &prop2);

		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_USB_TYPE, &prop3);

		if (prop.intval == 0 ||
		    (prop2.intval == POWER_SUPPLY_TYPE_USB &&
		    prop3.intval == POWER_SUPPLY_USB_TYPE_UNKNOWN))
			prop2.intval = POWER_SUPPLY_TYPE_UNKNOWN;
	}

	chr_info("%s online:%d type:%d usb_type:%d\n", __func__,
		prop.intval,
		prop2.intval,
		prop3.intval);

	return prop2.intval;
}
EXPORT_SYMBOL(get_charger_type);

int get_usb_type(struct tn_charger *info)
{
	union power_supply_propval prop = {0};
	union power_supply_propval prop2 = {0};
	static struct power_supply *chg_psy;
	int ret;
#if 0
	int rearpogo_dcp_flag = 0;
	int botpogo_dcp_flag = 0;
	int rearpogo_sdp_flag = 0;

	get_rearpogo_sdp_flag(&rearpogo_sdp_flag);
	get_rearpogo_dcp_flag(&rearpogo_dcp_flag);
	get_botpogo_dcp_flag(&botpogo_dcp_flag);
	chr_err("%s %d %d %d\n", __func__, rearpogo_sdp_flag, rearpogo_dcp_flag, botpogo_dcp_flag);
	if(rearpogo_dcp_flag == 1 || botpogo_dcp_flag == 1 || rearpogo_sdp_flag == 1) {
		return POWER_SUPPLY_USB_TYPE_SDP;
	}
#endif
	chg_psy = info->chg_psy;

	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s retry to get chg_psy\n", __func__);
#if IS_ENABLED(CONFIG_CHARGER_SGM4154X) || IS_ENABLED(CONFIG_CHARGER_CX2560X)
		chg_psy = devm_power_supply_get_by_phandle(&info->pdev->dev, "cx2560x");
		if (IS_ERR_OR_NULL(chg_psy)) {
			chr_err("%s get cx2560x chg psy failed\n", __func__);
			chg_psy = power_supply_get_by_name("sgm4154x-charger");
			if (IS_ERR_OR_NULL(chg_psy)) {
				chr_err("%s get sgm41542 chg psy failed\n", __func__);
			}
		}
#else
		chg_psy = devm_power_supply_get_by_phandle(&info->pdev->dev,
						       "charger");
#endif
		info->chg_psy = chg_psy;
	}
	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		chr_err("%s Couldn't get chg_psy\n", __func__);
	} else {
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_ONLINE, &prop);
		ret = power_supply_get_property(chg_psy,
			POWER_SUPPLY_PROP_USB_TYPE, &prop2);
	}
	chr_debug("%s online:%d usb_type:%d\n", __func__,
		prop.intval,
		prop2.intval);
	return prop2.intval;
}
EXPORT_SYMBOL(get_usb_type);

int get_charger_temperature(struct tn_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int tchg_min = 0, tchg_max = 0;

	if (info == NULL)
		return 0;

	ret = charger_dev_get_temperature(chg, &tchg_min, &tchg_max);
	if (ret < 0)
		chr_err("%s: get temperature failed: %d\n", __func__, ret);
	else
		ret = (tchg_max + tchg_min) / 2;

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}

int get_charger_charging_current(struct tn_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int olduA = 0;

	if (info == NULL)
		return 0;
	ret = charger_dev_get_charging_current(chg, &olduA);
	if (ret < 0)
		chr_err("%s: get charging current failed: %d\n", __func__, ret);
	else
		ret = olduA;

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_charger_charging_current);

int get_charger_input_current(struct tn_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int olduA = 0;

	if (info == NULL)
		return 0;
	ret = charger_dev_get_input_current(chg, &olduA);
	if (ret < 0)
		chr_err("%s: get input current failed: %d\n", __func__, ret);
	else
		ret = olduA;

	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_charger_input_current);

int get_charger_zcv(struct tn_charger *info,
	struct charger_device *chg)
{
	int ret = 0;
	int zcv = 0;

	if (info == NULL)
		return 0;

	ret = charger_dev_get_zcv(chg, &zcv);
	if (ret < 0)
		chr_err("%s: get charger zcv failed: %d\n", __func__, ret);
	else
		ret = zcv;
	chr_debug("%s:%d\n", __func__,
		ret);
	return ret;
}
EXPORT_SYMBOL(get_charger_zcv);

#define PMIC_RG_VCDT_HV_EN_ADDR		0xb88
#define PMIC_RG_VCDT_HV_EN_MASK		0x1
#define PMIC_RG_VCDT_HV_EN_SHIFT	11

static void pmic_set_register_value(struct regmap *map,
	unsigned int addr,
	unsigned int mask,
	unsigned int shift,
	unsigned int val)
{
	regmap_update_bits(map,
		addr,
		mask << shift,
		val << shift);
}

unsigned int pmic_get_register_value(struct regmap *map,
	unsigned int addr,
	unsigned int mask,
	unsigned int shift)
{
	unsigned int value = 0;

	regmap_read(map, addr, &value);
	value =
		(value &
		(mask << shift))
		>> shift;
	return value;
}

int disable_hw_ovp(struct tn_charger *info, int en)
{
	struct device_node *pmic_node;
	struct platform_device *pmic_pdev;
	struct mt6397_chip *chip;
	struct regmap *regmap;

	pmic_node = of_parse_phandle(info->pdev->dev.of_node, "pmic", 0);
	if (!pmic_node) {
		chr_err("get pmic_node fail\n");
		return -1;
	}

	pmic_pdev = of_find_device_by_node(pmic_node);
	if (!pmic_pdev) {
		chr_err("get pmic_pdev fail\n");
		return -1;
	}
	chip = dev_get_drvdata(&(pmic_pdev->dev));

	if (!chip) {
		chr_err("get chip fail\n");
		return -1;
	}

	regmap = chip->regmap;

	pmic_set_register_value(regmap,
		PMIC_RG_VCDT_HV_EN_ADDR,
		PMIC_RG_VCDT_HV_EN_SHIFT,
		PMIC_RG_VCDT_HV_EN_MASK,
		en);

	return 0;
}
EXPORT_SYMBOL(disable_hw_ovp);
MODULE_LICENSE("GPL v2");
