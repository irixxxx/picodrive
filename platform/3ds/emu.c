/*
 * PicoDrive 3DS frontend: the generic frontend code with 3DS defaults
 *
 * This work is licensed under the terms of MAME license.
 * See COPYING file in the top-level directory.
 */

#define pemu_prep_defconfig linux_pemu_prep_defconfig
#define pemu_validate_config linux_pemu_validate_config
#include "../linux/emu.c"
#undef pemu_prep_defconfig
#undef pemu_validate_config

#include "plat_3ds.h"

void pemu_prep_defconfig(void)
{
	linux_pemu_prep_defconfig();
	// scaled to the screen height with a 4:3 aspect, filtered by the gpu
	defaultConfig.scaling = EOPT_SCALE_HW;
	defaultConfig.vscaling = EOPT_SCALE_HW;
	defaultConfig.filter = EOPT_FILTER_BILINEAR;
}

void pemu_validate_config(void)
{
	linux_pemu_validate_config();
	if (!ctr_can_drc)
		PicoIn.opt &= ~POPT_EN_DRC;
}
