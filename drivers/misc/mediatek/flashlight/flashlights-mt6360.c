// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": %s: " fmt, __func__

#include <linux/types.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>
#include <linux/workqueue.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/list.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/thermal.h>
#include <linux/power_supply.h>

#include "richtek/rt-flashlight.h"
#include "v1/mtk_charger.h"

#include "flashlight-core.h"
#include "flashlight-dt.h"
#ifdef OPLUS_FEATURE_CAMERA_COMMON
#include "oplus/flashlight_custom.h"
#include <soc/oplus/system/oplus_project.h>
#endif
/* device tree should be defined in flashlight-dt.h */
#ifndef MT6360_DTNAME
#define MT6360_DTNAME "mediatek,flashlights_mt6360"
#endif

#define MT6360_NAME "flashlights-mt6360"

/* define channel, level */
#define MT6360_CHANNEL_NUM 2
#define MT6360_CHANNEL_CH1 0
#define MT6360_CHANNEL_CH2 1
#define MT6360_CHANNEL_ALL 2
#define MT6360_ALL_SINKS (BIT(MT6360_CHANNEL_CH1) | BIT(MT6360_CHANNEL_CH2))

#define MT6360_NONE (-1)
#define MT6360_DISABLE 0
#define MT6360_ENABLE 1
#define MT6360_ENABLE_TORCH 1
#define MT6360_ENABLE_FLASH 2

#define MT6360_LEVEL_NUM 32
#define MT6360_LEVEL_TORCH 16
#define MT6360_LEVEL_NUM_20291      (12)
#define MT6360_LEVEL_TORCH_20291    (6)
#define MT6360_LEVEL_FLASH MT6360_LEVEL_NUM
#define MT6360_WDT_TIMEOUT 1248 /* ms */
#define MT6360_HW_TIMEOUT 400 /* ms */

/* Smart torch: dark-room soft-start, smooth 31-step ramp, and gentle thermal control. */
#define MT6360_SOFT_START_LUX_THR     5     /* < 5 lux starts gently */
#define MT6360_SOFT_START_MAX_AGE_MS  10000 /* ignore stale ALS samples */
#define MT6360_SOFT_START_RAW         5     /* 87.5 mA (middle of 75..100 mA) */
#define MT6360_SOFT_START_ABSORB_MS   350   /* absorb SystemUI auto-restore */
#define MT6360_RAMP_TOTAL_MS          200   /* ~150..250 ms ramp-up */
#define MT6360_THERMAL_POLL_MS        2000
#define MT6360_THERMAL_STEP_MS        80
#define MT6360_THERMAL_HIGH_MC        50000 /* 50 C: gentle step-down */
#define MT6360_THERMAL_HOLD_MC        48000 /* 48 C: stop climbing */
#define MT6360_THERMAL_RECOVER_MC     45000 /* 45 C: gentle recovery */
#define MT6360_THERMAL_FLOOR_RAW      16    /* 225 mA (middle of 200..250 mA) */
#define MT6360_RAMP_MAX_RETRIES       3

#if IS_REACHABLE(CONFIG_MTK_SENSOR_SUPPORT)
extern bool hf_manager_get_last_lux(int *lux, u64 max_age_ms);
#else
static inline bool hf_manager_get_last_lux(int *lux, u64 max_age_ms)
{
	return false;
}
#endif

#if IS_BUILTIN(CONFIG_MTK_SENSOR_SUPPORT) && !defined(MODULE)
extern bool hf_manager_get_last_rear_lux(int *lux, u64 max_age_ms);
extern void hf_manager_set_rear_als_blinded(bool blinded);
#else
static inline bool hf_manager_get_last_rear_lux(int *lux, u64 max_age_ms)
{
	return false;
}
static inline void hf_manager_set_rear_als_blinded(bool blinded)
{
}
#endif

/* define mutex, work queue and timer */
static DEFINE_MUTEX(mt6360_mutex);
static struct work_struct mt6360_work_ch1;
static struct work_struct mt6360_work_ch2;
static struct delayed_work mt6360_ramp_work;
static struct delayed_work mt6360_thermal_work;
static struct delayed_work mt6360_off_work;
static struct thermal_zone_device *mt6360_thermal_tz;
static struct hrtimer mt6360_timer_ch1;
static struct hrtimer mt6360_timer_ch2;
static unsigned int mt6360_timeout_ms[MT6360_CHANNEL_NUM];
static bool mt6360_timer_armed[MT6360_CHANNEL_NUM];
/* define usage count */
static int use_count;
static int fd_use_count;

/* Smart torch session state (protected by mt6360_mutex). */
/* Copyright (C) 2026 gimgiwer */
static bool smart_torch;
static bool mt6360_work_inited;
static unsigned int mt6360_camera_channels;
static int mt6360_last_raw_ch1;
static int mt6360_camera_raw = -1;
static int mt6360_camera_level = -1;
static bool mt6360_torch_active;
static unsigned int mt6360_disable_pending;
static int mt6360_active_mode[MT6360_CHANNEL_NUM];
static bool mt6360_soft_start_active;
static bool mt6360_soft_start_absorbed;
static int mt6360_cur_raw;
static int mt6360_target_raw;
static int mt6360_thermal_cap_raw;
static int mt6360_pt_cap_raw = 30;
static unsigned long mt6360_ramp_step_jiffies;
static u8 mt6360_ramp_retries;
static u64 mt6360_enable_ns;
static u32 mt6360_session_gen;

/* define RTK flashlight device */
static struct flashlight_device *flashlight_dev_ch1;
static struct flashlight_device *flashlight_dev_ch2;
#define RT_FLED_DEVICE_CH1  "mt-flash-led1"
#define RT_FLED_DEVICE_CH2  "mt-flash-led2"

/* define charger consumer */
static struct charger_consumer *flashlight_charger_consumer;
#define CHARGER_SUPPLY_NAME "charger_port1"

/* is decrease voltage */
static int is_decrease_voltage;

/* platform data */
struct mt6360_platform_data {
	int channel_num;
	struct flashlight_device_id *dev_id;
};

#if defined(CONFIG_MACH_MT6779)
/******************************************************************************
 * Charger power supply class
 *****************************************************************************/
static int mt6360_high_voltage_supply(int enable)
{
	union power_supply_propval prop;
	static struct power_supply *chg_psy;
	int ret;
	if (chg_psy == NULL)
		chg_psy = power_supply_get_by_name("mtk-master-charger");
	if (chg_psy == NULL || IS_ERR(chg_psy)) {
		pr_notice("%s Couldn't get chg_psy\n", __func__);
		ret = -1;
	} else {
		prop.intval = enable;
		ret = power_supply_set_property(chg_psy,
			 POWER_SUPPLY_PROP_VOLTAGE_MAX, &prop);
		pr_notice("%s enable_hv:%d\n", __func__, prop.intval);
		power_supply_changed(chg_psy);
	}
	return ret;
}
#else
/* define charger consumer */
static struct charger_consumer *flashlight_charger_consumer;
#define CHARGER_SUPPLY_NAME "charger_port1"
#endif

static const int mt6360_current_19357[MT6360_LEVEL_NUM] = {
	75, 125, 175, 225, 300, 350, 400, 550, 700, 850, 1000, 1100
};

static const int mt6360_current_19537[MT6360_LEVEL_NUM] = {
	50, 63, 75, 100, 150, 200, 400, 550, 700, 850, 1000, 1100
};

static const int mt6360_current_20291[MT6360_LEVEL_NUM] = {
	50, 63, 75, 100, 150, 200, 400, 550, 700, 850, 1000, 1150
};

static const int mt6360_current_19551[MT6360_LEVEL_NUM] = {
	150, 300, 450, 600, 800, 900, 1000, 1050, 1100, 1150, 1200, 1300
};

static const int mt6360_current_22693[MT6360_LEVEL_NUM] = {
	  25,   50,  75, 100, 125, 150, 175,  200,  225,  250,
	 275,  300, 325, 350, 375, 400, 450,  500,  550,  600,
	 650,  700, 750, 800, 850, 900, 950, 1000, 1050, 1100,
	1150, 1200
};
/* 25+12.5*n*/
static const unsigned char mt6360_torch_level_19301[MT6360_LEVEL_TORCH] = {
	0x02, 0x03, 0x04, 0x06, 0x0A, 0x0E
};

/* 25+12.5*n*/
static const unsigned char mt6360_torch_level_19551[MT6360_LEVEL_TORCH] = {
	0x03, 0x03, 0x03, 0x03, 0x03, 0x03
};

static const unsigned char mt6360_torch_level_19357[MT6360_LEVEL_TORCH] = {
	0x07, 0x07, 0x07, 0x07, 0x07, 0x07
};

static const unsigned char mt6360_torch_level_19537[MT6360_LEVEL_TORCH] = {
	0x02, 0x03, 0x04, 0x06, 0x0A, 0x0E
};

static const unsigned char mt6360_torch_level_20291[MT6360_LEVEL_TORCH] = {
	0x02, 0x03, 0x04, 0x06, 0x0A, 0x0E
};

static const unsigned char mt6360_torch_level_22693[MT6360_LEVEL_TORCH] = {
	0x00, 0x02, 0x04, 0x06, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};

static const unsigned char mt6360_strobe_level_19357[MT6360_LEVEL_FLASH] = {
	0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x3C, 0x54, 0x6C, 0x7C, 0x88, 0x90
};

static const unsigned char mt6360_strobe_level_19537[MT6360_LEVEL_FLASH] = {
	0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x3C, 0x54, 0x6C, 0x7C, 0x88, 0x90
};

static const unsigned char mt6360_strobe_level_20291[MT6360_LEVEL_FLASH] = {
	0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x3C, 0x54, 0x6C, 0x7C, 0x88, 0x94
};

static const unsigned char mt6360_strobe_level_19551[MT6360_LEVEL_FLASH] = {
	0x08, 0x14, 0x20, 0x2C, 0x3C, 0x44, 0x4C, 0x50, 0x54, 0x58, 0x5C, 0x64
};

static const unsigned char mt6360_strobe_level_22693[MT6360_LEVEL_FLASH] = {
	0x00, 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24,
	0x28, 0x2C, 0x30, 0x34, 0x38, 0x3C, 0x44, 0x4C, 0x54, 0x5C,
	0x64, 0x6C, 0x74, 0x78, 0x7C, 0x80, 0x84, 0x88, 0x8C, 0x90,
	0x94, 0x98
};

