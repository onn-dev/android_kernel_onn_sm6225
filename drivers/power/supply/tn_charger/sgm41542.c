// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/init.h>     /* For init/exit macros */
#include <linux/module.h>   /* For MODULE_ marcros  */
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#ifdef CONFIG_OF
    #include <linux/of.h>
    #include <linux/of_irq.h>
    #include <linux/of_address.h>
    #include <linux/of_device.h>
#endif
//#include <mt-plat/mtk_boot.h>
//#include <mt-plat/upmu_common.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/power_supply.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regulator/machine.h>
#include "sgm41542.h"
#include "charger_class.h"
#include "tn_charger.h"


int debug_log_level = 2;

int sgm41513d_get_debug_level(void)
{
	return debug_log_level;
}

#define SGM41513D_DEBUG_LEVEL 3
#define SGM41513D_INFO_LEVEL 2
#define SGM41513D_ERROR_LEVEL 1

#define SGM41513D_DEBUG(fmt, args...) do { \
	if (sgm41513d_get_debug_level() >= SGM41513D_DEBUG_LEVEL) {  \
		printk(KERN_ERR "sgm41513d-charger: %s:"fmt"\n", __func__, ##args); \
	}          \
} while (0)

#define SGM41513D_INFO(fmt, args...) do { \
	if (sgm41513d_get_debug_level() >= SGM41513D_INFO_LEVEL) {  \
		printk(KERN_ERR "sgm41513d-charger: %s:"fmt"\n", __func__, ##args); \
	}          \
} while (0)

#define SGM41513D_ERROR(fmt, args...) do { \
	if (sgm41513d_get_debug_level() >= SGM41513D_ERROR_LEVEL) {  \
		printk(KERN_ERR "sgm41513d-charger: %s:"fmt"\n", __func__, ##args); \
	}          \
} while (0)

static int sgm4154x_is_enabled_vbus(struct regulator_dev *rdev);
int re_detect = 0;

#define SGM4154x_REG_NUM    (0xF)
static bool is_vbus_gd = false;
/* SGM4154x REG06 BOOST_LIM[5:4], uV */
static const unsigned int BOOST_VOLT_LIMIT[] =
{
    4850000, 5000000, 5150000, 5300000
};
/* SGM4154x REG02 BOOST_LIM[7:7], uA */
#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
static const unsigned int BOOST_CURRENT_LIMIT[] =
{
    1200000, 2000000
};
#else
static const unsigned int BOOST_CURRENT_LIMIT[] =
{
    500000, 1200000
};
#endif

#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))

static const unsigned int IPRECHG_CURRENT_STABLE[] =
{
    5000, 10000, 15000, 20000, 30000, 40000, 50000, 60000,
    80000, 100000, 120000, 140000, 160000, 180000, 200000, 240000
};

static const unsigned int ITERM_CURRENT_STABLE[] =
{
    5000, 10000, 15000, 20000, 30000, 40000, 50000, 60000,
    80000, 100000, 120000, 140000, 160000, 180000, 200000, 240000
};
#endif

static enum power_supply_usb_type sgm4154x_usb_type[] =
{
    POWER_SUPPLY_USB_TYPE_UNKNOWN,
    POWER_SUPPLY_USB_TYPE_SDP,
    POWER_SUPPLY_USB_TYPE_DCP,
    POWER_SUPPLY_USB_TYPE_CDP,
};

static const struct charger_properties sgm4154x_chg_props =
{
    .alias_name = SGM4154x_NAME,
};

/**********************************************************
 *
 *   [Global Variable]
 *
 *********************************************************/
static struct power_supply_desc sgm4154x_power_supply_desc;
static struct charger_device *s_chg_dev_otg;

/**********************************************************
 *
 *   [I2C Function For Read/Write sgm4154x]
 *
 *********************************************************/
static int __sgm4154x_read_byte(struct sgm4154x_device *sgm, u8 reg, u8 *data)
{
    s32 ret;

    ret = i2c_smbus_read_byte_data(sgm->client, reg);
    if (ret < 0)
    {
        SGM41513D_ERROR("i2c read fail: can't read from reg 0x%02X\n", reg);
        return ret;
    }

    *data = (u8) ret;

    return 0;
}

static int __sgm4154x_write_byte(struct sgm4154x_device *sgm, int reg, u8 val)
{
    s32 ret;

    ret = i2c_smbus_write_byte_data(sgm->client, reg, val);
    if (ret < 0)
    {
        SGM41513D_ERROR("i2c write fail: can't write 0x%02X to reg 0x%02X: %d\n",
               val, reg, ret);
        return ret;
    }
    return 0;
}

static int sgm4154x_read_reg(struct sgm4154x_device *sgm, u8 reg, u8 *data)
{
    int ret;

    mutex_lock(&sgm->i2c_rw_lock);
    ret = __sgm4154x_read_byte(sgm, reg, data);
    mutex_unlock(&sgm->i2c_rw_lock);

    return ret;
}
#if 0
static int sgm4154x_write_reg(struct sgm4154x_device *sgm, u8 reg, u8 val)
{
    int ret;

    mutex_lock(&sgm->i2c_rw_lock);
    ret = __sgm4154x_write_byte(sgm, reg, val);
    mutex_unlock(&sgm->i2c_rw_lock);

    if (ret)
        SGM41513D_ERROR("Failed: reg=%02X, ret=%d\n", reg, ret);

    return ret;
}
#endif
static int sgm4154x_update_bits(struct sgm4154x_device *sgm, u8 reg,
                                u8 mask, u8 val)
{
    int ret;
    u8 tmp;

    mutex_lock(&sgm->i2c_rw_lock);
    ret = __sgm4154x_read_byte(sgm, reg, &tmp);
    if (ret)
    {
        SGM41513D_ERROR("Failed: reg=%02X, ret=%d\n", reg, ret);
        goto out;
    }

    tmp &= ~mask;
    tmp |= val & mask;

    ret = __sgm4154x_write_byte(sgm, reg, tmp);
    if (ret)
        SGM41513D_ERROR("Failed: reg=%02X, ret=%d\n", reg, ret);

out:
    mutex_unlock(&sgm->i2c_rw_lock);
    return ret;
}

/**********************************************************
 *
 *   [Internal Function]
 *
 *********************************************************/

static int sgm4154x_set_watchdog_timer(struct sgm4154x_device *sgm, int time)
{
    int ret;
    u8 reg_val;

    if (time == 0)
        reg_val = SGM4154x_WDT_TIMER_DISABLE;
    else if (time == 40)
        reg_val = SGM4154x_WDT_TIMER_40S;
    else if (time == 80)
        reg_val = SGM4154x_WDT_TIMER_80S;
    else
        reg_val = SGM4154x_WDT_TIMER_160S;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_5,
                               SGM4154x_WDT_TIMER_MASK, reg_val);

    return ret;
}

#if 0
static int sgm4154x_get_term_curr(struct sgm4154x_device *sgm)
{
    int ret;
    u8 reg_val;
    int curr;
    int offset = SGM4154x_TERMCHRG_I_MIN_uA;

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_3, &reg_val);
    if (ret)
        return ret;

    reg_val &= SGM4154x_TERMCHRG_CUR_MASK;
    curr = reg_val * SGM4154x_TERMCHRG_CURRENT_STEP_uA + offset;
    return curr;
}

static int sgm4154x_get_prechrg_curr(struct sgm4154x_device *sgm)
{
    int ret;
    u8 reg_val;
    int curr;
    int offset = SGM4154x_PRECHRG_I_MIN_uA;

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_3, &reg_val);
    if (ret)
        return ret;

    reg_val = (reg_val & SGM4154x_PRECHRG_CUR_MASK) >> 4;
    curr = reg_val * SGM4154x_PRECHRG_CURRENT_STEP_uA + offset;
    return curr;
}

#endif
static int sgm4154x_en_term(struct sgm4154x_device *sgm)
{
    int ret;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_5,
                               SGM4154x_TERM_EN, SGM4154x_TERM_EN);

    return ret;
}

static int sgm4154x_set_term_curr(struct charger_device *chg_dev, u32 uA)
{
    u8 reg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);
#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))

    for (reg_val = 1; reg_val < 16 && uA >= ITERM_CURRENT_STABLE[reg_val]; reg_val++)
        ;
    reg_val--;
#else
    if (uA < SGM4154x_TERMCHRG_I_MIN_uA)
        uA = SGM4154x_TERMCHRG_I_MIN_uA;
    else if (uA > SGM4154x_TERMCHRG_I_MAX_uA)
        uA = SGM4154x_TERMCHRG_I_MAX_uA;

    reg_val = (uA - SGM4154x_TERMCHRG_I_MIN_uA) / SGM4154x_TERMCHRG_CURRENT_STEP_uA;
