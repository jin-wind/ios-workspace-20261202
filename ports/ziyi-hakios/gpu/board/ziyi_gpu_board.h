/* SPDX-License-Identifier: MIT
 * Data only; no register writes or platform initialization.
 * Saved ziyi live.dtb + MiCode ziyi-s-oss 24856283d18328b8473cd10991c15749b88d7bf9.
 * Reconciles the existing ziyi_g7_clock_profile.h, not a replacement driver.
 */
#ifndef ZIYI_GPU_BOARD_H
#define ZIYI_GPU_BOARD_H

#define ZIYI_GPU_CHIPID                 0x06060201u
#define ZIYI_GMU_CHIP_WORD              0x06062100u
#define ZIYI_GPU_GMEM_CATALOG_BYTES     0x00180000u
#define ZIYI_GPU_PRIM_FIFO_THRESHOLD    0x00300000u
#define ZIYI_GPU_GMU_CGC_MODE           0x00020200u
#define ZIYI_GPU_HIGHEST_BANK_BIT_DT     15u
#define ZIYI_GPU_HIGHEST_BANK_BIT_DDR4   14u
#define ZIYI_GPU_MIN_ACCESS_LENGTH      32u
#define ZIYI_GPU_UBWC_MODE              4u
#define ZIYI_GPU_GMU_FIRMWARE           "a662_gmu.bin"
#define ZIYI_GPU_SQE_FIRMWARE           "a660_sqe.fw"
#define ZIYI_GPU_ZAP_METADATA           "a662_zap.mdt"
#define ZIYI_GPU_ZAP_CODE               "a662_zap.b01"
#define ZIYI_GPU_ZAP_HASHES             "a662_zap.b02"
#define ZIYI_GPU_ZAP_PA                 0x8bb1a000ull
#define ZIYI_GPU_ZAP_RESERVATION_BYTES  0x2000u
#define ZIYI_GPU_ZAP_LOAD_SPAN          0x1000u
#define ZIYI_GPU_PAS_ID                 13u

#define ZIYI_GPU_PA                     0x03d00000ull
#define ZIYI_GPU_BYTES                  0x40000u
#define ZIYI_GPU_CX_DBGC_PA             0x03d61000ull
#define ZIYI_GPU_CX_DBGC_BYTES          0x800u
#define ZIYI_GMU_PA                     0x03d6a000ull
#define ZIYI_GMU_BYTES                  0x34000u
#define ZIYI_GPUCC_PA                   0x03d90000ull
#define ZIYI_GPUCC_BYTES                0xa000u
#define ZIYI_GPU_RSCC_PA                0x03de0000ull
#define ZIYI_GPU_RSCC_DT_BYTES          0x10000u
#define ZIYI_GPU_PDC_PA                 0x0b290000ull
#define ZIYI_GPU_PDC_BYTES              0x10000u
#define ZIYI_GPU_SMMU_PA                0x03da0000ull
#define ZIYI_GPU_SMMU_BYTES             0x20000u
#define ZIYI_GPU_SMMU_DT_HLOS_CB_COUNT  6u
#define ZIYI_GPU_SMMU_DT_HLOS_SMR_COUNT 6u
#define ZIYI_GPU_SMMU_STREAM_USER       0u
#define ZIYI_GPU_SMMU_STREAM_LPAC       1u
#define ZIYI_GPU_SMMU_STREAM_SECURE     2u
#define ZIYI_GPU_SMMU_STREAM_GMU        5u
#define ZIYI_GPU_SMMU_STREAM_MASK       0x400u
/* HLOS overrides are not hardware IDR counts. cx-v1 reports 7 CBs / 9 SMRs. */
#define ZIYI_GPU_SMMU_DT_ACTLR          0x32bu
#define ZIYI_GPU_IRQ_SPI                300u
#define ZIYI_GMU_HFI_IRQ_SPI            304u
#define ZIYI_GMU_IRQ_SPI                305u
#define ZIYI_GPU_CMD_DB_PA              0x80860000ull
#define ZIYI_GPU_CMD_DB_BYTES           0x20000u

#define ZIYI_GCC_PA                     0x00100000ull
#define ZIYI_GCC_DT_BYTES               0x1f4200u
/* Map only needed pages; this is a span lower bound, not a request to map all GCC. */
#define ZIYI_GCC_GPU_REQUIRED_END        0x81158u
#define ZIYI_GCC_PLL_VOTE                0x62000u
#define ZIYI_GCC_GPU_CFG_AHB             0x81004u
#define ZIYI_GCC_QMIP_GPU_AHB            0x81008u
#define ZIYI_GCC_GPU_MEMNOC              0x81010u
#define ZIYI_GCC_GPU_SNOC_DVM            0x81018u
#define ZIYI_GCC_DDRSS_GPU_AXI           0x81154u
#define ZIYI_GPUCC_PLL0_MODE             0x0000u
#define ZIYI_GPUCC_PLL1_MODE             0x1000u
/* LUCID_EVO: L is +0x10, not donor PLL mode+4. Do not reuse donor PLL config. */
#define ZIYI_GPUCC_CXO_AON               0x9004u
#define ZIYI_GPUCC_DEMET                 0x900cu
#define ZIYI_GPUCC_XO_RCGR               0x9010u
#define ZIYI_GPUCC_GX_RESET              0x9058u
#define ZIYI_GPUCC_GX_GDSCR              0x905cu
#define ZIYI_GPUCC_CX_GDSCR              0x9108u
#define ZIYI_GPUCC_AHB                   0x911cu
#define ZIYI_GPUCC_CX_SNOC_DVM           0x9130u
#define ZIYI_GPUCC_SLEEP                 0x9134u
#define ZIYI_GPUCC_CX_GMU                0x913cu
#define ZIYI_GPUCC_CX_GMU_SLEEP_MASK     0xf0u
#define ZIYI_GPUCC_CXO                   0x9144u
#define ZIYI_GPUCC_HUB_CX_INT            0x9148u
#define ZIYI_GPUCC_CX_FF                 0x914cu
#define ZIYI_GPUCC_MEMNOC_GFX            0x9150u
#define ZIYI_GPUCC_GMU_RCGR              0x9318u
#define ZIYI_GPUCC_GX_ACD_RESET          0x9358u
#define ZIYI_GPUCC_HUB_AON               0x93e8u
#define ZIYI_GPUCC_HUB_RCGR              0x93ecu
#define ZIYI_GPUCC_HUB_CX_INT_DIV        0x942cu
#define ZIYI_GPUCC_HUB_AHB_DIV           0x9430u
#define ZIYI_GPUCC_GX_DOMAIN_MISC        0x9504u
#define ZIYI_GPUCC_CX_HW_CTRL            0x953cu
#define ZIYI_GPUCC_GX_ACD_IROOT_RESET    0x958cu
#define ZIYI_GPUCC_SMMU_VOTE             0x7000u
#define ZIYI_GPUCC_GMU_200MHZ_CFG        0x602u
#define ZIYI_GPUCC_HUB_150MHZ_CFG        0x603u
/* A662 alone: GBIF_CX_CONFIG RMW mask 0x3c0, value 0x140 (vendor a6xx_start). */
#define ZIYI_GPU_GBIF_CX_CONFIG_MASK     0x3c0u
#define ZIYI_GPU_GBIF_CX_CONFIG_VALUE    0x140u

#endif