static const int mt6360_current[MT6360_LEVEL_NUM] = {
	  25,   50,  75, 100, 125, 150, 175,  200,  225,  250,
	 275,  300, 325, 350, 375, 400, 450,  500,  550,  600,
	 650,  700, 750, 800, 850, 900, 950, 1000, 1050, 1100,
	1150, 1200
};

static const unsigned char mt6360_torch_level[MT6360_LEVEL_TORCH] = {
	0x00, 0x02, 0x04, 0x06, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};

/* 0x00~0x74 6.25mA/step 0x75~0xB1 12.5mA/step */
static const unsigned char mt6360_strobe_level[MT6360_LEVEL_FLASH] = {
	0x00, 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24,
	0x28, 0x2C, 0x30, 0x34, 0x38, 0x3C, 0x44, 0x4C, 0x54, 0x5C,
	0x64, 0x6C, 0x74, 0x78, 0x7C, 0x80, 0x84, 0x88, 0x8C, 0x90,
	0x94, 0x98
};

#ifdef OPLUS_FEATURE_CAMERA_COMMON
/* 2021/02/19, lishaoyang@Camera.Tunning, add for 20001&20200 torch level */
static const unsigned char mt6360_torch_level_19165[MT6360_LEVEL_TORCH] = {
    0x00, 0x02, 0x04, 0x07, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
    0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};

static const unsigned char mt6360_torch_level_19131[MT6360_LEVEL_TORCH] = {
    0x00, 0x02, 0x06, 0x07, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
    0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};

static const unsigned char mt6360_torch_level_20001[MT6360_LEVEL_TORCH] = {
    0x00, 0x05, 0x06, 0x07, 0x08, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
    0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_20075[MT6360_LEVEL_TORCH] = {
    0x00, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
    0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_20181[MT6360_LEVEL_TORCH] = {
	0x00, 0x02, 0x04, 0x06, 0x07, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_21127[MT6360_LEVEL_TORCH] = {
	0x00, 0x01, 0x03, 0x06, 0x07, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_6833[MT6360_LEVEL_TORCH] = {
	0x00, 0x02, 0x04, 0x06, 0x07, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_20609[MT6360_LEVEL_TORCH] = {
	0x00, 0x02, 0x04, 0x05, 0x06, 0x0A, 0x0C, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_rm_20730[MT6360_LEVEL_TORCH] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x08, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
static const unsigned char mt6360_torch_level_rm_20682[MT6360_LEVEL_TORCH] = {
	0x00, 0x01, 0x02, 0x04, 0x06, 0x0A, 0x06, 0x0E, 0x10, 0x12,
	0x14, 0x16, 0x18, 0x1A, 0x1C, 0x1E
};
#endif
static int mt6360_decouple_mode;
static int mt6360_en_ch1;
static int mt6360_en_ch2;
static int mt6360_level_ch1;
static int mt6360_level_ch2;

static int mt6360_is_charger_ready(void)
{
	if (flashlight_is_ready(flashlight_dev_ch1) &&
			flashlight_is_ready(flashlight_dev_ch2))
		return FLASHLIGHT_CHARGER_READY;
	else
		return FLASHLIGHT_CHARGER_NOT_READY;
}

static int mt6360_max_torch_raw(void)
{
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	if (is_project(19551) || is_project(19597) || is_project(19553) ||
	    is_project(19550) || is_project(19556))
		return 0x03;
	if (is_project(19354) || is_project(19357) || is_project(19358) ||
	    is_project(19359))
		return 0x07;
	if (is_project(19301) || is_project(19011) ||
	    is_project(19536) || is_project(19537) || is_project(19538) ||
	    is_project(19539) || is_project(19541) ||
	    is_project(20291) || is_project(20292) || is_project(20293) ||
	    is_project(20294) || is_project(20295))
		return 0x0E;
#endif
	return 30;
}

static int mt6360_max_torch_duty(void)
{
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	if (is_project(20291) || is_project(20292) || is_project(20293) ||
	    is_project(20294) || is_project(20295))
		return MT6360_LEVEL_TORCH_20291 - 1;
#endif
	return MT6360_LEVEL_TORCH - 1;
}

static int mt6360_is_torch(int level)
{
	if (is_project(20291) || is_project(20292) || is_project(20293)
		|| is_project(20294) || is_project(20295)) {
		if (level >= MT6360_LEVEL_TORCH_20291)
			return -1;
	} else if (level >= MT6360_LEVEL_TORCH)
		return -1;

	return 0;
}

static int mt6360_verify_level(int level)
{
	if (level < 0)
		level = 0;
	else if (is_project(20291) || is_project(20292) || is_project(20293)
		|| is_project(20294) || is_project(20295)) {
		if (level >= MT6360_LEVEL_NUM_20291)
			level = MT6360_LEVEL_NUM_20291 - 1;
	} else if (level >= MT6360_LEVEL_NUM)
		level = MT6360_LEVEL_NUM - 1;

	return level;
}

/* flashlight enable function */
static int mt6360_enable(void)
{
	int ret = 0;
	enum flashlight_mode mode = FLASHLIGHT_MODE_TORCH;

	if (!flashlight_dev_ch1 || !flashlight_dev_ch2) {
		pr_info("Failed to enable since no flashlight device.\n");
		return -1;
	}

	/* set flash mode if any channel is flash mode */
	if ((mt6360_en_ch1 == MT6360_ENABLE_FLASH)
			|| (mt6360_en_ch2 == MT6360_ENABLE_FLASH))
		mode = FLASHLIGHT_MODE_FLASH;

	pr_debug("enable(%d,%d), mode:%d.\n",
		mt6360_en_ch1, mt6360_en_ch2, mode);
	#ifdef OPLUS_FEATURE_CAMERA_COMMON
	if (mt6360_decouple_mode == FLASHLIGHT_SCENARIO_COUPLE &&
			mt6360_en_ch1 != MT6360_DISABLE &&
			mt6360_en_ch2 != MT6360_DISABLE) {
		pr_info("dual flash mode\n");
		if (mode == FLASHLIGHT_MODE_TORCH)
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, FLASHLIGHT_MODE_DUAL_TORCH);
		else
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, FLASHLIGHT_MODE_DUAL_FLASH);
	} else {
		if (mt6360_en_ch1)
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, mode);
		else if (mt6360_decouple_mode == FLASHLIGHT_SCENARIO_COUPLE)
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, FLASHLIGHT_MODE_OFF);
		if (mt6360_en_ch2)
			ret |= flashlight_set_mode(
				flashlight_dev_ch2, mode);
		else if (mt6360_decouple_mode == FLASHLIGHT_SCENARIO_COUPLE)
			ret |= flashlight_set_mode(
				flashlight_dev_ch2, FLASHLIGHT_MODE_OFF);
	}
	#else
	/* enable channel 1 and channel 2 */
	if (mt6360_decouple_mode == FLASHLIGHT_SCENARIO_COUPLE &&
			mt6360_en_ch1 != MT6360_DISABLE &&
			mt6360_en_ch2 != MT6360_DISABLE) {
		pr_info("dual flash mode\n");
		if (mode == FLASHLIGHT_MODE_TORCH)
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, FLASHLIGHT_MODE_DUAL_TORCH);
		else
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, FLASHLIGHT_MODE_DUAL_FLASH);
	} else {
		if (mt6360_en_ch1)
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, mode);
		else if (mt6360_decouple_mode == FLASHLIGHT_SCENARIO_COUPLE)
			ret |= flashlight_set_mode(
				flashlight_dev_ch1, FLASHLIGHT_MODE_OFF);
		if (mt6360_en_ch2)
			ret |= flashlight_set_mode(
				flashlight_dev_ch2, mode);
		else if (mt6360_decouple_mode == FLASHLIGHT_SCENARIO_COUPLE)
			ret |= flashlight_set_mode(
				flashlight_dev_ch2, FLASHLIGHT_MODE_OFF);
	}
	#endif
	if (ret < 0)
		pr_info("Failed to enable.\n");

	return ret;
}

/* flashlight disable function */
static int mt6360_disable_ch1(void)
{
	int ret = 0;

	pr_debug("disable_ch1.\n");

	if (!flashlight_dev_ch1) {
		pr_info("Failed to disable since no flashlight device.\n");
		return -1;
	}

	ret |= flashlight_set_mode(flashlight_dev_ch1, FLASHLIGHT_MODE_OFF);

	if (ret < 0)
		pr_info("Failed to disable.\n");

	return ret;
}

static int mt6360_disable_ch2(void)
{
	int ret = 0;

	pr_debug("disable_ch2.\n");

	if (!flashlight_dev_ch2) {
		pr_info("Failed to disable since no flashlight device.\n");
		return -1;
	}

	ret |= flashlight_set_mode(flashlight_dev_ch2, FLASHLIGHT_MODE_OFF);

	if (ret < 0)
		pr_info("Failed to disable.\n");

	return ret;
}

static int mt6360_disable_all(void)
{
	int ret = 0;

	pr_debug("disable_ch1.\n");

	if (!flashlight_dev_ch1) {
		pr_info("Failed to disable since no flashlight device.\n");
		return -1;
	}

	ret |= flashlight_set_mode(flashlight_dev_ch1,
		FLASHLIGHT_MODE_DUAL_OFF);

	if (ret < 0)
		pr_info("Failed to disable.\n");

	return ret;
}

static int mt6360_disable(int channel)
{
	int ret = 0;

	if (channel == MT6360_CHANNEL_CH1)
		ret = mt6360_disable_ch1();
	else if (channel == MT6360_CHANNEL_CH2)
		ret = mt6360_disable_ch2();
	else if (channel == MT6360_CHANNEL_ALL)
		ret = mt6360_disable_all();
	else {
		pr_info("Error channel\n");
		return -1;
	}

	return ret;
}