#endif

    return sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_3,
                                SGM4154x_TERMCHRG_CUR_MASK, reg_val);
}

static int sgm4154x_set_prechrg_curr(struct sgm4154x_device *sgm, int uA)
{
    u8 reg_val;

#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
    for (reg_val = 1; reg_val < 16 && uA >= IPRECHG_CURRENT_STABLE[reg_val]; reg_val++)
        ;
    reg_val--;
#else
    if (uA < SGM4154x_PRECHRG_I_MIN_uA)
        uA = SGM4154x_PRECHRG_I_MIN_uA;
    else if (uA > SGM4154x_PRECHRG_I_MAX_uA)
        uA = SGM4154x_PRECHRG_I_MAX_uA;

    reg_val = (uA - SGM4154x_PRECHRG_I_MIN_uA) / SGM4154x_PRECHRG_CURRENT_STEP_uA;
#endif
    reg_val = reg_val << 4;
    return sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_3,
                                SGM4154x_PRECHRG_CUR_MASK, reg_val);
}

static int sgm4154x_get_ichg_curr(struct charger_device *chg_dev, u32 *uA)
{
    int ret;
    u8 ichg;
    u32 curr;

    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_2, &ichg);
    if (ret)
        return ret;

    ichg &= SGM4154x_ICHRG_I_MASK;
#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
    if (ichg <= 0x8)
        curr = ichg * 5000;
    else if (ichg <= 0xF)
        curr = 40000 + (ichg - 0x8) * 10000;
    else if (ichg <= 0x17)
        curr = 110000 + (ichg - 0xF) * 20000;
    else if (ichg <= 0x20)
        curr = 270000 + (ichg - 0x17) * 30000;
    else if (ichg <= 0x30)
        curr = 540000 + (ichg - 0x20) * 60000;
    else if (ichg <= 0x3C)
        curr = 1500000 + (ichg - 0x30) * 120000;
    else
        curr = 3000000;
#else
    curr = ichg * SGM4154x_ICHRG_I_STEP_uA;
#endif
    *uA = curr;
    return 0;
}

static int sgm4154x_get_minichg_curr(struct charger_device *chg_dev, u32 *uA)
{

    *uA = SGM4154x_ICHRG_I_MIN_uA;
    return 0;
}

static int sgm4154x_set_ichrg_curr(struct charger_device *chg_dev, unsigned int uA)
{
    int ret;
    u8 reg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (uA < SGM4154x_ICHRG_I_MIN_uA)
        uA = SGM4154x_ICHRG_I_MIN_uA;
    else if (uA > sgm->init_data.max_ichg)
        uA = sgm->init_data.max_ichg;
#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
    if (uA <= 40000)
        reg_val = uA / 5000;
    else if (uA <= 110000)
        reg_val = 0x08 + (uA - 40000) / 10000;
    else if (uA <= 270000)
        reg_val = 0x0F + (uA - 110000) / 20000;
    else if (uA <= 540000)
        reg_val = 0x17 + (uA - 270000) / 30000;
    else if (uA <= 1500000)
        reg_val = 0x20 + (uA - 540000) / 60000;
    else if (uA <= 2940000)
        reg_val = 0x30 + (uA - 1500000) / 120000;
    else
        reg_val = 0x3d;
#else

    reg_val = uA / SGM4154x_ICHRG_I_STEP_uA;
#endif
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_2,
                               SGM4154x_ICHRG_I_MASK, reg_val);

    return ret;
}

static int sgm4154x_set_vreg_ft(struct sgm4154x_device *sgm, u8 ft)
{
    int ret;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_f,
                               SGM4154x_VINDPM_FT_MASK, ft);

    if (ret)
    {
        SGM41513D_ERROR("fail\n");
        return ret;
    }

    return ret;
}
static int sgm4154x_set_chrg_volt(struct charger_device *chg_dev, u32 chrg_volt)
{
    int ret;
    u8 reg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (chrg_volt < SGM4154x_VREG_V_MIN_uV)
        chrg_volt = SGM4154x_VREG_V_MIN_uV;
    else if (chrg_volt > sgm->init_data.max_vreg)
        chrg_volt = sgm->init_data.max_vreg;

    if (chrg_volt == 4450000) {
	    chrg_volt = 4464000;
	    SGM41513D_DEBUG("cv 4464");
	    sgm4154x_set_vreg_ft(sgm, 0xFF);
    }

    reg_val = (chrg_volt - SGM4154x_VREG_V_MIN_uV) / SGM4154x_VREG_V_STEP_uV;
    reg_val = reg_val << 3;
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_4,
                               SGM4154x_VREG_V_MASK, reg_val);

    return ret;
}

static int sgm4154x_get_chrg_volt(struct charger_device *chg_dev, unsigned int *volt)
{

    int ret;
    u8 vreg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_4, &vreg_val);
    if (ret)
        return ret;

    vreg_val = (vreg_val & SGM4154x_VREG_V_MASK) >> 3;

    if (15 == vreg_val)
        *volt = 4352000; //default
    else if (vreg_val < 25)
        *volt = vreg_val * SGM4154x_VREG_V_STEP_uV + SGM4154x_VREG_V_MIN_uV;

    return 0;

}

static int sgm4154x_get_vindpm_offset_os(struct sgm4154x_device *sgm)
{
    int ret;
    u8 reg_val;

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_f, &reg_val);
    if (ret)
        return ret;

    reg_val = reg_val & SGM4154x_VINDPM_OS_MASK;

    return reg_val;
}

static int sgm4154x_set_vindpm_offset_os(struct sgm4154x_device *sgm, u8 offset_os)
{
    int ret;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_f,
                               SGM4154x_VINDPM_OS_MASK, offset_os);

    if (ret)
    {
        SGM41513D_ERROR("%s fail\n");
        return ret;
    }

    return ret;
}
static int sgm4154x_set_input_volt_lim(struct charger_device *chg_dev, unsigned int vindpm)
{
    int ret;
    unsigned int offset;
    u8 reg_val;
    u8 os_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (vindpm < SGM4154x_VINDPM_V_MIN_uV ||
            vindpm > SGM4154x_VINDPM_V_MAX_uV)
        return -EINVAL;

    if (vindpm < 5900000)
    {
        os_val = 0;
        offset = 3900000;
    }
    else if (vindpm >= 5900000 && vindpm < 7500000)
    {
        os_val = 1;
        offset = 5900000; //uv
    }
    else if (vindpm >= 7500000 && vindpm < 10500000)
    {
        os_val = 2;
        offset = 7500000; //uv
    }
    else
    {
        os_val = 3;
        offset = 10500000; //uv
    }

    sgm4154x_set_vindpm_offset_os(sgm, os_val);
    reg_val = (vindpm - offset) / SGM4154x_VINDPM_STEP_uV;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_6,
                               SGM4154x_VINDPM_V_MASK, reg_val);

    return ret;
}

static int sgm4154x_get_input_volt_lim(struct charger_device *chg_dev, u32 *uV)
{
    int ret;
    int offset;
    u8 vlim;
    int temp;

    struct sgm4154x_device *sgm = charger_get_data(chg_dev);
    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_6, &vlim);
    if (ret)
        return ret;

    temp = sgm4154x_get_vindpm_offset_os(sgm);
    if (0 == temp)
        offset = 3900000; //uv
    else if (1 == temp)
        offset = 5900000;
    else if (2 == temp)
        offset = 7500000;
    else if (3 == temp)
        offset = 10500000;
    else
        return temp;

    *uV = offset + (vlim & 0x0F) * SGM4154x_VINDPM_STEP_uV;

    return 0;
}
/*
static int sgm4154x_get_input_minvolt_lim(struct charger_device *chg_dev, u32 *uV)
{

    *uV = SGM4154x_VINDPM_V_MIN_uV;

    return 0;
}
*/

static int sgm4154x_set_vac_ovp(struct sgm4154x_device *sgm)
{
    int ret = 0;
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_6, SGM4154x_OVP_7, 0);
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_6, SGM4154x_OVP_6, SGM4154x_OVP_6);
    return ret;
}

static int sgm4154x_set_input_curr_lim(struct charger_device *chg_dev, unsigned int iindpm)
{
    int ret;
    u8 reg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (iindpm < SGM4154x_IINDPM_I_MIN_uA ||
            iindpm > SGM4154x_IINDPM_I_MAX_uA)
        return -EINVAL;

#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
    reg_val = (iindpm - SGM4154x_IINDPM_I_MIN_uA) / SGM4154x_IINDPM_STEP_uA;
#else
    if (iindpm >= SGM4154x_IINDPM_I_MIN_uA && iindpm <= 3100000)//default
        reg_val = (iindpm - SGM4154x_IINDPM_I_MIN_uA) / SGM4154x_IINDPM_STEP_uA;
    else if (iindpm > 3100000 && iindpm < SGM4154x_IINDPM_I_MAX_uA)
        reg_val = 0x1E;
    else
        reg_val = SGM4154x_IINDPM_I_MASK;
#endif
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_0,
                               SGM4154x_IINDPM_I_MASK, reg_val);
    SGM41513D_DEBUG("reg_val = 0x%2x\n", reg_val);
    return ret;
}

