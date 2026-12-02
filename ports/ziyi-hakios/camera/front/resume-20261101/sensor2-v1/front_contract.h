/* GD2SM03 stock res4, not Sony metadata. Generated/source-checked values are
 * recorded by inspect_contract.py; the optional gain plugin is a separate input.
 * No guessed gain curve is admitted when the stock plugin has not been retained. */
#ifndef ZIYI_FRONT_CONTRACT_H
#define ZIYI_FRONT_CONTRACT_H
#include <stdint.h>
#include <stdbool.h>
#define ZFS_WIDTH 1632u
#define ZFS_HEIGHT 916u
#define ZFS_STRIDE 2048u
#define ZFS_FLL_MIN 1654u
#define ZFS_FLL_MAX 65535u
#define ZFS_LINES_MIN 6u
#define ZFS_MARGIN 20u
#define ZFS_BLACK 64u
#define ZFS_BAYER 1u /* module GRBG -> HAKIOS GRBG, no orientation override */
/* Nominal stock res4 120.23fps & FLL1654, NOT a measured or forced frame rate. */
#define ZFS_LINE_NS 5029u
#define ZFS_UPDATE_DELAY_FRAMES 2u /* typed delayInfo: linecount/gain/FLL each2 */
#define ZFS_FSR_FAULTS 0xc00001feu /* actual pinned arm-smmu.h, not raw FSR==0 */

/* Filled ONLY from the actual retained GD2SM03 CalculateExposure/FillExposure
 * implementation. .bin realToRegGain/regToRealGain are empty; HAL fallback is
 * Sony's 512/(512-code), NOT an acceptable substitute for this sensor. */
#define ZFS_GAIN_ALGO_READY 0
#define ZFS_GAIN_UNITY 0u
#define ZFS_GAIN_MAX 0u
static inline bool zfs_gain_to_reg(uint32_t gain,uint16_t *reg,uint32_t *actual)
{ (void)gain;(void)reg;(void)actual;return false; }
static inline bool zfs_gain_from_reg(uint16_t reg,uint32_t *gain)
{ (void)reg;(void)gain;return false; }

struct zfs_controls {uint32_t lines,gain,fll;uint16_t reg_gain;};
static inline bool zfs_controls_make(struct zfs_controls *c,uint32_t lines,uint32_t gain,uint32_t fll)
{
    if (!c || !ZFS_GAIN_ALGO_READY) return false;
    if (lines<ZFS_LINES_MIN) lines=ZFS_LINES_MIN;
    if (lines>ZFS_FLL_MAX-ZFS_MARGIN) lines=ZFS_FLL_MAX-ZFS_MARGIN;
    if (!fll) fll=lines+ZFS_MARGIN>ZFS_FLL_MIN?lines+ZFS_MARGIN:ZFS_FLL_MIN;
    if (fll<ZFS_FLL_MIN) fll=ZFS_FLL_MIN;
    if (fll>ZFS_FLL_MAX) fll=ZFS_FLL_MAX;
    if (lines>fll-ZFS_MARGIN) lines=fll-ZFS_MARGIN;
    uint16_t code;uint32_t actual;
    if (!zfs_gain_to_reg(gain,&code,&actual)) return false;
    *c=(struct zfs_controls){lines,actual,fll,code};return true;
}
#endif