static int mt6360_write_torch_ch1_locked(int raw)
{
	int cap = min(mt6360_thermal_cap_raw, mt6360_pt_cap_raw);
	int eff = mt6360_torch_active ? min(raw, cap) : raw;
	int ret;

	ret = flashlight_set_torch_brightness(flashlight_dev_ch1, eff);
	if (ret)
		return ret;

	mt6360_last_raw_ch1 = raw;
	if (mt6360_torch_active) {
		mt6360_soft_start_active = false;
		mt6360_target_raw = raw;
		mt6360_cur_raw = eff;
		mt6360_ramp_retries = 0;
		cancel_delayed_work(&mt6360_ramp_work);
	}
	return 0;
}

static int mt6360_set_level_ch1(int level, int torch_level, bool prepare)
{
	if (!mt6360_is_torch(level)) {
		int raw_torch;

#ifdef OPLUS_FEATURE_CAMERA_COMMON
		if (is_project(19165)) {
			raw_torch = mt6360_torch_level_19165[level];
		} else if (is_project(19131) || is_project(19132) || is_project(19133) || is_project(19420)
			|| is_project(20041) || is_project(20042)) {
			raw_torch = mt6360_torch_level_19131[level];
		} else if (is_project(20001) || is_project(20002) || is_project(20003) || is_project(20200)) {
			raw_torch = mt6360_torch_level_20001[level];
		} else if (is_project(20075) || is_project(20076)
			|| is_project(20151) || is_project(20301) || is_project(20302)
			|| is_project(20391) || is_project(20392)) {
			raw_torch = mt6360_torch_level_20075[level];
		} else if (is_project(20181) || is_project(20355)) {
			raw_torch = mt6360_torch_level_20181[level];
		} else if (is_project(21127) || is_project(21305)) {
			raw_torch = mt6360_torch_level_21127[level];
		} else if (is_project(20015) || is_project(20016) || is_project(20108) || is_project(20109) || is_project(20307) || is_project(20651)
			       || is_project(20652) || is_project(20653) || is_project(20654) || is_project(21037)) {
			raw_torch = mt6360_torch_level_6833[level];
		} else if (is_project(20609) || is_project(0x2060A) || is_project(0x2060B) || is_project(20796) || is_project(0x206F0) || is_project(0x206FF)
			       || is_project(0x2070C) || is_project(0x2070B) || is_project(0x2070E) || is_project(20795)
			       || is_project(21041) || is_project(21042) || is_project(0x210A0) || is_project(21747) || is_project(21748)) {
			raw_torch = mt6360_torch_level_20609[level];
		} else if (is_project(20732) || is_project(20731) || is_project(20730)) {
			raw_torch = mt6360_torch_level_rm_20730[level];
		} else if (is_project(20827) || is_project(20831) || is_project(21881) || is_project(21882) || is_project(21015) || is_project(21217) || is_project(21218)) {
			raw_torch = torch_level;
		} else if (is_project(20682)) {
			raw_torch = mt6360_torch_level_rm_20682[level];
		} else if (is_project(19551) || is_project(19597) || is_project(19553) || is_project(19550) || is_project(19556)) {
			raw_torch = mt6360_torch_level_19551[level];
		} else if (is_project(19354) || is_project(19357) || is_project(19358) || is_project(19359)) {
			raw_torch = mt6360_torch_level_19357[level];
		} else if (is_project(19301) || is_project(19011)) {
			raw_torch = mt6360_torch_level_19301[level];
		} else if (is_project(19537) || is_project(19538) ||
			is_project(19536) || is_project(19539) ||
			is_project(19541)) {
			raw_torch = mt6360_torch_level_19537[level];
		} else if (is_project(20291) || is_project(20292) ||
		    is_project(20293) || is_project(20294) ||
		    is_project(20295)) {
			raw_torch = mt6360_torch_level_20291[level];
		} else if (is_project(22693) || is_project(22694) || is_project(22612) || is_project(0x226B1)) {
			raw_torch = mt6360_torch_level_22693[level];
		} else {
			raw_torch = mt6360_torch_level[level];
		}
#else
		raw_torch = mt6360_torch_level[level];
#endif
		raw_torch = clamp_t(int, raw_torch, 0, mt6360_max_torch_raw());
		if (prepare) {
			mt6360_camera_raw = raw_torch;
			return 0;
		}
		return mt6360_write_torch_ch1_locked(raw_torch);
	}
	return 0;
}

static int mt6360_set_level_ch2(int level, int torch_level)
{
	if (!mt6360_is_torch(level)) {
		int raw_torch;

#ifdef OPLUS_FEATURE_CAMERA_COMMON
		if (is_project(19165)) {
			raw_torch = mt6360_torch_level_19165[level];
		} else if (is_project(21127) || is_project(21305)){
			raw_torch = mt6360_torch_level_21127[level];
		} else if (is_project(20827) || is_project(20831) || is_project(21881) || is_project(21882) || is_project(21015) || is_project(21217) || is_project(21218)) {
			raw_torch = torch_level;
		} else if (is_project(19551) || is_project(19597)||is_project(19553)||is_project(19550)||is_project(19556)) {
			raw_torch = mt6360_torch_level_19551[level];
		} else if (is_project(19354) || is_project(19357) || is_project(19358) || is_project(19359)) {
			raw_torch = mt6360_torch_level_19357[level];
		} else if (is_project(19301) || is_project(19011)) {
			raw_torch = mt6360_torch_level_19301[level];
		} else if (is_project(19537) || is_project(19538) ||
			is_project(19536) || is_project(19539) ||
			is_project(19541)) {
			raw_torch = mt6360_torch_level_19537[level];
		} else if (is_project(20291) || is_project(20292) ||
			is_project(20293) || is_project(20294) ||
			is_project(20295)) {
			raw_torch = mt6360_torch_level_20291[level];
		} else if (is_project(22693) || is_project(22693) || is_project(22612)) {
			raw_torch = mt6360_torch_level_22693[level];
		} else {
			raw_torch = mt6360_torch_level[level];
		}
#else
		raw_torch = mt6360_torch_level[level];
#endif
		return flashlight_set_torch_brightness(flashlight_dev_ch2,
						       raw_torch);
	}
	return 0;
}

static int mt6360_set_level(int channel, int level)
{
	struct flashlight_device *fdev;
	int torch_level = 0;
	int strobe_level;
	int ret;

	if (channel < 0 || channel >= MT6360_CHANNEL_NUM)
		return -EINVAL;

	level = mt6360_verify_level(level);
	strobe_level = mt6360_strobe_level[level];
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	if (is_project(20827) || is_project(20831) || is_project(21881) ||
	    is_project(21882) || is_project(21015) || is_project(21217) ||
	    is_project(21218)) {
		Oplus_get_torch_and_strobe_level_custom(
			level < MT6360_LEVEL_TORCH ? mt6360_torch_level[level] :
						     0,
			strobe_level, level, &torch_level, &strobe_level);
	} else if (is_project(19354) || is_project(19357) ||
		   is_project(19358) || is_project(19359)) {
		strobe_level = mt6360_strobe_level_19357[level];
	} else if (is_project(19551) || is_project(19597) ||
		   is_project(19553) || is_project(19550) ||
		   is_project(19556)) {
		strobe_level = mt6360_strobe_level_19551[level];
	} else if (is_project(22693) || is_project(22694) ||
		   is_project(22612) || is_project(0x226B1)) {
		strobe_level = mt6360_strobe_level_22693[level];
	} else if (is_project(19537) || is_project(19538) ||
		   is_project(19536) || is_project(19539) ||
		   is_project(19541)) {
		strobe_level = mt6360_strobe_level_19537[level];
	} else if (is_project(20291) || is_project(20292) ||
		   is_project(20293) || is_project(20294) ||
		   is_project(20295)) {
		strobe_level = mt6360_strobe_level_20291[level];
	}
#endif

	mutex_lock(&mt6360_mutex);
	fdev = channel == MT6360_CHANNEL_CH1 ? flashlight_dev_ch1 :
					       flashlight_dev_ch2;
	if (!fdev) {
		ret = -ENODEV;
		goto out;
	}
	if (mt6360_disable_pending & BIT(channel)) {
		ret = -EBUSY;
		goto out;
	}

	/* Program the strobe before committing a new torch target. */
	ret = flashlight_set_strobe_brightness(fdev, strobe_level);
	if (ret)
		goto out;
	if (channel == MT6360_CHANNEL_CH1) {
		bool prepare =
			(mt6360_torch_active || mt6360_camera_level >= 0) &&
			(mt6360_camera_channels & BIT(channel));

		ret = mt6360_set_level_ch1(level, torch_level, prepare);
		if (!ret && prepare) {
			mt6360_camera_level = level;
			if (mt6360_is_torch(level))
				mt6360_camera_raw = -1;
		} else if (!ret) {
			mt6360_level_ch1 = level;
		}
	} else {
		ret = mt6360_set_level_ch2(level, torch_level);
		if (!ret)
			mt6360_level_ch2 = level;
	}
out:
	mutex_unlock(&mt6360_mutex);
	return ret;
}

static void mt6360_torch_session_stop_locked(void)
{
	WRITE_ONCE(mt6360_torch_active, false);
	mt6360_soft_start_active = false;
	mt6360_soft_start_absorbed = false;
	mt6360_ramp_retries = 0;
	WRITE_ONCE(mt6360_session_gen, mt6360_session_gen + 1);
	cancel_delayed_work(&mt6360_ramp_work);
	cancel_delayed_work(&mt6360_thermal_work);
}

static void mt6360_timer_cancel(int channel)
{
	struct hrtimer *timer = channel == MT6360_CHANNEL_CH1 ?
					&mt6360_timer_ch1 :
					&mt6360_timer_ch2;

	hrtimer_cancel(timer);
	mt6360_timer_armed[channel] = false;
}

static int mt6360_set_voltage_locked(bool decrease)
{
	int ret;

	if (is_decrease_voltage == decrease)
		return 0;
#if defined(CONFIG_MACH_MT6779)
	ret = mt6360_high_voltage_supply(!decrease);
#else
	if (!flashlight_charger_consumer)
		return -ENODEV;
	ret = charger_manager_enable_high_voltage_charging(
		flashlight_charger_consumer, !decrease);
#endif
	if (!ret)
		is_decrease_voltage = decrease;
	return ret;
}