static int sgm4154x_get_input_curr_lim(struct charger_device *chg_dev, unsigned int *ilim)
{
    int ret;
    u8 reg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_0, &reg_val);
    if (ret)
        return ret;
    if (SGM4154x_IINDPM_I_MASK == (reg_val & SGM4154x_IINDPM_I_MASK))
        *ilim =  SGM4154x_IINDPM_I_MAX_uA;
    else
        *ilim = (reg_val & SGM4154x_IINDPM_I_MASK) * SGM4154x_IINDPM_STEP_uA + SGM4154x_IINDPM_I_MIN_uA;

    return 0;
}

static int sgm4154x_get_input_mincurr_lim(struct charger_device *chg_dev, u32 *ilim)
{

    *ilim = SGM4154x_IINDPM_I_MIN_uA;

    return 0;
}

static int sgm4154x_get_state(struct sgm4154x_device *sgm,
                              struct sgm4154x_state *state)
{
    u8 chrg_stat;
    u8 fault;
    u8 chrg_param_0, chrg_param_1, chrg_param_2;
    int ret;

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_STAT, &chrg_stat);
    if (ret)
    {
        ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_STAT, &chrg_stat);
        if (ret)
        {
            SGM41513D_ERROR("read SGM4154x_CHRG_STAT fail ret = %d\n",ret);
            return ret;
        }
    }
    state->chrg_type = chrg_stat & SGM4154x_VBUS_STAT_MASK;
    state->chrg_stat = chrg_stat & SGM4154x_CHG_STAT_MASK;
    state->online = !!(chrg_stat & SGM4154x_PG_STAT);
    state->therm_stat = !!(chrg_stat & SGM4154x_THERM_STAT);
    state->vsys_stat = !!(chrg_stat & SGM4154x_VSYS_STAT);

    SGM41513D_DEBUG("chrg_type =0x%x,chrg_stat =0x%x online = 0x%x\n", state->chrg_type, state->chrg_stat,
            state->online);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_FAULT, &fault);
    if (ret)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_FAULT fail\n");
        return ret;
    }
    state->chrg_fault = fault;
    state->ntc_fault = fault & SGM4154x_TEMP_MASK;
    state->health = state->ntc_fault;
    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_0, &chrg_param_0);
    if (ret)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_0 fail\n");
        return ret;
    }
    state->hiz_en = !!(chrg_param_0 & SGM4154x_HIZ_EN);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_5, &chrg_param_1);
    if (ret)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_5 fail\n");
        return ret;
    }
    state->term_en = !!(chrg_param_1 & SGM4154x_TERM_EN);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_a, &chrg_param_2);
    if (ret)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_a fail\n");
        return ret;
    }
    state->vbus_gd = !!(chrg_param_2 & SGM4154x_VBUS_GOOD);

    return 0;
}

#if IS_ENABLED(CONFIG_CHARGER_SGM41542)
static bool  is_vbus_good(struct charger_device *chg_dev)
{

    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (sgm->state.vbus_gd)
        return true;
    else
        return false;

}
#endif

#if 0
static int sgm4154x_set_hiz_en(struct charger_device *chg_dev, bool hiz_en)
{
    u8 reg_val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    dev_notice(sgm->dev, "%s:%d", __func__, hiz_en);
    reg_val = hiz_en ? SGM4154x_HIZ_EN : 0;

    return sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_0,
                                SGM4154x_HIZ_EN, reg_val);
}
#endif
static int sgm4154x_enable_charger(struct sgm4154x_device *sgm)
{
    int ret;

    SGM41513D_ERROR("sgm4154x_enable_charger en \n");
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_1, SGM4154x_CHRG_EN,
                               SGM4154x_CHRG_EN);

    return ret;
}

static int sgm4154x_disable_charger(struct sgm4154x_device *sgm)
{
    int ret;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_1, SGM4154x_CHRG_EN,
                               0);
    return ret;
}

static int sgm4154x_is_charging(struct charger_device *chg_dev, bool *en)
{
    int ret;
    u8 val;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_1, &val);
    if (ret)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_a fail\n");
        return ret;
    }
    *en = (val & SGM4154x_CHRG_EN) ? 1 : 0;
    return ret;
}

static int sgm4154x_charging_switch(struct charger_device *chg_dev, bool enable)
{
    int ret;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (enable)
        ret = sgm4154x_enable_charger(sgm);
    else
        ret = sgm4154x_disable_charger(sgm);
    return ret;
}

static int sgm4154x_set_recharge_volt(struct sgm4154x_device *sgm, int mV)
{
    u8 reg_val;

    reg_val = (mV - SGM4154x_VRECHRG_OFFSET_mV) / SGM4154x_VRECHRG_STEP_mV;

    return sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_4,
                                SGM4154x_VRECHARGE, reg_val);
}

static int sgm4154x_set_wdt_rst(struct sgm4154x_device *sgm, bool is_rst)
{
    u8 val;

    if (is_rst)
        val = SGM4154x_WDT_RST_MASK;
    else
        val = 0;
    return sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_1,
                                SGM4154x_WDT_RST_MASK, val);
}

/**********************************************************
 *
 *   [Internal Function]
 *
 *********************************************************/
static int sgm4154x_dump_register(struct charger_device *chg_dev)
{

    unsigned char i = 0;
    unsigned int ret = 0;
    unsigned char sgm4154x_reg[SGM4154x_REG_NUM + 1] = { 0 };
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    for (i = 0; i < SGM4154x_REG_NUM + 1; i++)
    {
        ret = sgm4154x_read_reg(sgm, i, &sgm4154x_reg[i]);
        if (ret != 0)
        {
            SGM41513D_ERROR("i2c transfor error\n");
            return 1;
        }
        SGM41513D_DEBUG("[0x%x]=0x%x ", i, sgm4154x_reg[i]);
    }

    return 0;
}


/**********************************************************
 *
 *   [Internal Function]
 *
 *********************************************************/
static int sgm4154x_hw_chipid_detect(struct sgm4154x_device *sgm)
{
    int ret = 0;
    u8 val = 0;
    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_b, &val);
    if (ret < 0)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_b fail\n");
        return ret;
    }
    val = val & SGM4154x_PN_MASK;
    SGM41513D_DEBUG("Reg[0x0B]=0x%x\n", val);

    return val;
}

static int sgm4154x_reset_watch_dog_timer(struct charger_device
        *chg_dev)
{
    int ret;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    SGM41513D_DEBUG("charging_reset_watch_dog_timer\n");

    ret = sgm4154x_set_wdt_rst(sgm, 0x1);   /* RST watchdog */

    return ret;
}


static int sgm4154x_get_charging_status(struct charger_device *chg_dev,
                                        bool *is_done)
{
    struct sgm4154x_state state;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);
    sgm4154x_get_state(sgm, &state);

    if (sgm->state.chrg_stat == SGM4154x_TERM_CHRG)
        *is_done = true;
    else
        *is_done = false;

    return 0;
}

static int sgm4154x_set_en_timer(struct sgm4154x_device *sgm)
{
    int ret;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_5,
                               SGM4154x_SAFETY_TIMER_EN, SGM4154x_SAFETY_TIMER_EN);

    return ret;
}

static int sgm4154x_set_disable_timer(struct sgm4154x_device *sgm)
{
    int ret;

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_5,
                               SGM4154x_SAFETY_TIMER_EN, 0);

    return ret;
}

static int sgm4154x_enable_safetytimer(struct charger_device *chg_dev, bool en)
{
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);
    int ret = 0;

    if (en)
        ret = sgm4154x_set_en_timer(sgm);
    else
        ret = sgm4154x_set_disable_timer(sgm);
    return ret;
}

static int sgm4154x_get_is_safetytimer_enable(struct charger_device
        *chg_dev, bool *en)
{
    int ret = 0;
    u8 val = 0;

    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_5, &val);
    if (ret < 0)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_5 fail\n");
        return ret;
    }
    *en = !!(val & SGM4154x_SAFETY_TIMER_EN);
    return 0;
}

