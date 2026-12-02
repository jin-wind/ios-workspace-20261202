/* ziyi / A662 (Adreno 644), not redwood / A635 (642L).
 * MiCode 24856283d18328b8473cd10991c15749b88d7bf9 + saved live DT.
 * Host-prepared constants; these do not imply native step17/20 success.
 */
#ifndef ZIYI_A662_CORE_H
#define ZIYI_A662_CORE_H

#define ZIYI_A662_CHIP_ID             0x06060201ull
#define ZIYI_A662_GMU_CHIP_ID         0x06062100u
#define ZIYI_A662_GMEM_BASE           0ull
#define ZIYI_A662_GMEM_SIZE           0x180000ull
#define ZIYI_A662_CORE_KHZ            230000u
#define ZIYI_A662_GX_LEVEL            56u  /* RPMH_REGULATOR_LEVEL_LOW_SVS_D1 */
#define ZIYI_A662_CX_LEVEL            64u  /* DT qcom,cx-level, not GX level */
#define ZIYI_A662_DDR_TYPE            7u
/* a6xx_init overrides the core's/DT's 15 on A662 + DDR type 7. */
#define ZIYI_A662_HIGHEST_BANK_BIT    14u
/* UBWC4: level 1 off, levels 2+3 on; 8-channel macrotiling. */
#define ZIYI_A662_UBWC_SWIZZLE        6u
#define ZIYI_A662_MACROTILE_MODE      1u
#define ZIYI_A662_RB_NC_MODE          0x00000812u
#define ZIYI_A662_TPL1_NC_MODE        0x00000002u
#define ZIYI_A662_SP_NC_MODE          0x00000022u
#define ZIYI_A662_UCHE_MODE           0x00200000u
#define ZIYI_A662_PC_DBG_ECO          0x00300200u
#define ZIYI_A662_HANG_INT            0x4003ffffu

#endif