static int mt6360_off_locked(int channel)
{
	unsigned int sinks =
		channel == MT6360_CHANNEL_ALL ? MT6360_ALL_SINKS : BIT(channel);
	int ret, i;

	for (i = 0; i < MT6360_CHANNEL_NUM; i++)
		if (sinks & BIT(i))
			mt6360_timer_cancel(i);

	ret = mt6360_disable(channel);
	if (!ret) {
		mt6360_disable_pending &= ~sinks;
		for (i = 0; i < MT6360_CHANNEL_NUM; i++)
			if (sinks & BIT(i))
				mt6360_active_mode[i] = MT6360_DISABLE;
		if (sinks & BIT(MT6360_CHANNEL_CH1)) {
			mt6360_torch_session_stop_locked();
			hf_manager_set_rear_als_blinded(false);
		}
		if (!mt6360_disable_pending) {
			cancel_delayed_work(&mt6360_off_work);
			if (!mt6360_camera_channels)
				mt6360_set_voltage_locked(false);
		}
		return 0;
	}

	/* A failed timed OFF needs a retry even without a smart session. */
	mt6360_disable_pending |= sinks;
	if (sinks & BIT(MT6360_CHANNEL_CH1)) {
		cancel_delayed_work(&mt6360_ramp_work);
		mt6360_soft_start_active = false;
		mt6360_target_raw = 0;
		if (flashlight_dev_ch1 &&
		    !flashlight_set_torch_brightness(flashlight_dev_ch1, 0))
			mt6360_cur_raw = 0;
	}
	if ((sinks & BIT(MT6360_CHANNEL_CH2)) && flashlight_dev_ch2)
		flashlight_set_torch_brightness(flashlight_dev_ch2, 0);
	schedule_delayed_work(&mt6360_off_work,
			      msecs_to_jiffies(MT6360_THERMAL_STEP_MS));
	return ret;
}

static int mt6360_enable_fail_closed_locked(unsigned int sinks)
{
	int enable_ret;
	int off_ret;
	int channel;

	if ((sinks & BIT(MT6360_CHANNEL_CH1)) &&
	    mt6360_en_ch1 > MT6360_DISABLE)
		hf_manager_set_rear_als_blinded(true);
	enable_ret = mt6360_enable();

	if (!enable_ret)
		return 0;

	channel = sinks == MT6360_ALL_SINKS ? MT6360_CHANNEL_ALL :
		(sinks & BIT(MT6360_CHANNEL_CH1) ? MT6360_CHANNEL_CH1 :
		 MT6360_CHANNEL_CH2);
	off_ret = mt6360_off_locked(channel);
	if (off_ret)
		pr_err("Enable failed (%d), OFF failed (%d), retry mask=%#x\n",
		       enable_ret, off_ret, mt6360_disable_pending);
	return enable_ret;
}

static void mt6360_off_work_fn(struct work_struct *work)
{
	mutex_lock(&mt6360_mutex);
	if (mt6360_disable_pending) {
		int channel = MT6360_CHANNEL_ALL;

		if (mt6360_disable_pending == BIT(MT6360_CHANNEL_CH1))
			channel = MT6360_CHANNEL_CH1;
		else if (mt6360_disable_pending == BIT(MT6360_CHANNEL_CH2))
			channel = MT6360_CHANNEL_CH2;
		mt6360_off_locked(channel);
	}
	mutex_unlock(&mt6360_mutex);
}

static void mt6360_cancel_camera_level_locked(void)
{
	mt6360_camera_level = -1;
	mt6360_camera_raw = -1;
}

static int mt6360_set_scenario(int channel, int scenario)
{
	int decouple = scenario & FLASHLIGHT_SCENARIO_DECOUPLE_MASK;
	unsigned int channels = decouple ? BIT(channel) : MT6360_ALL_SINKS;
	unsigned int next;
	int ret = 0;

	mutex_lock(&mt6360_mutex);
	next = mt6360_camera_channels;
	if (scenario & FLASHLIGHT_SCENARIO_CAMERA_MASK)
		next |= channels;
	else
		next &= ~channels;

	/* Publish a camera request only after the shared charger accepts it. */
	if (next || !mt6360_disable_pending) {
		ret = mt6360_set_voltage_locked(!!next);
		if (ret)
			goto out;
	}
	if ((mt6360_camera_channels & ~next) & BIT(MT6360_CHANNEL_CH1)) {
		mt6360_cancel_camera_level_locked();
		if (smart_torch && mt6360_torch_active &&
		    !(mt6360_disable_pending & BIT(MT6360_CHANNEL_CH1)))
			schedule_delayed_work(&mt6360_ramp_work,
					      mt6360_ramp_step_jiffies);
	}
	mt6360_camera_channels = next;
	mt6360_decouple_mode = decouple;
out:
	mutex_unlock(&mt6360_mutex);
	return ret;
}

/* Copyright (C) 2026 gimgiwer */
/*
 * 11-step strictly unique CIE 1976 L* perceptual torch LUT measured on RMX3357
 * (21651) with tcs3701 front ALS (raw 0..30 = 25..400 mA -> 5..67 lux net,
 * L* 32.8..100.0; ideal step 6.72 L*, max error 1.45 L*, zero duplicate steps).
 */
static int mt6360_map_torch_ui_to_raw(int ui_level, int max_raw)
{
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	static const unsigned char cie_lstar_lut[11] = {
		0, 1, 2, 4, 5, 8, 10, 13, 17, 22, 30
	};

	if (is_project(21651)) {
		int idx = clamp_t(int, ui_level, 0,
				  (int)ARRAY_SIZE(cie_lstar_lut) - 1);
		return min_t(int, cie_lstar_lut[idx], max_raw);
	}
#endif
	return clamp_t(int, ui_level, 0, max_raw);
}

static int mt6360_lux_to_raw(int lux)
{
	static const struct {
		int lux;
		int raw;
	} curve[] = {
		{ 0, 0 },
		{ 20, 10 },
		{ 100, 15 },
		{ 500, 22 },
		{ 1000, 26 },
		{ 2000, 28 },
	};
	int i;

	if (lux <= curve[0].lux)
		return curve[0].raw;
	for (i = 0; i < ARRAY_SIZE(curve) - 1; i++) {
		int x0 = curve[i].lux;
		int y0 = curve[i].raw;
		int x1 = curve[i + 1].lux;
		int y1 = curve[i + 1].raw;

		if (lux <= x1) {
			int num = (lux - x0) * (y1 - y0);
			int den = x1 - x0;

			return y0 + (num + den / 2) / den;
		}
	}
	return curve[ARRAY_SIZE(curve) - 1].raw;
}

static int mt6360_set_smart_torch_locked(bool enable)
{
	int ret = 0;

	if (enable) {
		smart_torch = true;
		return 0;
	}
	if (smart_torch && mt6360_torch_active &&
	    ((mt6360_camera_channels | mt6360_disable_pending) &
	     BIT(MT6360_CHANNEL_CH1)))
		return -EBUSY;

	if (mt6360_torch_active && flashlight_dev_ch1 &&
	    !((mt6360_camera_channels | mt6360_disable_pending) &
	      BIT(MT6360_CHANNEL_CH1))) {
		int target = clamp_t(int, mt6360_last_raw_ch1, 0,
				     mt6360_max_torch_raw());
		int eff = min(target, min(mt6360_thermal_cap_raw,
					  mt6360_pt_cap_raw));

		if (mt6360_cur_raw != eff) {
			ret = flashlight_set_torch_brightness(
				flashlight_dev_ch1, eff);
			if (ret)
				return ret;
		}
		mt6360_target_raw = target;
		mt6360_cur_raw = eff;
	}
	smart_torch = false;
	mt6360_soft_start_active = false;
	mt6360_soft_start_absorbed = false;
	mt6360_ramp_retries = 0;
	if (mt6360_work_inited)
		cancel_delayed_work(&mt6360_ramp_work);
	return 0;
}

static int mt6360_smart_torch_param_set(const char *val,
					const struct kernel_param *kp)
{
	bool enable;
	int ret;

	ret = kstrtobool(val, &enable);
	if (ret)
		return ret;

	mutex_lock(&mt6360_mutex);
	ret = mt6360_set_smart_torch_locked(enable);
	mutex_unlock(&mt6360_mutex);
	return ret;
}

static const struct kernel_param_ops mt6360_smart_torch_ops = {
	.set = mt6360_smart_torch_param_set,
	.get = param_get_bool,
};
module_param_cb(smart_torch, &mt6360_smart_torch_ops, &smart_torch, 0644);
MODULE_PARM_DESC(smart_torch, "Enable kernel-only Smart Torch smooth start on CH1");

static void mt6360_ramp_work_fn(struct work_struct *work)
{
	int eff, next_raw;

	mutex_lock(&mt6360_mutex);
	if (!smart_torch || !mt6360_torch_active || !flashlight_dev_ch1 ||
	    (mt6360_disable_pending & BIT(MT6360_CHANNEL_CH1))) {
		mutex_unlock(&mt6360_mutex);
		return;
	}
	eff = min(mt6360_target_raw, min(mt6360_thermal_cap_raw, mt6360_pt_cap_raw));
	/* Allow derating until the camera has successfully taken over. */
	if (mt6360_camera_channels & BIT(MT6360_CHANNEL_CH1))
		eff = min(eff, mt6360_cur_raw);
	if (mt6360_cur_raw == eff) {
		mt6360_ramp_retries = 0;
		mutex_unlock(&mt6360_mutex);
		return;
	}
	next_raw = (mt6360_cur_raw < eff) ?
		   (mt6360_cur_raw + 1) : (mt6360_cur_raw - 1);
	if (!flashlight_set_torch_brightness(flashlight_dev_ch1, next_raw)) {
		mt6360_cur_raw = next_raw;
		mt6360_ramp_retries = 0;
		if (mt6360_cur_raw != eff)
			schedule_delayed_work(&mt6360_ramp_work,
				mt6360_ramp_step_jiffies);
	} else if (mt6360_ramp_retries < MT6360_RAMP_MAX_RETRIES) {
		mt6360_ramp_retries++;
		schedule_delayed_work(&mt6360_ramp_work,
			msecs_to_jiffies(MT6360_THERMAL_STEP_MS));
	} else {
		pr_err("smart torch: ramp write failed after %u retries (target=%d)\n",
		       mt6360_ramp_retries, next_raw);
	}
	mutex_unlock(&mt6360_mutex);
}