#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
static int sgm4154x_en_pe_current_partern(struct charger_device
        *chg_dev, bool is_up)
{
    int ret = 0;

    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_d,
                               SGM4154x_EN_PUMPX, SGM4154x_EN_PUMPX);
    if (ret < 0)
    {
        SGM41513D_ERROR("read SGM4154x_CHRG_CTRL_d fail\n");
        return ret;
    }
    if (is_up)
        ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_d,
                                   SGM4154x_PUMPX_UP, SGM4154x_PUMPX_UP);
    else
        ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_d,
                                   SGM4154x_PUMPX_DN, SGM4154x_PUMPX_DN);
    return ret;
}
#endif

static enum power_supply_property sgm4154x_power_supply_props[] =
{
    POWER_SUPPLY_PROP_MANUFACTURER,
    POWER_SUPPLY_PROP_MODEL_NAME,
    POWER_SUPPLY_PROP_STATUS,
    POWER_SUPPLY_PROP_ONLINE,
    POWER_SUPPLY_PROP_HEALTH,
    POWER_SUPPLY_PROP_VOLTAGE_NOW,
    POWER_SUPPLY_PROP_CURRENT_NOW,
    POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
    POWER_SUPPLY_PROP_CHARGE_TYPE,
    //POWER_SUPPLY_PROP_USB_TYPE,
    //POWER_SUPPLY_PROP_CHARGING_ENABLED,
    POWER_SUPPLY_PROP_PRESENT,
    POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
};

static enum power_supply_property sgm4154x_usb_props[] =
{
    POWER_SUPPLY_PROP_ONLINE,
    POWER_SUPPLY_PROP_USB_TYPE,
/* Fix UAAATT-2799  by lintao.yang begin*/
    //POWER_SUPPLY_PROP_CURRENT_MAX,
    //POWER_SUPPLY_PROP_VOLTAGE_MAX,
/* Fix UAAATT-2799  by lintao.yang end*/
};

static enum power_supply_property sgm4154x_ac_properties[] =
{
    POWER_SUPPLY_PROP_ONLINE,
};

static int sgm4154x_property_is_writeable(struct power_supply *psy,
        enum power_supply_property prop)
{
    switch (prop)
    {
        case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
        case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
        case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
        case POWER_SUPPLY_PROP_PRECHARGE_CURRENT:
        case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
            //case POWER_SUPPLY_PROP_CHARGING_ENABLED:
            return true;
        default:
            return false;
    }
}
static int sgm4154x_charger_set_property(struct power_supply *psy,
        enum power_supply_property prop,
        const union power_supply_propval *val)
{
    struct sgm4154x_device *sgm = power_supply_get_drvdata(psy);
    int ret = -EINVAL;

    if (IS_ERR_OR_NULL(sgm))
    {
        SGM41513D_ERROR("get sgm device failed\n");
        return -ENODEV;
    }

    switch (prop)
    {
        case POWER_SUPPLY_PROP_ONLINE:
            if (val->intval == 2)
            {
                pr_info("attach is %d, start charger detection\n", val->intval);
                schedule_delayed_work(&sgm->charge_detect_delayed_work, msecs_to_jiffies(300));
            }
            else if (val->intval == 0)
            {
                pr_info("attach is %d, vbus not online \n", val->intval);
                cancel_delayed_work(&sgm->charge_detect_delayed_work);
                power_supply_changed(sgm->charger);
            }
            break;
        case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
            ret = sgm4154x_set_input_curr_lim(s_chg_dev_otg, val->intval);
            break;
        /*  case POWER_SUPPLY_PROP_CHARGING_ENABLED:
                sgm4154x_charging_switch(s_chg_dev_otg,val->intval);
                break;
            case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
                ret = sgm4154x_set_input_volt_lim(s_chg_dev_otg, val->intval);
                break;*/
        default:
            return -EINVAL;
    }

    return ret;
}

static int sgm4154x_charger_get_property(struct power_supply *psy,
        enum power_supply_property psp,
        union power_supply_propval *val)
{
    struct sgm4154x_device *sgm = power_supply_get_drvdata(psy);
    struct sgm4154x_state state;
    int ret = 0;
    unsigned int chg_cv = 0;

    mutex_lock(&sgm->lock);
    ret = sgm4154x_get_state(sgm, &state);
    //  state = sgm->state;
    mutex_unlock(&sgm->lock);
    if (ret)
        return ret;

    switch (psp)
    {
        case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
            sgm4154x_get_chrg_volt(s_chg_dev_otg, &chg_cv);
            val->intval = chg_cv;
            break;
        case POWER_SUPPLY_PROP_STATUS:
            if (!state.chrg_type || (state.chrg_type == SGM4154x_OTG_MODE))
                val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
            else if (!state.chrg_stat)
                val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
            else if (state.chrg_stat == SGM4154x_TERM_CHRG)
                val->intval = POWER_SUPPLY_STATUS_FULL;
            else
                val->intval = POWER_SUPPLY_STATUS_CHARGING;
            break;
        case POWER_SUPPLY_PROP_CHARGE_TYPE:
            switch (state.chrg_stat)
            {
                case SGM4154x_PRECHRG:
                    val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
                    break;
                case SGM4154x_FAST_CHRG:
                    val->intval = POWER_SUPPLY_CHARGE_TYPE_FAST;
                    break;
                case SGM4154x_TERM_CHRG:
                    val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
                    break;
                case SGM4154x_NOT_CHRGING:
                    val->intval = POWER_SUPPLY_CHARGE_TYPE_NONE;
                    break;
                default:
                    val->intval = POWER_SUPPLY_CHARGE_TYPE_UNKNOWN;
            }
            break;
        case POWER_SUPPLY_PROP_MANUFACTURER:
            val->strval = SGM4154x_MANUFACTURER;
            break;

        case POWER_SUPPLY_PROP_MODEL_NAME:
            val->strval = SGM4154x_NAME;
            break;

        case POWER_SUPPLY_PROP_ONLINE:
            val->intval = state.online;
            break;
        case POWER_SUPPLY_PROP_USB_TYPE:
            if (state.chrg_type == SGM4154x_USB_SDP)
                val->intval = POWER_SUPPLY_USB_TYPE_SDP;
            else if (state.chrg_type == SGM4154x_USB_CDP)
                val->intval = POWER_SUPPLY_USB_TYPE_CDP;
            else if (state.chrg_type == SGM4154x_USB_DCP)
                val->intval = POWER_SUPPLY_USB_TYPE_DCP;
            else if (state.chrg_type == SGM4154x_UNKNOWN)
                val->intval = POWER_SUPPLY_USB_TYPE_UNKNOWN;
            else
                val->intval = POWER_SUPPLY_USB_TYPE_UNKNOWN;

            break;
        case POWER_SUPPLY_PROP_PRESENT:
            val->intval = state.vbus_gd;
            break;
        case POWER_SUPPLY_PROP_TYPE:
            val->intval = sgm4154x_power_supply_desc.type;
            break;

        case POWER_SUPPLY_PROP_HEALTH:
            if (state.chrg_fault & 0xF8)
                val->intval = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
            else
                val->intval = POWER_SUPPLY_HEALTH_GOOD;

            switch (state.health)
            {
                case SGM4154x_TEMP_HOT:
                    val->intval = POWER_SUPPLY_HEALTH_OVERHEAT;
                    break;
                case SGM4154x_TEMP_WARM:
                    val->intval = POWER_SUPPLY_HEALTH_GOOD;
                    break;
                case SGM4154x_TEMP_COOL:
                    val->intval = POWER_SUPPLY_HEALTH_GOOD;
                    break;
                case SGM4154x_TEMP_COLD:
                    val->intval = POWER_SUPPLY_HEALTH_COLD;
                    break;
            }
            break;

        case POWER_SUPPLY_PROP_VOLTAGE_NOW:
            //val->intval = state.vbus_adc;
            break;

        case POWER_SUPPLY_PROP_CURRENT_NOW:
            //val->intval = state.ibus_adc;
            break;

        /*  case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
                ret = sgm4154x_get_input_volt_lim(sgm);
                if (ret < 0)
                    return ret;

                val->intval = ret;
                break;*/

        case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
            break;
#if 0
        case POWER_SUPPLY_PROP_CHARGING_ENABLED:
            val->intval = !state.hiz_en;
            break;
#endif
        default:
            return -EINVAL;
    }

    return ret;
}

#if 0
static bool sgm4154x_state_changed(struct sgm4154x_device *sgm,
                                   struct sgm4154x_state *new_state)
{
    struct sgm4154x_state old_state;

    mutex_lock(&sgm->lock);
    old_state = sgm->state;
    mutex_unlock(&sgm->lock);

    return (old_state.chrg_type != new_state->chrg_type ||
            old_state.chrg_stat != new_state->chrg_stat     ||
            old_state.online != new_state->online           ||
            old_state.therm_stat != new_state->therm_stat   ||
            old_state.vsys_stat != new_state->vsys_stat     ||
            old_state.chrg_fault != new_state->chrg_fault
           );
}
#endif

static int sgm4154x_usb_get_property(struct power_supply *psy,
                                     enum power_supply_property psp, union power_supply_propval *val)
{
    struct sgm4154x_device *sgm = power_supply_get_drvdata(psy);
    struct sgm4154x_state state;
    enum power_supply_usb_type usb_type;
    int ret = 0;

    mutex_lock(&sgm->lock);
    ret = sgm4154x_get_state(sgm, &state);
    //    state = sgm->state;
    mutex_unlock(&sgm->lock);
    if (ret)
        return ret;

    switch (psp)
    {
        case POWER_SUPPLY_PROP_ONLINE:
            if ((state.chrg_type == SGM4154x_USB_SDP) ||
                    (state.chrg_type == SGM4154x_USB_CDP) ||
                    (state.chrg_type == POWER_SUPPLY_TYPE_USB) ||
                    (state.chrg_type == POWER_SUPPLY_TYPE_USB_CDP))
                val->intval = 1;
            else
                val->intval = 0;
            break;
        /*
                case POWER_SUPPLY_PROP_TYPE:
                    get_charger_type(sgm, NULL, NULL);
                    val->intval = sgm4154x_usb_desc.type;
                    break;
        */
        case POWER_SUPPLY_PROP_USB_TYPE:
            if (state.chrg_type == SGM4154x_USB_SDP)
                usb_type = POWER_SUPPLY_USB_TYPE_SDP;
            else if (state.chrg_type == SGM4154x_USB_CDP)
                usb_type = POWER_SUPPLY_USB_TYPE_CDP;
            else if (state.chrg_type == SGM4154x_USB_DCP)
                usb_type = POWER_SUPPLY_USB_TYPE_DCP;
            else if (state.chrg_type == SGM4154x_UNKNOWN)
                usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
            else
                usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;

            val->intval = usb_type;
            break;
        default:
            return -EINVAL;
    }

    return 0;
}

static int sgm4154x_ac_get_property(struct power_supply *psy,
                                    enum power_supply_property psp, union power_supply_propval *val)
{
    struct sgm4154x_device *sgm = power_supply_get_drvdata(psy);
    struct sgm4154x_state state;
    int ret = 0;

    mutex_lock(&sgm->lock);
    ret = sgm4154x_get_state(sgm, &state);
    //    state = sgm->state;
    mutex_unlock(&sgm->lock);
    if (ret)
        return ret;

    switch (psp)
    {
        case POWER_SUPPLY_PROP_ONLINE:
            val->intval = state.vbus_gd;
            /* Force to 1 in all charger type */
            if (state.chrg_type != POWER_SUPPLY_USB_TYPE_UNKNOWN &&
                    !sgm4154x_is_enabled_vbus(sgm->otg_rdev))//state.chrg_type != SGM4154x_OTG_MODE)
                val->intval = 1;
            /* Reset to 0 if charger type is USB */
            if ((state.chrg_type == SGM4154x_USB_SDP) ||
                    (state.chrg_type == SGM4154x_USB_CDP) ||
                    (state.chrg_type == POWER_SUPPLY_TYPE_USB) ||
                    (state.chrg_type == POWER_SUPPLY_TYPE_USB_CDP))
                val->intval = 0;
            if (sgm4154x_is_enabled_vbus(sgm->otg_rdev))
                val->intval = 0;
            break;
        default:
            return -EINVAL;
    }

    return 0;
}

static void charger_monitor_work_func(struct work_struct *work)
{
    int ret = 0;
    struct sgm4154x_device *sgm = NULL;
    struct delayed_work *charge_monitor_work = NULL;
    //static u8 last_chg_method = 0;
    struct sgm4154x_state state;

    charge_monitor_work = container_of(work, struct delayed_work, work);
    if (charge_monitor_work == NULL)
    {
        SGM41513D_ERROR("Cann't get charge_monitor_work\n");
        return ;
    }
    sgm = container_of(charge_monitor_work, struct sgm4154x_device, charge_monitor_work);
    if (sgm == NULL)
    {
        SGM41513D_ERROR("Cann't get sgm \n");
        return ;
    }

    ret = sgm4154x_get_state(sgm, &state);
    if (ret)
    {
		SGM41513D_ERROR("get state fail return work\n");
        goto OUT;
    }

    mutex_lock(&sgm->lock);
    sgm->state = state;
    mutex_unlock(&sgm->lock);

    if (!sgm->state.vbus_gd)
    {
        SGM41513D_DEBUG("Vbus not present, disable charge\n");
        sgm4154x_disable_charger(sgm);
        goto OUT;
    }
    if (!state.online)
    {
        SGM41513D_ERROR("Vbus not online\n");
        goto OUT;
    }

    if (sgm->state.vbus_gd)
        is_vbus_gd = true;
    else
        is_vbus_gd = false;

OUT:
    schedule_delayed_work(&sgm->charge_monitor_work, 10 * HZ);
}

static void sgm4154x_notify_device_mode(struct sgm4154x_device *sgm, bool enable);

static void charger_detect_work_func(struct work_struct *work)
{
    struct delayed_work *charge_detect_delayed_work = NULL;
    struct sgm4154x_device *sgm = NULL;
    //static int charge_type_old = 0;
    int curr_in_limit = 0;
    struct sgm4154x_state state;
    int ret;

    charge_detect_delayed_work = container_of(work, struct delayed_work, work);
    if (charge_detect_delayed_work == NULL)
    {
        SGM41513D_ERROR("Cann't get charge_detect_delayed_work\n");
        return ;
    }
    sgm = container_of(charge_detect_delayed_work, struct sgm4154x_device, charge_detect_delayed_work);
    if (sgm == NULL)
    {
        SGM41513D_ERROR("Cann't get sgm4154x_device\n");
        return ;
    }

    if (!sgm->charger_wakelock->active)
        __pm_stay_awake(sgm->charger_wakelock);

    ret = sgm4154x_get_state(sgm, &state);
    mutex_lock(&sgm->lock);
    sgm->state = state;
    mutex_unlock(&sgm->lock);

    if (!sgm->state.vbus_gd && (!is_vbus_gd))
    {
        SGM41513D_ERROR("Vbus not present, disable charge\n");
        sgm4154x_disable_charger(sgm);
		sgm4154x_notify_device_mode(sgm, false);
        goto err;
    }
    if (!state.online)
    {
        SGM41513D_ERROR("Vbus not online\n");
	re_detect = 0;
        goto err;
    }
#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
    switch (sgm->state.chrg_type)
    {
        case SGM4154x_USB_SDP:
            SGM41513D_DEBUG("charger type: SDP\n");
            sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_USB;
            curr_in_limit = 500000;
            break;

        case SGM4154x_USB_CDP:
            SGM41513D_DEBUG("charger type: CDP\n");
            sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_USB_CDP;
            curr_in_limit = 1500000;
            break;

        case SGM4154x_USB_DCP:
            SGM41513D_DEBUG("charger type: DCP\n");
            sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_USB_DCP;
            curr_in_limit = 2500000;
            break;

        case SGM4154x_UNKNOWN:
            SGM41513D_DEBUG("charger type: UNKNOWN\n");
            sgm4154x_power_supply_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
            curr_in_limit = 500000;
            break;

        default:
            SGM41513D_DEBUG("charger type: default\n");
            //curr_in_limit = 500000;
            //break;
            return;
    }
	if (sgm->state.chrg_type == SGM4154x_USB_SDP || sgm->state.chrg_type == SGM4154x_USB_CDP){
		sgm4154x_notify_device_mode(sgm, true);
	}

	    if (state.detect_done&&(re_detect==0))
	    {
        re_detect = 1;
        sgm4154x_dump_register(sgm->chg_dev);
        SGM41513D_INFO("detect agin state.detect_done =%d re_detect=%d\n",state.detect_done,re_detect);
        msleep(200);
        sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_7,
                               SGM4154x_RE_DETECT, SGM4154x_RE_DETECT);

        sgm4154x_dump_register(sgm->chg_dev);
        schedule_delayed_work(&sgm->charge_detect_delayed_work, 0);
	    }

    //set charge parameters
    //SGM41513D_DEBUG("Update: curr_in_limit = %d\n", curr_in_limit);
    //    sgm4154x_set_input_curr_lim(sgm->chg_dev, curr_in_limit);

#endif

    sgm4154x_dump_register(sgm->chg_dev);
err:
    //release wakelock
    power_supply_changed(sgm->charger);
    power_supply_changed(sgm->ac);
    power_supply_changed(sgm->usb);
    SGM41513D_DEBUG("Relax wakelock\n");
    __pm_relax(sgm->charger_wakelock);
    return;
}