static void mt6360_thermal_work_fn(struct work_struct *work)
{
	struct thermal_zone_device *tz;
	int temp = 0, ret = -ENODEV;
	u32 gen;

	mutex_lock(&mt6360_mutex);
	if (!mt6360_torch_active ||
	    (mt6360_disable_pending & BIT(MT6360_CHANNEL_CH1))) {
		mutex_unlock(&mt6360_mutex);
		return;
	}
	gen = mt6360_session_gen;
	mutex_unlock(&mt6360_mutex);

	/* Read thermal zone outside mt6360_mutex to avoid thermal/IIO lock inversion. */
	tz = READ_ONCE(mt6360_thermal_tz);
	if (IS_ERR_OR_NULL(tz)) {
		tz = thermal_zone_get_zone_by_name("mtkflashlight");
		if (!IS_ERR_OR_NULL(tz))
			WRITE_ONCE(mt6360_thermal_tz, tz);
	}
	if (!IS_ERR_OR_NULL(tz))
		ret = thermal_zone_get_temp(tz, &temp);

	mutex_lock(&mt6360_mutex);
	if (!mt6360_torch_active || mt6360_session_gen != gen) {
		mutex_unlock(&mt6360_mutex);
		return;
	}
	if (mt6360_disable_pending & BIT(MT6360_CHANNEL_CH1)) {
		mutex_unlock(&mt6360_mutex);
		return;
	}
	if (!ret) {
		int max_raw = mt6360_max_torch_raw();
		int floor_raw = min_t(int, MT6360_THERMAL_FLOOR_RAW, max_raw);
		int new_cap = mt6360_thermal_cap_raw;

		if (temp >= MT6360_THERMAL_HIGH_MC) {
			/* Include NTC saturation (+125 C): never raise cap or current when hot. */
			int cur_cap = min(mt6360_thermal_cap_raw, mt6360_cur_raw);

			new_cap = (cur_cap > floor_raw) ?
				max_t(int, cur_cap - 1, floor_raw) : cur_cap;
		} else if (temp >= MT6360_THERMAL_HOLD_MC) {
			/* Hold band (48..50 C): do not climb above current brightness. */
			new_cap = min(mt6360_thermal_cap_raw, mt6360_cur_raw);
		} else if (temp >= 0 && temp <= MT6360_THERMAL_RECOVER_MC) {
			/* Guard against negative sensor faults raising the thermal cap. */
			new_cap = min_t(int, mt6360_thermal_cap_raw + 1, max_raw);
		}

		if (new_cap != mt6360_thermal_cap_raw) {
			int eff;

			mt6360_thermal_cap_raw = new_cap;
			eff = min(mt6360_target_raw, min(mt6360_thermal_cap_raw, mt6360_pt_cap_raw));
			if (mt6360_cur_raw != eff) {
				if (!smart_torch) {
					if (flashlight_dev_ch1 &&
					    (!(mt6360_camera_channels & BIT(MT6360_CHANNEL_CH1)) ||
					     eff < mt6360_cur_raw) &&
					    !flashlight_set_torch_brightness(flashlight_dev_ch1, eff))
						mt6360_cur_raw = eff;
				} else {
					mt6360_ramp_retries = 0;
					mt6360_ramp_step_jiffies = max_t(unsigned long, 1,
						msecs_to_jiffies(MT6360_THERMAL_STEP_MS));
					schedule_delayed_work(&mt6360_ramp_work,
						mt6360_ramp_step_jiffies);
				}
			}
		} else {
			int eff = min(mt6360_target_raw,
				      min(mt6360_thermal_cap_raw,
					  mt6360_pt_cap_raw));

			/* Re-kick step-down if a previous retry exhausted while still hot. */
			if (mt6360_cur_raw > eff) {
				if (!smart_torch) {
					if (flashlight_dev_ch1 &&
					    !flashlight_set_torch_brightness(flashlight_dev_ch1, eff))
						mt6360_cur_raw = eff;
				} else if (!delayed_work_pending(&mt6360_ramp_work)) {
					mt6360_ramp_retries = 0;
					mt6360_ramp_step_jiffies = max_t(unsigned long, 1,
						msecs_to_jiffies(MT6360_THERMAL_STEP_MS));
					schedule_delayed_work(&mt6360_ramp_work,
						mt6360_ramp_step_jiffies);
				}
			}
		}
	}
	schedule_delayed_work(&mt6360_thermal_work,
			      msecs_to_jiffies(MT6360_THERMAL_POLL_MS));
	mutex_unlock(&mt6360_mutex);
}

/* flashlight init */
static int mt6360_init(void)
{
	/* clear flashlight state */
	mt6360_en_ch1 = MT6360_NONE;
	mt6360_en_ch2 = MT6360_NONE;

	/* clear decouple mode */
	mt6360_decouple_mode = FLASHLIGHT_SCENARIO_COUPLE;
	mt6360_camera_channels = 0;
	mt6360_cancel_camera_level_locked();

	return 0;
}

static void mt6360_timer_start(int channel, ktime_t start)
{
	struct hrtimer *timer = channel == MT6360_CHANNEL_CH1 ?
					&mt6360_timer_ch1 :
					&mt6360_timer_ch2;
	unsigned int timeout = mt6360_timeout_ms[channel];

	if (timeout) {
		mt6360_timer_armed[channel] = true;
		hrtimer_start(timer, ktime_add_ms(start, timeout),
			      HRTIMER_MODE_ABS);
	}
}

/* flashlight uninit */
static int mt6360_uninit(void)
{
	int ret;

	/* clear flashlight state */
	mt6360_en_ch1 = MT6360_NONE;
	mt6360_en_ch2 = MT6360_NONE;

	/* clear decouple mode */
	mt6360_decouple_mode = FLASHLIGHT_SCENARIO_COUPLE;
	mt6360_camera_channels = 0;
	mt6360_cancel_camera_level_locked();

#ifdef OPLUS_FEATURE_CAMERA_COMMON
	ret = mt6360_off_locked(MT6360_CHANNEL_ALL);
#else
	ret = mt6360_off_locked(MT6360_CHANNEL_CH1);
	if (!ret)
		ret = mt6360_off_locked(MT6360_CHANNEL_CH2);
	else
		mt6360_off_locked(MT6360_CHANNEL_CH2);
#endif

	return ret;
}


/******************************************************************************
 * Timer and work queue
 *****************************************************************************/
static void mt6360_work_disable_ch1(struct work_struct *data)
{
	pr_debug("ht work queue callback\n");
	mutex_lock(&mt6360_mutex);
	if (mt6360_timer_armed[MT6360_CHANNEL_CH1] &&
	    !hrtimer_is_queued(&mt6360_timer_ch1))
		mt6360_off_locked(MT6360_CHANNEL_CH1);
	mutex_unlock(&mt6360_mutex);
}

static void mt6360_work_disable_ch2(struct work_struct *data)
{
	pr_debug("lt work queue callback\n");
	mutex_lock(&mt6360_mutex);
	if (mt6360_timer_armed[MT6360_CHANNEL_CH2] &&
	    !hrtimer_is_queued(&mt6360_timer_ch2))
		mt6360_off_locked(MT6360_CHANNEL_CH2);
	mutex_unlock(&mt6360_mutex);
}

static enum hrtimer_restart mt6360_timer_func_ch1(struct hrtimer *timer)
{
	schedule_work(&mt6360_work_ch1);
	return HRTIMER_NORESTART;
}

static enum hrtimer_restart mt6360_timer_func_ch2(struct hrtimer *timer)
{
	schedule_work(&mt6360_work_ch2);
	return HRTIMER_NORESTART;
}

/******************************************************************************
 * Flashlight operation wrapper function
 *****************************************************************************/