static irqreturn_t sgm4154x_irq_handler_thread(int irq, void *private)
{
    struct sgm4154x_device *sgm = private;

    //lock wakelock
    schedule_delayed_work(&sgm->charge_detect_delayed_work, 100);
    //power_supply_changed(sgm->charger);

    return IRQ_HANDLED;
}

static void sgm4154x_external_power_changed(struct power_supply *psy)
{
    struct sgm4154x_device *sgm = power_supply_get_drvdata(psy);

    if (sgm4154x_is_enabled_vbus(sgm->otg_rdev))
    {
        SGM41513D_ERROR("otg mode\n");
        return;
    }
    if (!sgm->state.vbus_gd)
    {
        SGM41513D_ERROR("no vbus\n");
        return;
    }

    cancel_delayed_work_sync(&sgm->charge_detect_delayed_work);
    schedule_delayed_work(&sgm->charge_detect_delayed_work, 0);
}

static char *sgm4154x_charger_supplied_to[] =
{
    "battery",
    "tn-master-charger",
};

static struct power_supply_desc sgm4154x_power_supply_desc =
{
    .name = "tn_charger_type",
    //.type = POWER_SUPPLY_TYPE_BATTERY,
    .type = POWER_SUPPLY_TYPE_USB,
    .usb_types = sgm4154x_usb_type,
    .num_usb_types = ARRAY_SIZE(sgm4154x_usb_type),
    .properties = sgm4154x_power_supply_props,
    .num_properties = ARRAY_SIZE(sgm4154x_power_supply_props),
    .get_property = sgm4154x_charger_get_property,
    .set_property = sgm4154x_charger_set_property,
    .property_is_writeable = sgm4154x_property_is_writeable,
};

static struct power_supply_desc sgm4154x_usb_desc =
{
    .name = "usb",
    .type = POWER_SUPPLY_TYPE_USB,
    .usb_types = sgm4154x_usb_type,
    .num_usb_types = ARRAY_SIZE(sgm4154x_usb_type),
    /*
        .set_property = sgm4154x_usb_set_property,
    */
    .get_property = sgm4154x_usb_get_property,
    .properties = sgm4154x_usb_props,
    .num_properties = ARRAY_SIZE(sgm4154x_usb_props),
    .external_power_changed = sgm4154x_external_power_changed,
    /*
        .property_is_writeable = sgm4154x_usb_property_is_writeable,
    */
};

static struct power_supply_desc sgm4154x_ac_desc =
{
    .name = "ac",
    .type = POWER_SUPPLY_TYPE_MAINS,
    .properties = sgm4154x_ac_properties,
    .num_properties = ARRAY_SIZE(sgm4154x_ac_properties),
    .get_property = sgm4154x_ac_get_property,
};

static int sgm4154x_power_supply_init(struct sgm4154x_device *sgm,
                                      struct device *dev)
{
    struct power_supply_config psy_cfg = { .drv_data = sgm,
               .of_node = dev->of_node,
    };

    psy_cfg.supplied_to = sgm4154x_charger_supplied_to;
    psy_cfg.num_supplicants = ARRAY_SIZE(sgm4154x_charger_supplied_to);

    sgm->charger = devm_power_supply_register(sgm->dev,
                   &sgm4154x_power_supply_desc,
                   &psy_cfg);
    if (IS_ERR(sgm->charger))
        return -EINVAL;

    sgm->usb = devm_power_supply_register(sgm->dev,
                                          &sgm4154x_usb_desc,
                                          &psy_cfg);
    if (IS_ERR(sgm->usb))
        return -EINVAL;

    sgm->ac = devm_power_supply_register(sgm->dev,
                                         &sgm4154x_ac_desc,
                                         &psy_cfg);

    if (IS_ERR(sgm->ac))
        return -EINVAL;

    return 0;
}

static int sgm4154x_hw_init(struct sgm4154x_device *sgm)
{
    int ret = 0;
    struct power_supply_battery_info bat_info = { };

    bat_info.constant_charge_current_max_ua =
        SGM4154x_ICHRG_I_DEF_uA;

    bat_info.constant_charge_voltage_max_uv =
        SGM4154x_VREG_V_DEF_uV;

    bat_info.precharge_current_ua =
        SGM4154x_PRECHRG_I_DEF_uA;

    bat_info.charge_term_current_ua =
        SGM4154x_TERMCHRG_I_DEF_uA;

    sgm->init_data.max_ichg =
        SGM4154x_ICHRG_I_MAX_uA;

    sgm->init_data.max_vreg =
        SGM4154x_VREG_V_MAX_uV;

    sgm4154x_set_watchdog_timer(sgm, 0);

    ret = sgm4154x_set_ichrg_curr(s_chg_dev_otg,
                                  bat_info.constant_charge_current_max_ua);
    if (ret)
        goto err_out;

    ret = sgm4154x_set_prechrg_curr(sgm, bat_info.precharge_current_ua);
    if (ret)
        goto err_out;

    ret = sgm4154x_set_chrg_volt(s_chg_dev_otg,
                                 bat_info.constant_charge_voltage_max_uv);
    if (ret)
        goto err_out;

    ret = sgm4154x_en_term(sgm);
    if (ret)
        goto err_out;

    ret = sgm4154x_set_term_curr(s_chg_dev_otg, bat_info.charge_term_current_ua);
    if (ret)
        goto err_out;

    /*ret = sgm4154x_set_input_volt_lim(sgm, sgm->init_data.vlim);
    if (ret)
        goto err_out;*/

    ret = sgm4154x_set_input_curr_lim(s_chg_dev_otg, sgm->init_data.ilim);
    if (ret)
        goto err_out;

    ret = sgm4154x_set_vac_ovp(sgm);//6.5V
    if (ret)
        goto err_out;

    ret = sgm4154x_set_recharge_volt(sgm, 100);//100~200mv
    if (ret)
        goto err_out;

    SGM41513D_INFO("ichrg_curr:%d prechrg_curr:%d chrg_vol:%d"
               " term_curr:%d input_curr_lim:%d",
               bat_info.constant_charge_current_max_ua,
               bat_info.precharge_current_ua,
               bat_info.constant_charge_voltage_max_uv,
               bat_info.charge_term_current_ua,
               sgm->init_data.ilim);

    return 0;

err_out:
    return ret;

}

static int sgm4154x_parse_dt(struct sgm4154x_device *sgm)
{
    int ret;
    int irq_gpio = 0, irqn = 0;
    int chg_en_gpio = 0;

    ret = device_property_read_u32(sgm->dev,
                                   "input-voltage-limit-microvolt",
                                   &sgm->init_data.vlim);
    if (ret)
        sgm->init_data.vlim = SGM4154x_VINDPM_DEF_uV;

    if (sgm->init_data.vlim > SGM4154x_VINDPM_V_MAX_uV ||
            sgm->init_data.vlim < SGM4154x_VINDPM_V_MIN_uV)
        return -EINVAL;

    ret = device_property_read_u32(sgm->dev,
                                   "input-current-limit-microamp",
                                   &sgm->init_data.ilim);
    if (ret)
        sgm->init_data.ilim = SGM4154x_IINDPM_DEF_uA;

    if (sgm->init_data.ilim > SGM4154x_IINDPM_I_MAX_uA ||
            sgm->init_data.ilim < SGM4154x_IINDPM_I_MIN_uA)
        return -EINVAL;

    irq_gpio = of_get_named_gpio(sgm->dev->of_node, "irq-gpio", 0);
    if (!gpio_is_valid(irq_gpio))
    {
        SGM41513D_ERROR("%d gpio get failed\n", irq_gpio);
        return -EINVAL;
    }
    ret = gpio_request(irq_gpio, "sgm4154x irq pin");
    if (ret)
    {
        SGM41513D_ERROR("%d gpio request failed\n", irq_gpio);
        return ret;
    }
    gpio_direction_input(irq_gpio);
    irqn = gpio_to_irq(irq_gpio);
    if (irqn < 0)
    {
        SGM41513D_ERROR("%d gpio_to_irq failed\n", irqn);
        return irqn;
    }
    sgm->client->irq = irqn;

    chg_en_gpio = of_get_named_gpio(sgm->dev->of_node, "chg-en-gpio", 0);
    if (!gpio_is_valid(chg_en_gpio))
    {
        SGM41513D_ERROR("%d gpio get failed\n", chg_en_gpio);
        return -EINVAL;
    }
    ret = gpio_request(chg_en_gpio, "sgm chg en pin");
    if (ret)
    {
        SGM41513D_ERROR("%d gpio request failed\n", chg_en_gpio);
        return ret;
    }
    gpio_direction_output(chg_en_gpio, 0); //default enable charge
    return 0;
}

static int sgm4154x_enable_vbus(struct regulator_dev *rdev)
{
    int ret = 0;
    struct sgm4154x_device *sgm = charger_get_data(s_chg_dev_otg);
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_1, SGM4154x_OTG_EN,
                               SGM4154x_OTG_EN);
    return ret;
}