static int mt6360_operate(int channel, int enable)
{
	int decouple, ret = 0;

	mutex_lock(&mt6360_mutex);
	decouple = mt6360_decouple_mode;
	/* setup enable/disable */
	if (channel == MT6360_CHANNEL_CH1) {
		int level = mt6360_camera_level >= 0 ? mt6360_camera_level :
						       mt6360_level_ch1;

		mt6360_en_ch1 = enable;
		if (enable && mt6360_is_torch(level))
			mt6360_en_ch1 = MT6360_ENABLE_FLASH;
	} else if (channel == MT6360_CHANNEL_CH2) {
		mt6360_en_ch2 = enable;
		if (mt6360_en_ch2)
			if (mt6360_is_torch(mt6360_level_ch2))
				mt6360_en_ch2 = MT6360_ENABLE_FLASH;
	} else {
		mutex_unlock(&mt6360_mutex);
		return -EINVAL;
	}

	if (decouple) {
		if (channel == MT6360_CHANNEL_CH1)
			mt6360_en_ch2 = MT6360_DISABLE;
		else
			mt6360_en_ch1 = MT6360_DISABLE;
	}

	pr_debug("en_ch(%d,%d), decouple:%d\n",
		mt6360_en_ch1, mt6360_en_ch2, decouple);

	/* operate flashlight and setup timer */
	if ((mt6360_en_ch1 != MT6360_NONE) && (mt6360_en_ch2 != MT6360_NONE)) {
		unsigned int sinks = decouple ? BIT(channel) : MT6360_ALL_SINKS;
		bool affects_ch1 = sinks & BIT(MT6360_CHANNEL_CH1);
		int mode = (mt6360_en_ch1 == MT6360_ENABLE_FLASH ||
			    mt6360_en_ch2 == MT6360_ENABLE_FLASH) ?
				   MT6360_ENABLE_FLASH :
				   MT6360_ENABLE_TORCH;
		int i;

		if (mt6360_en_ch1 == MT6360_DISABLE &&
		    mt6360_en_ch2 == MT6360_DISABLE) {
			ret = mt6360_off_locked(decouple ? channel :
							   MT6360_CHANNEL_ALL);
			goto done;
		}
		if (mt6360_disable_pending & sinks) {
			ret = -EBUSY;
			goto done;
		}
		if (mt6360_camera_channels & sinks) {
			ret = mt6360_set_voltage_locked(true);
			if (ret)
				goto done;
		}

		/* Release only our sinks before switching the shared mode. */
		for (i = 0; i < MT6360_CHANNEL_NUM; i++) {
			if (!(sinks & BIT(i)) || !mt6360_active_mode[i] ||
			    mt6360_active_mode[i] == mode)
				continue;
			ret = mt6360_off_locked(i);
			if (ret)
				goto done;
		}
		if (affects_ch1 && mt6360_en_ch1 == MT6360_ENABLE_TORCH &&
		    mt6360_en_ch2 == MT6360_DISABLE &&
		    !mt6360_timeout_ms[MT6360_CHANNEL_CH1] &&
		    !(mt6360_camera_channels & BIT(MT6360_CHANNEL_CH1))) {
			if (!flashlight_dev_ch1) {
				ret = -ENODEV;
			} else if (!mt6360_torch_active) {
				int max_raw = mt6360_max_torch_raw();
				int cap_raw = clamp_t(int,
					mt6360_thermal_cap_raw, 0, max_raw);

				if (!smart_torch) {
					int pt_max_raw = min(max_raw,
							     mt6360_pt_cap_raw);
					int target_raw = clamp_t(int,
						mt6360_last_raw_ch1, 0,
						pt_max_raw);
					int eff = min(target_raw, cap_raw);

					ret = flashlight_set_torch_brightness(
						flashlight_dev_ch1, eff);
					if (!ret)
						ret = mt6360_enable_fail_closed_locked(sinks);
					if (!ret) {
						mt6360_soft_start_active = false;
						mt6360_soft_start_absorbed = false;
						mt6360_target_raw = target_raw;
						mt6360_thermal_cap_raw = cap_raw;
						mt6360_cur_raw = eff;
						mt6360_ramp_retries = 0;
						mt6360_enable_ns = ktime_get_boot_ns();
						WRITE_ONCE(mt6360_session_gen,
							   mt6360_session_gen + 1);
						WRITE_ONCE(mt6360_torch_active, true);
						schedule_delayed_work(&mt6360_thermal_work,
							msecs_to_jiffies(MT6360_THERMAL_POLL_MS));
					}
				} else {
					int front_lux = 0;
					int rear_lux = 0;
					bool has_front = hf_manager_get_last_lux(
							&front_lux,
							MT6360_SOFT_START_MAX_AGE_MS) &&
							front_lux >= 0;
					bool has_rear = hf_manager_get_last_rear_lux(
							&rear_lux,
							MT6360_SOFT_START_MAX_AGE_MS) &&
							rear_lux >= 0;
					bool has_lux = has_front || has_rear;
					int lux = (has_front && has_rear) ?
						max(front_lux, rear_lux) :
						(has_front ? front_lux : rear_lux);
					int pt_max_raw = min(max_raw, mt6360_pt_cap_raw);
					int target_raw = has_lux ?
						min_t(int, mt6360_lux_to_raw(lux), pt_max_raw) :
						clamp_t(int, mt6360_last_raw_ch1, 0, pt_max_raw);
					unsigned long step_jiffies = max_t(unsigned long, 1,
						msecs_to_jiffies(MT6360_RAMP_TOTAL_MS) /
						max(target_raw, 1));

					/* Never enable LED at stale brightness or clobber state on I2C failure. */
					ret = flashlight_set_torch_brightness(flashlight_dev_ch1, 0);
					if (!ret)
						ret = mt6360_enable_fail_closed_locked(sinks);
					if (!ret) {
						mt6360_soft_start_active = has_lux;
						mt6360_soft_start_absorbed = false;
						mt6360_target_raw = target_raw;
						mt6360_thermal_cap_raw = cap_raw;
						mt6360_cur_raw = 0;
						mt6360_ramp_retries = 0;
						mt6360_enable_ns = ktime_get_boot_ns();
						mt6360_ramp_step_jiffies = step_jiffies;
						WRITE_ONCE(mt6360_session_gen,
							   mt6360_session_gen + 1);
						WRITE_ONCE(mt6360_torch_active, true);
						if (mt6360_target_raw > 0)
							schedule_delayed_work(&mt6360_ramp_work,
								mt6360_ramp_step_jiffies);
						schedule_delayed_work(&mt6360_thermal_work,
							msecs_to_jiffies(MT6360_THERMAL_POLL_MS));
					}
				}
			}
		} else {
			ktime_t start = ktime_get();

			if (affects_ch1 &&
			    mt6360_en_ch1 == MT6360_ENABLE_TORCH &&
			    mt6360_camera_raw >= 0) {
				int raw = min(mt6360_camera_raw,
					      mt6360_thermal_cap_raw);

				if (mt6360_torch_active)
					ret = mt6360_off_locked(
						MT6360_CHANNEL_CH1);
				if (!ret)
					ret = flashlight_set_torch_brightness(
						flashlight_dev_ch1, raw);
			}
			if (!ret)
				ret = mt6360_enable_fail_closed_locked(sinks);
			if (!ret) {
				if (mt6360_en_ch1 && mt6360_camera_level >= 0) {
					mt6360_level_ch1 = mt6360_camera_level;
					mt6360_cancel_camera_level_locked();
				}
				if (affects_ch1)
					mt6360_torch_session_stop_locked();
				if (mt6360_en_ch1 != MT6360_DISABLE)
					mt6360_timer_start(MT6360_CHANNEL_CH1,
							   start);
				if (mt6360_en_ch2 != MT6360_DISABLE)
					mt6360_timer_start(MT6360_CHANNEL_CH2,
							   start);
			}
		}

		if (!ret) {
			if (sinks & BIT(MT6360_CHANNEL_CH1)) {
				mt6360_active_mode[MT6360_CHANNEL_CH1] =
					mt6360_en_ch1 ? mode : MT6360_DISABLE;
				if (!mt6360_en_ch1)
					hf_manager_set_rear_als_blinded(false);
			}
			if (sinks & BIT(MT6360_CHANNEL_CH2))
				mt6360_active_mode[MT6360_CHANNEL_CH2] =
					mt6360_en_ch2 ? mode : MT6360_DISABLE;
		}
done:
		/* clear flashlight state */
		mt6360_en_ch1 = MT6360_NONE;
		mt6360_en_ch2 = MT6360_NONE;
	}

	mutex_unlock(&mt6360_mutex);
	return ret;
}

static int mt6360_set_timeout(int channel, int timeout)
{
	int ch1, ch2, ret = 0;

	mutex_lock(&mt6360_mutex);
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	Oplus2Channel_set_timeout_custom(mt6360_timeout_ms, channel, timeout,
					 &ch1, &ch2);
#else
	ch1 = channel == MT6360_CHANNEL_CH1 ? timeout : mt6360_timeout_ms[0];
	ch2 = channel == MT6360_CHANNEL_CH2 ? timeout : mt6360_timeout_ms[1];
#endif
	mt6360_timeout_ms[MT6360_CHANNEL_CH1] = ch1;
	mt6360_timeout_ms[MT6360_CHANNEL_CH2] = ch2;
	/* Do not lose an expired OFF or leave an old timed torch unguarded. */
	if (!ch1 && mt6360_timer_armed[MT6360_CHANNEL_CH1])
		ret = mt6360_off_locked(MT6360_CHANNEL_CH1);
	if (!ch2 && mt6360_timer_armed[MT6360_CHANNEL_CH2]) {
		int second = mt6360_off_locked(MT6360_CHANNEL_CH2);

		if (!ret)
			ret = second;
	}
	mutex_unlock(&mt6360_mutex);

	/* Drain expired work outside the mutex without cancelling a new timer. */
	if (!ch1)
		flush_work(&mt6360_work_ch1);
	if (!ch2)
		flush_work(&mt6360_work_ch2);
	return ret;
}

/******************************************************************************
 * Flashlight operations
 *****************************************************************************/