static int sgm4154x_disable_vbus(struct regulator_dev *rdev)
{
    int ret = 0;
    struct sgm4154x_device *sgm = charger_get_data(s_chg_dev_otg);

    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_1, SGM4154x_OTG_EN,
                               0);

    return ret;
}

static int sgm4154x_is_enabled_vbus(struct regulator_dev *rdev)
{
    u8 temp = 0;
    int ret = 0;
    struct sgm4154x_device *sgm = charger_get_data(s_chg_dev_otg);

    ret = sgm4154x_read_reg(sgm, SGM4154x_CHRG_CTRL_1, &temp);
    return (temp & SGM4154x_OTG_EN) ? 1 : 0;
}

static int sgm4154x_do_event(struct charger_device *chg_dev, u32 event, u32 args)
{
    struct sgm4154x_device *sgm = dev_get_drvdata(&chg_dev->dev);

    SGM41513D_DEBUG(" event:%d\n", event);

    switch (event) {
    case EVENT_FULL:
    case EVENT_RECHARGE:
    case EVENT_DISCHARGE:
        power_supply_changed(sgm->charger);
        break;
    default:
        break;
    }
    return 0;
}

static int sgm4154x_enable_otg(struct charger_device *chg_dev, bool en)
{
    int ret = 0;

    SGM41513D_INFO(" en = %d\n", en);
    if (en)
    {
        ret = sgm4154x_enable_vbus(NULL);
    }
    else
    {
        ret = sgm4154x_disable_vbus(NULL);
    }
    return ret;
}

#if 0
static int sgm4154x_set_boost_voltage_limit(struct charger_device
        *chg_dev, u32 uV)
{
    int ret = 0;
    char reg_val = -1;
    int i = 0;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    while (i < 4)
    {
        if (uV == BOOST_VOLT_LIMIT[i])
        {
            reg_val = i;
            break;
        }
        i++;
    }
    if (reg_val < 0)
        return reg_val;
    reg_val = reg_val << 4;
    ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_6,
                               SGM4154x_BOOSTV, reg_val);

    return ret;
}
#endif

static int sgm4154x_set_boost_current_limit(struct charger_device *chg_dev, u32 uA)
{
    int ret = 0;
    struct sgm4154x_device *sgm = charger_get_data(chg_dev);

    if (uA == BOOST_CURRENT_LIMIT[0])
    {
        ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_2, SGM4154x_BOOST_LIM,
                                   0);
    }

    else if (uA == BOOST_CURRENT_LIMIT[1])
    {
        ret = sgm4154x_update_bits(sgm, SGM4154x_CHRG_CTRL_2, SGM4154x_BOOST_LIM,
                                   BIT(7));
    }
    return ret;
}

static ssize_t sgm4154x_show_log_level(struct device *dev,
        struct device_attribute *attr,
        char *buf)
{

    return scnprintf(buf, PAGE_SIZE, "%d\n", debug_log_level);
}

static ssize_t sgm4154x_store_log_level(struct device *dev,
        struct device_attribute *attr,
        const char *buf,
        size_t count)
{
    int val;

    if (buf == NULL || kstrtoint(buf, 10, &val))
    {
        return -ENXIO;
    }

	SGM41513D_DEBUG("debug_log_level = %d\n", val);

    if (val == 1)
        debug_log_level = 1;
    else if (val == 2)
        debug_log_level = 2;
    else if (val == 3)
        debug_log_level = 3;
    else
        debug_log_level = 2;

    return count;
}

static DEVICE_ATTR(sgm4154x_log_level, 0664, sgm4154x_show_log_level,
                   sgm4154x_store_log_level);

static struct attribute *sgm4154x_attributes[] =
{
    &dev_attr_sgm4154x_log_level.attr,
    NULL,
};

static const struct attribute_group sgm4154x_attr_group =
{
    .attrs = sgm4154x_attributes,
};

static struct regulator_ops sgm4154x_vbus_ops =
{
    .enable = NULL,
    .disable = NULL,
    .is_enabled = sgm4154x_is_enabled_vbus,
};

static const struct regulator_desc sgm4154x_otg_rdesc =
{
    .of_match = "usb-otg-vbus",
    .name = "usb-otg-vbus",
    .ops = &sgm4154x_vbus_ops,
    .owner = THIS_MODULE,
    .type = REGULATOR_VOLTAGE,
    .fixed_uV = 5000000,
    .n_voltages = 1,
};

static int sgm4154x_vbus_regulator_register(struct sgm4154x_device *sgm)
{
    struct regulator_config config = {};
    int ret = 0;
    /* otg regulator */
    config.dev = sgm->dev;
    config.driver_data = sgm;
    sgm->otg_rdev = devm_regulator_register(sgm->dev,
                                            &sgm4154x_otg_rdesc, &config);
    sgm->otg_rdev->constraints->valid_ops_mask |= REGULATOR_CHANGE_STATUS;
    if (IS_ERR(sgm->otg_rdev))
    {
        ret = PTR_ERR(sgm->otg_rdev);
        SGM41513D_ERROR(": register otg regulator failed (%d)\n", ret);
    }
    return ret;
}

static struct charger_ops sgm4154x_chg_ops =
{

    .dump_registers = sgm4154x_dump_register,
    /* cable plug in/out */
    //.plug_in = mt6375_plug_in,
    //.plug_out = mt6375_plug_out,
    /* enable */
    .enable = sgm4154x_charging_switch,
    .is_enabled = sgm4154x_is_charging,
    /* charging current */
    .set_charging_current = sgm4154x_set_ichrg_curr,
    .get_charging_current = sgm4154x_get_ichg_curr,
    .get_min_charging_current = sgm4154x_get_minichg_curr,
    /* charging voltage */
    .set_constant_voltage = sgm4154x_set_chrg_volt,
    .get_constant_voltage = sgm4154x_get_chrg_volt,
    /* input current limit */
    .set_input_current = sgm4154x_set_input_curr_lim,
    .get_input_current = sgm4154x_get_input_curr_lim,
    .get_min_input_current = sgm4154x_get_input_mincurr_lim,
    /* MIVR */
    .set_mivr = sgm4154x_set_input_volt_lim,
    .get_mivr = sgm4154x_get_input_volt_lim,
    //   .get_mivr_state = sgm4154x_get_input_minvolt_lim,
    /* ADC */
    //.get_adc = mt6375_get_adc,
    //.get_vbus_adc = mt6375_get_vbus,
    //.get_ibus_adc = mt6375_get_ibus,
    //.get_ibat_adc = mt6375_get_ibat,
    //.get_tchg_adc = mt6375_get_tchg,
    //.get_zcv = mt6375_get_zcv,
    /* charing termination */
    .set_eoc_current = sgm4154x_set_term_curr,
    //.enable_termination = sgm4154x_en_term,
    //.reset_eoc_state = mt6375_reset_eoc_state,
    //.safety_check = mt6375_sw_check_eoc,
    .is_charging_done = sgm4154x_get_charging_status,
#if IS_ENABLED(CONFIG_CHARGER_SGM41542)
    .get_vbus_gd = is_vbus_good,
#endif
    /* power path */
    //.enable_powerpath = mt6375_enable_buck,
    //.is_powerpath_enabled = mt6375_is_buck_enabled,
    /* timer */
    .enable_safety_timer = sgm4154x_enable_safetytimer,
    .is_safety_timer_enabled = sgm4154x_get_is_safetytimer_enable,
    .kick_wdt = sgm4154x_reset_watch_dog_timer,
    /* AICL */
    //.run_aicl = mt6375_run_aicc,
    /* PE+/PE+20 */
#if (defined(__SGM41542_CHIP_ID__)|| defined(__SGM41516D_CHIP_ID__)|| defined(__SGM41543D_CHIP_ID__) || defined(__SGM41513D_CHIP_ID__) || defined(__SGM41515D_CHIP_ID__) || defined(__SGM41515_CHIP_ID__))
    .send_ta_current_pattern = sgm4154x_en_pe_current_partern,
#else
    .send_ta_current_pattern = NULL,
#endif
    //.set_pe20_efficiency_table = mt6375_set_pe20_efficiency_table,
    //.send_ta20_current_pattern = mt6375_set_pe20_current_pattern,
    //.reset_ta = mt6375_reset_pe_ta,
    //.enable_cable_drop_comp = mt6

    /* Event */
    .event = sgm4154x_do_event,

    /* OTG */
    .enable_otg = sgm4154x_enable_otg,
    .set_boost_current_limit = sgm4154x_set_boost_current_limit,
};


#include <linux/extcon-provider.h>
static const unsigned int sgm_extcon_cable[] = {
	EXTCON_USB,
	EXTCON_NONE,
};