static int mt6360_ioctl(unsigned int cmd, unsigned long arg)
{
	struct flashlight_dev_arg *fl_arg;
	int channel;
	int ret;
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	int ch1_duty    = 0;
	int ch2_duty    = 0;
	int ch1_status  = 0;
	int ch2_status  = 0;
	int need_op_ch_number; // need_op_ch_number: 0:ch1 1:ch2 2:ch1&ch2
	int cur_duty;
	int max_level_torch;
	int max_level_num;
	int hw_timeout;
	#endif

	fl_arg = (struct flashlight_dev_arg *)arg;
	channel = fl_arg->channel;

	/* verify channel */
	if (channel < 0 || channel >= MT6360_CHANNEL_NUM) {
		pr_info("Failed with error channel\n");
		return -EINVAL;
	}

	switch (cmd) {
	case FLASH_IOC_SET_TIME_OUT_TIME_MS:
		pr_debug("FLASH_IOC_SET_TIME_OUT_TIME_MS(%d): %d\n",
				channel, (int)fl_arg->arg);
		if (fl_arg->arg < 0)
			return -EINVAL;
		return mt6360_set_timeout(channel, fl_arg->arg);

	case FLASH_IOC_SET_DUTY:
		pr_debug("FLASH_IOC_SET_DUTY(%d): %d\n",
				channel, (int)fl_arg->arg);
#ifdef OPLUS_FEATURE_CAMERA_COMMON
		if (is_project(21651) || is_project(20291) ||
		    is_project(20292) || is_project(20293) ||
		    is_project(20294) || is_project(20295))
			return mt6360_set_level(channel, fl_arg->arg);
		Oplus2Channel_set_duty_custom(mt6360_level_ch1,
					      mt6360_level_ch2, channel,
					      fl_arg->arg, &ch1_duty,
					      &ch2_duty);
		ret = mt6360_set_level(MT6360_CHANNEL_CH1, ch1_duty);
		if (ret)
			return ret;
		return mt6360_set_level(MT6360_CHANNEL_CH2, ch2_duty);
#else
		return mt6360_set_level(channel, fl_arg->arg);
#endif

	case FLASH_IOC_SET_SCENARIO:
		pr_debug("FLASH_IOC_SET_SCENARIO(%d): %d\n",
				channel, (int)fl_arg->arg);
		return mt6360_set_scenario(channel, fl_arg->arg);

	case FLASH_IOC_SET_ONOFF: {
		int op_ret = 0;

		pr_debug("FLASH_IOC_SET_ONOFF(%d): %d\n",
				channel, (int)fl_arg->arg);
		#ifdef OPLUS_FEATURE_CAMERA_COMMON
		need_op_ch_number = -1;
		Oplus2Channel_set_onoff_custom(channel, fl_arg->arg, &ch1_status, &ch2_status, &need_op_ch_number);
		if (need_op_ch_number == 0) {
			op_ret = mt6360_operate(channel, ch1_status);
		} else if (need_op_ch_number == 1) {
			op_ret = mt6360_operate(channel, ch2_status);
		} else if (need_op_ch_number == 2) {
			int r1, r2;

			if (is_project(21127) || is_project(21305))
				WRITE_ONCE(mt6360_decouple_mode, FLASHLIGHT_SCENARIO_COUPLE);
			r1 = mt6360_operate(MT6360_CHANNEL_CH1, ch1_status);
			r2 = mt6360_operate(MT6360_CHANNEL_CH2, ch2_status);
			op_ret = r1 ? r1 : r2;
		} else {
			if (is_project(20291) || is_project(20292) || is_project(20293) ||
				is_project(20294) || is_project(20295)) {
				op_ret = mt6360_operate(channel, fl_arg->arg);
			} else {
				int r1 = mt6360_operate(MT6360_CHANNEL_CH1, ch1_status);
				int r2 = mt6360_operate(MT6360_CHANNEL_CH2, ch2_status);
				op_ret = r1 ? r1 : r2;
			}
		}
		#else
		op_ret = mt6360_operate(channel, fl_arg->arg);
		#endif
		return op_ret;
	}

	case FLASH_IOC_IS_CHARGER_READY:
		pr_debug("FLASH_IOC_IS_CHARGER_READY(%d)\n", channel);
		fl_arg->arg = mt6360_is_charger_ready();
		pr_debug("FLASH_IOC_IS_CHARGER_READY(%d)\n", fl_arg->arg);
		break;

	case FLASH_IOC_GET_DUTY_NUMBER:
		pr_debug("FLASH_IOC_GET_DUTY_NUMBER(%d)\n", channel);
		#ifdef OPLUS_FEATURE_CAMERA_COMMON
		max_level_num = Oplus_get_max_duty_num_custom(MT6360_LEVEL_NUM);
		fl_arg->arg = max_level_num -1;
		#else
		fl_arg->arg = MT6360_LEVEL_NUM;
		#endif
		break;

	case FLASH_IOC_GET_MAX_TORCH_DUTY:
		pr_debug("FLASH_IOC_GET_MAX_TORCH_DUTY(%d)\n", channel);
		#ifdef OPLUS_FEATURE_CAMERA_COMMON
		max_level_torch = Oplus_get_max_duty_torch_custom(MT6360_LEVEL_TORCH);
		fl_arg->arg = max_level_torch -1;
		#else
		fl_arg->arg = MT6360_LEVEL_TORCH - 1;
		#endif
		break;

	case FLASH_IOC_GET_DUTY_CURRENT:
		fl_arg->arg = mt6360_verify_level(fl_arg->arg);
		pr_debug("FLASH_IOC_GET_DUTY_CURRENT(%d): %d\n",
				channel, (int)fl_arg->arg);
		#ifdef OPLUS_FEATURE_CAMERA_COMMON
		if (is_project(19354) || is_project(19357) || is_project(19358) || is_project(19359))
		{
			fl_arg->arg = mt6360_current_19357[fl_arg->arg];
		} else if(is_project(19551) || is_project(19597)||is_project(19553)||is_project(19550)||is_project(19556)){
			fl_arg->arg = mt6360_current_19551[fl_arg->arg];
		} else if(is_project(22693) || is_project(22694) || is_project(22612) || is_project(0x226B1)){
			fl_arg->arg = mt6360_current_22693[fl_arg->arg];
		} else if (is_project(19537) || is_project(19538) ||
			is_project(19539) || is_project(19536) ||
			is_project(19541)) {
			fl_arg->arg = mt6360_current_19537[fl_arg->arg];
		} else if (is_project(20291) || is_project(20292) ||
			is_project(20293) || is_project(20294) ||
			is_project(20295)) {
			fl_arg->arg = mt6360_current_20291[fl_arg->arg];
		} else {
			cur_duty = Oplus_get_current_duty_custom(mt6360_current, fl_arg->arg);
			fl_arg->arg = cur_duty;
		}
		#else
		{
			fl_arg->arg = mt6360_current[fl_arg->arg];
		}
		#endif
		break;

	case FLASH_IOC_GET_HW_TIMEOUT:
		pr_debug("FLASH_IOC_GET_HW_TIMEOUT(%d)\n", channel);
		#ifdef OPLUS_FEATURE_CAMERA_COMMON
		hw_timeout = Oplus_get_hw_timeout_custom(MT6360_HW_TIMEOUT);
		fl_arg->arg = hw_timeout;
		#else
		fl_arg->arg = MT6360_HW_TIMEOUT;
		#endif
		break;

	case FLASH_IOC_SET_TORCH_UI:
	case FLASH_IOC_SET_TORCH_RAW: {
		int max_raw = mt6360_max_torch_raw();
		int raw = clamp_t(int, fl_arg->arg, 0, max_raw);
		int duty;
		struct flashlight_device *fdev;

		if (cmd == FLASH_IOC_SET_TORCH_UI) {
			int ui_level = fl_arg->arg & 0xff;
			int pt_cap = (fl_arg->arg >> 8) & 0xff;

			if (channel != MT6360_CHANNEL_CH1 ||
			    ui_level < 0 || ui_level > 10 ||
			    (fl_arg->arg & ~0xffff))
				return -EINVAL;
			if (pt_cap > 0)
				max_raw = min_t(int, max_raw, pt_cap - 1);
			raw = mt6360_map_torch_ui_to_raw(ui_level, max_raw);
		}
		duty = min_t(int, raw >> 1, mt6360_max_torch_duty());

		mutex_lock(&mt6360_mutex);
		fdev = (channel == MT6360_CHANNEL_CH1) ?
			flashlight_dev_ch1 : flashlight_dev_ch2;
		if (!fdev) {
			mutex_unlock(&mt6360_mutex);
			return -ENODEV;
		}
		if ((mt6360_camera_channels | mt6360_disable_pending) &
		    BIT(channel)) {
			mutex_unlock(&mt6360_mutex);
			return -EBUSY;
		}
		if (channel == MT6360_CHANNEL_CH1) {
			int prev_pt_cap = mt6360_pt_cap_raw;

			if (cmd == FLASH_IOC_SET_TORCH_UI)
				mt6360_pt_cap_raw = max_raw;
			if (smart_torch && mt6360_torch_active) {
				u64 elapsed_ns = ktime_get_boot_ns() -
						 mt6360_enable_ns;
				/* Absorb SystemUI's upward saved-level restore once; never block dimming down. */
				if (mt6360_soft_start_active &&
				    !mt6360_soft_start_absorbed &&
				    raw > mt6360_target_raw &&
				    elapsed_ns < MT6360_SOFT_START_ABSORB_MS *
						 NSEC_PER_MSEC) {
					mt6360_soft_start_absorbed = true;
					mt6360_last_raw_ch1 = raw;
					mt6360_level_ch1 = duty;
					if (cmd == FLASH_IOC_SET_TORCH_UI)
						fl_arg->arg = mt6360_cur_raw;
					mutex_unlock(&mt6360_mutex);
					return 0;
				}
			}
			ret = mt6360_write_torch_ch1_locked(raw);
			if (ret) {
				mt6360_pt_cap_raw = prev_pt_cap;
			} else {
				mt6360_level_ch1 = duty;
				if (cmd == FLASH_IOC_SET_TORCH_UI)
					fl_arg->arg = mt6360_torch_active ?
						min(raw, min(mt6360_thermal_cap_raw, mt6360_pt_cap_raw)) :
						raw;
			}
		} else {
			ret = flashlight_set_torch_brightness(fdev, raw);
			if (!ret)
				mt6360_level_ch2 = duty;
		}
		mutex_unlock(&mt6360_mutex);
		return ret;
	}

	case FLASH_IOC_SET_SMART_TORCH:
		if (channel != MT6360_CHANNEL_CH1 ||
		    (fl_arg->arg != 0 && fl_arg->arg != 1))
			return -EINVAL;
		mutex_lock(&mt6360_mutex);
		ret = mt6360_set_smart_torch_locked(!!fl_arg->arg);
		mutex_unlock(&mt6360_mutex);
		return ret;

	default:
		pr_info("No such command and arg(%d): (%d, %d)\n",
				channel, _IOC_NR(cmd), (int)fl_arg->arg);
		return -ENOTTY;
	}

	return 0;
}

static int mt6360_open(void)
{
	/* Move to set driver for saving power */
	mutex_lock(&mt6360_mutex);
	fd_use_count++;
	pr_debug("open driver: %d\n", fd_use_count);
	mutex_unlock(&mt6360_mutex);
	return 0;
}

static int mt6360_release(void)
{
	/* Move to set driver for saving power */
	mutex_lock(&mt6360_mutex);
	fd_use_count--;
	pr_debug("close driver: %d\n", fd_use_count);
	if (!fd_use_count) {
		mt6360_camera_channels = 0;
		mt6360_cancel_camera_level_locked();
		if (!mt6360_disable_pending)
			mt6360_set_voltage_locked(false);
	}
	mutex_unlock(&mt6360_mutex);
	return 0;
}

static int mt6360_set_driver(int set)
{
	int ret = 0;

	/* set chip and usage count */
	mutex_lock(&mt6360_mutex);
	if (set) {
		if (!use_count)
			ret = mt6360_init();
		use_count++;
		pr_debug("Set driver: %d\n", use_count);
	} else {
		use_count--;
		if (!use_count)
			ret = mt6360_uninit();
		if (use_count < 0)
			use_count = 0;
		pr_debug("Unset driver: %d\n", use_count);
	}
	mutex_unlock(&mt6360_mutex);

	return ret;
}

static ssize_t mt6360_strobe_store(struct flashlight_arg arg)
{
	int ret, off_ret, release_ret, scenario;
	int coupling = arg.decouple ? FLASHLIGHT_SCENARIO_DECOUPLE :
				      FLASHLIGHT_SCENARIO_COUPLE;

	if (arg.channel < 0 || arg.channel >= MT6360_CHANNEL_NUM)
		return -EINVAL;
	mt6360_set_driver(1);
#ifdef OPLUS_FEATURE_CAMERA_COMMON
	scenario = Oplusflashlight_get_scenairo_custom(arg.decouple);
#else
	scenario = FLASHLIGHT_SCENARIO_CAMERA | coupling;
#endif
	ret = mt6360_set_scenario(arg.channel, scenario);
	if (!ret)
		ret = mt6360_set_timeout(arg.channel, 0);
	if (!ret)
		ret = mt6360_set_level(arg.channel, arg.level);
	if (!ret && arg.level >= 0) {
		ret = mt6360_operate(arg.channel, MT6360_ENABLE);
		if (!ret)
			msleep(arg.dur);
	}
	off_ret = mt6360_operate(arg.channel, MT6360_DISABLE);
	mt6360_set_scenario(arg.channel,
			    FLASHLIGHT_SCENARIO_FLASHLIGHT | coupling);
	release_ret = mt6360_set_driver(0);

	return ret ?: off_ret ?: release_ret;
}

static struct flashlight_operations mt6360_ops = {
	mt6360_open,
	mt6360_release,
	mt6360_ioctl,
	mt6360_strobe_store,
	mt6360_set_driver
};


/******************************************************************************
 * Platform device and driver
 *****************************************************************************/
static int mt6360_parse_dt(struct device *dev,
		struct mt6360_platform_data *pdata)
{
	struct device_node *np, *cnp;
	u32 decouple = 0;
	int i = 0;

	if (!dev || !dev->of_node || !pdata)
		return -ENODEV;

	np = dev->of_node;

	pdata->channel_num = of_get_child_count(np);
	if (!pdata->channel_num) {
		pr_info("Parse no dt, node.\n");
		return 0;
	}
	pr_info("Channel number(%d).\n", pdata->channel_num);

	if (of_property_read_u32(np, "decouple", &decouple))
		pr_info("Parse no dt, decouple.\n");

	pdata->dev_id = devm_kzalloc(dev,
			pdata->channel_num *
			sizeof(struct flashlight_device_id),
			GFP_KERNEL);
	if (!pdata->dev_id)
		return -ENOMEM;

	for_each_child_of_node(np, cnp) {
		if (of_property_read_u32(cnp, "type", &pdata->dev_id[i].type))
			goto err_node_put;
		if (of_property_read_u32(cnp, "ct", &pdata->dev_id[i].ct))
			goto err_node_put;
		if (of_property_read_u32(cnp, "part", &pdata->dev_id[i].part))
			goto err_node_put;
		snprintf(pdata->dev_id[i].name, FLASHLIGHT_NAME_SIZE,
				MT6360_NAME);
		pdata->dev_id[i].channel = i;
		pdata->dev_id[i].decouple = decouple;

		pr_info("Parse dt (type,ct,part,name,channel,decouple)=(%d,%d,%d,%s,%d,%d).\n",
				pdata->dev_id[i].type, pdata->dev_id[i].ct,
				pdata->dev_id[i].part, pdata->dev_id[i].name,
				pdata->dev_id[i].channel,
				pdata->dev_id[i].decouple);
		i++;
	}

	return 0;

err_node_put:
	of_node_put(cnp);
	return -EINVAL;
}

static int mt6360_probe(struct platform_device *pdev)
{
	struct mt6360_platform_data *pdata = dev_get_platdata(&pdev->dev);
	int ret;
	int i;

	pr_debug("Probe start.\n");

	/* parse dt */
	if (!pdata) {
		pdata = devm_kzalloc(&pdev->dev, sizeof(*pdata), GFP_KERNEL);
		if (!pdata)
			return -ENOMEM;
		pdev->dev.platform_data = pdata;
		ret = mt6360_parse_dt(&pdev->dev, pdata);
		if (ret)
			return ret;
	}

	/* init work queue */
	INIT_WORK(&mt6360_work_ch1, mt6360_work_disable_ch1);
	INIT_WORK(&mt6360_work_ch2, mt6360_work_disable_ch2);
	INIT_DELAYED_WORK(&mt6360_ramp_work, mt6360_ramp_work_fn);
	INIT_DELAYED_WORK(&mt6360_thermal_work, mt6360_thermal_work_fn);
	INIT_DELAYED_WORK(&mt6360_off_work, mt6360_off_work_fn);
	mutex_lock(&mt6360_mutex);
	mt6360_thermal_cap_raw = mt6360_max_torch_raw();
	mt6360_work_inited = true;
	mutex_unlock(&mt6360_mutex);

	/* init timer */
	hrtimer_init(&mt6360_timer_ch1, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	mt6360_timer_ch1.function = mt6360_timer_func_ch1;
	hrtimer_init(&mt6360_timer_ch2, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	mt6360_timer_ch2.function = mt6360_timer_func_ch2;
	mt6360_timeout_ms[MT6360_CHANNEL_CH1] = 600;
	mt6360_timeout_ms[MT6360_CHANNEL_CH2] = 600;

	/* clear attributes */
	use_count = 0;
	fd_use_count = 0;
	is_decrease_voltage = 0;

	/* get RTK flashlight handler */
	flashlight_dev_ch1 = find_flashlight_by_name(RT_FLED_DEVICE_CH1);
	if (!flashlight_dev_ch1) {
		pr_info("Failed to get ht flashlight device.\n");
		return -EFAULT;
	}
	flashlight_dev_ch2 = find_flashlight_by_name(RT_FLED_DEVICE_CH2);
	if (!flashlight_dev_ch2) {
		pr_info("Failed to get lt flashlight device.\n");
		return -EFAULT;
	}

	#ifdef OPLUS_FEATURE_CAMERA_COMMON
	/* setup strobe mode timeout */
	if(Oplusflashlight_set_strobe_timeout_custom(flashlight_dev_ch1, MT6360_HW_TIMEOUT) < 0)
		pr_info("Failed to set strobe timeout.\n");
	#else
	/* setup strobe mode timeout */
	if (flashlight_set_strobe_timeout(flashlight_dev_ch1,
				MT6360_HW_TIMEOUT, MT6360_HW_TIMEOUT + 200) < 0)
		pr_info("Failed to set strobe timeout.\n");
	#endif
#if !defined(CONFIG_MACH_MT6779)
	/* get charger consumer manager */
	flashlight_charger_consumer = charger_manager_get_by_name(
			&flashlight_dev_ch1->dev, CHARGER_SUPPLY_NAME);
	if (!flashlight_charger_consumer) {
		pr_info("Failed to get charger manager.\n");
		return -EFAULT;
	}
#endif
	/* register flashlight device */
	if (pdata->channel_num) {
		for (i = 0; i < pdata->channel_num; i++)
			if (flashlight_dev_register_by_device_id(
						&pdata->dev_id[i],
						&mt6360_ops))
				return -EFAULT;
	} else {
		if (flashlight_dev_register(MT6360_NAME, &mt6360_ops))
			return -EFAULT;
	}

	pr_debug("Probe done.\n");

	return 0;
}

static int mt6360_remove(struct platform_device *pdev)
{
	struct mt6360_platform_data *pdata = dev_get_platdata(&pdev->dev);
	int i;

	pr_debug("Remove start.\n");

	pdev->dev.platform_data = NULL;

	/* unregister flashlight device */
	if (pdata && pdata->channel_num)
		for (i = 0; i < pdata->channel_num; i++)
			flashlight_dev_unregister_by_device_id(
					&pdata->dev_id[i]);
	else
		flashlight_dev_unregister(MT6360_NAME);

	/* Stop timer callbacks before draining their work. */
	mutex_lock(&mt6360_mutex);
	mt6360_timer_cancel(MT6360_CHANNEL_CH1);
	mt6360_timer_cancel(MT6360_CHANNEL_CH2);
	if (mt6360_disable(MT6360_CHANNEL_ALL)) {
		pr_err("Failed to turn off LEDs during removal\n");
	} else {
		hf_manager_set_rear_als_blinded(false);
		mt6360_set_voltage_locked(false);
	}
	mt6360_disable_pending = 0;
	mt6360_torch_session_stop_locked();
	mutex_unlock(&mt6360_mutex);
	cancel_delayed_work_sync(&mt6360_ramp_work);
	cancel_delayed_work_sync(&mt6360_thermal_work);
	cancel_delayed_work_sync(&mt6360_off_work);
	flush_work(&mt6360_work_ch1);
	flush_work(&mt6360_work_ch2);

	/* clear RTK flashlight device */
	flashlight_dev_ch1 = NULL;
	flashlight_dev_ch2 = NULL;

	pr_debug("Remove done.\n");

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id mt6360_of_match[] = {
	{.compatible = MT6360_DTNAME},
	{},
};
MODULE_DEVICE_TABLE(of, mt6360_of_match);
#else
static struct platform_device mt6360_platform_device[] = {
	{
		.name = MT6360_NAME,
		.id = 0,
		.dev = {}
	},
	{}
};
MODULE_DEVICE_TABLE(platform, mt6360_platform_device);
#endif

static struct platform_driver mt6360_platform_driver = {
	.probe = mt6360_probe,
	.remove = mt6360_remove,
	.driver = {
		.name = MT6360_NAME,
		.owner = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = mt6360_of_match,
#endif
	},
};

static int __init flashlight_mt6360_init(void)
{
	int ret;

	pr_debug("Init start.\n");

#ifndef CONFIG_OF
	ret = platform_device_register(&mt6360_platform_device);
	if (ret) {
		pr_info("Failed to register platform device\n");
		return ret;
	}
#endif

	ret = platform_driver_register(&mt6360_platform_driver);
	if (ret) {
		pr_info("Failed to register platform driver\n");
		return ret;
	}

	pr_debug("Init done.\n");

	return 0;
}

static void __exit flashlight_mt6360_exit(void)
{
	pr_debug("Exit start.\n");

	platform_driver_unregister(&mt6360_platform_driver);

	pr_debug("Exit done.\n");
}

/* replace module_init() since conflict in kernel init process */
late_initcall(flashlight_mt6360_init);
module_exit(flashlight_mt6360_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Roger Wang <Roger-HY.Wang@mediatek.com>");
MODULE_DESCRIPTION("MTK Flashlight MT6360 Driver");