static void sgm4154x_notify_extcon_props(struct sgm4154x_device *sgm, int id)
{
	union extcon_property_value val;
	if (!sgm->use_extcon)
		return;

	val.intval = false;
	extcon_set_property(sgm->extcon, id,
			EXTCON_PROP_USB_SS, val);
}

static void sgm4154x_notify_device_mode(struct sgm4154x_device *sgm, bool enable)
{
	if (!sgm->use_extcon)
		return;
	SGM41513D_INFO("%s usb device mode\n", enable ? "enable":"disable");
	if (enable)
		sgm4154x_notify_extcon_props(sgm, EXTCON_USB);

	extcon_set_state_sync(sgm->extcon, EXTCON_USB, enable);
}

int sgm4154x_extcon_init(struct sgm4154x_device *sgm)
{
	int rc;

	if (!sgm->use_extcon)
		return 0;
	/* extcon registration */
	sgm->extcon = devm_extcon_dev_allocate(sgm->dev, sgm_extcon_cable);
	if (IS_ERR(sgm->extcon)) {
		rc = PTR_ERR(sgm->extcon);
		SGM41513D_ERROR("failed to allocate extcon device rc=%d\n",
				rc);
		return rc;
	}

	rc = devm_extcon_dev_register(sgm->dev, sgm->extcon);
	if (rc < 0) {
		SGM41513D_ERROR("failed to register extcon device rc=%d\n",
				rc);
		return rc;
	}

	/* Support reporting speed via properties */
	rc |= extcon_set_property_capability(sgm->extcon,
			EXTCON_USB, EXTCON_PROP_USB_SS);
	if (rc < 0)
		SGM41513D_ERROR("failed to configure extcon capabilities\n");

	return rc;
}

static int sgm4154x_driver_probe(struct i2c_client *client,
                                 const struct i2c_device_id *id)
{
    int ret = 0;
    struct device *dev = &client->dev;
    struct sgm4154x_device *sgm;

    char *name = NULL;

    unsigned short target_addr = 0x1a;

    client->addr = target_addr;

    sgm = devm_kzalloc(dev, sizeof(*sgm), GFP_KERNEL);
    if (!sgm)
        return -ENOMEM;

    sgm->client = client;
    sgm->dev = dev;

    mutex_init(&sgm->lock);
    mutex_init(&sgm->i2c_rw_lock);

    i2c_set_clientdata(client, sgm);

    SGM41513D_ERROR("sgm41513d probe.\n");
    ret = sgm4154x_hw_chipid_detect(sgm);
    if (ret != SGM4154x_PN_ID)
    {
        SGM41513D_ERROR("device not found !!!\n");
        goto err_detect_dev;
    }
    else
    {
        SGM41513D_ERROR("device found ok !!!\n");
    }


    ret = sgm4154x_parse_dt(sgm);
    if (ret)
        return ret;

    name = devm_kasprintf(sgm->dev, GFP_KERNEL, "%s", "sgm4154x suspend wakelock");
    sgm->charger_wakelock = wakeup_source_register(NULL, name);

    /* Register charger device */
    sgm->chg_dev = charger_device_register("primary_chg",
                                           &client->dev, sgm,
                                           &sgm4154x_chg_ops,
                                           &sgm4154x_chg_props);
    if (IS_ERR_OR_NULL(sgm->chg_dev))
    {
        SGM41513D_ERROR("register charger device  failed\n");
        ret = PTR_ERR(sgm->chg_dev);
        return ret;
    }

    /* otg regulator */
    s_chg_dev_otg = sgm->chg_dev;

    INIT_DELAYED_WORK(&sgm->charge_detect_delayed_work, charger_detect_work_func);
    INIT_DELAYED_WORK(&sgm->charge_monitor_work, charger_monitor_work_func);
    if (client->irq)
    {
        ret = devm_request_threaded_irq(dev, client->irq, NULL,
                                        sgm4154x_irq_handler_thread,
                                        IRQF_TRIGGER_FALLING |
                                        IRQF_ONESHOT,
                                        dev_name(&client->dev), sgm);
        if (ret)
            return ret;
        enable_irq_wake(client->irq);
    }

    ret = sgm4154x_power_supply_init(sgm, dev);
    if (ret)
    {
        SGM41513D_ERROR("Failed to register power supply\n");
        return ret;
    }

    ret = sgm4154x_hw_init(sgm);
    if (ret)
    {
        SGM41513D_ERROR("Cannot initialize the chip.\n");
        return ret;
    }

    //OTG setting
    //sgm4154x_set_otg_voltage(s_chg_dev_otg, 5000000); //5V
    //sgm4154x_set_otg_current(s_chg_dev_otg, 1200000); //1.2A
    ret = sgm4154x_vbus_regulator_register(sgm);

    ret = sysfs_create_group(&sgm->dev->kobj, &sgm4154x_attr_group);
    if (ret < 0)
        SGM41513D_ERROR("failed to register sysfs. err: %d\n", ret);

    schedule_delayed_work(&sgm->charge_monitor_work, 100);

	sgm->use_extcon = true;
	ret = sgm4154x_extcon_init(sgm);
	if (ret) {
		SGM41513D_ERROR("Cannot init extcon.\n");
    	return ret;
	}

    SGM41513D_ERROR("sgm41515d probe successfully.\n");
    return ret;

err_detect_dev:
	SGM41513D_ERROR("sgm41515d prob failed\n");
	devm_kfree(&client->dev, sgm);

	return -ENODEV;

}

static int sgm4154x_charger_remove(struct i2c_client *client)
{
    struct sgm4154x_device *sgm = i2c_get_clientdata(client);

    cancel_delayed_work_sync(&sgm->charge_monitor_work);

    regulator_unregister(sgm->otg_rdev);


    power_supply_unregister(sgm->charger);
    sysfs_remove_group(&sgm->dev->kobj, &sgm4154x_attr_group);

    mutex_destroy(&sgm->lock);
    mutex_destroy(&sgm->i2c_rw_lock);

    return 0;
}

static void sgm4154x_charger_shutdown(struct i2c_client *client)
{
    int ret = 0;

    struct sgm4154x_device *sgm = i2c_get_clientdata(client);
    ret = sgm4154x_disable_charger(sgm);
    if (ret)
    {
        SGM41513D_ERROR("Failed to disable charger, ret = %d\n", ret);
    }
    SGM41513D_INFO("sgm4154x_charger_shutdown\n");
}

static const struct i2c_device_id sgm4154x_i2c_ids[] =
{
    { "sgm41541", 0 },
    { "sgm41542", 1 },
    { "sgm41543", 2 },
    { "sgm41543D", 3 },
    { "sgm41513", 4 },
    { "sgm41513A", 5 },
    { "sgm41513D", 6 },
    { "sgm41515", 7 },
    { "sgm41515D", 8 },
    { "sgm41516", 9 },
    { "sgm41516D", 10 },
    {},
};
MODULE_DEVICE_TABLE(i2c, sgm4154x_i2c_ids);

static const struct of_device_id sgm4154x_of_match[] =
{
    { .compatible = "sgm,sgm41541", },
    { .compatible = "sgm,sgm41542", },
    { .compatible = "sgm,sgm41543", },
    { .compatible = "sgm,sgm41543D", },
    { .compatible = "sgm,sgm41513", },
    { .compatible = "sgm,sgm41513A", },
    { .compatible = "sgm,sgm41513D", },
    { .compatible = "sgm,sgm41515", },
    { .compatible = "sgm,sgm41515D", },
    { .compatible = "sgm,sgm41516", },
    { .compatible = "sgm,sgm41516D", },
    { },
};
MODULE_DEVICE_TABLE(of, sgm4154x_of_match);


static struct i2c_driver sgm4154x_driver =
{
    .driver = {
        .name = "sgm4154x-charger",
        .of_match_table = sgm4154x_of_match,
    },
    .probe = sgm4154x_driver_probe,
    .remove = sgm4154x_charger_remove,
    .shutdown = sgm4154x_charger_shutdown,
    .id_table = sgm4154x_i2c_ids,
};

static int __init sgm4154x_init(void)
{
	SGM41513D_ERROR("sgm41515 \n");

	i2c_add_driver(&sgm4154x_driver);

	return 0;
}

static void __exit sgm4154x_exit(void)
{
	i2c_del_driver(&sgm4154x_driver);
}

module_init(sgm4154x_init);
module_exit(sgm4154x_exit);
//module_i2c_driver(sgm4154x_driver);

MODULE_AUTHOR(" qhq <Allen_qin@sg-micro.com>");
MODULE_DESCRIPTION("sgm4154x charger driver");
MODULE_LICENSE("GPL v2");
MODULE_SOFTDEP("pre: sc8960x_charger");
