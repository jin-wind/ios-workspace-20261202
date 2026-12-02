/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ZIYI_GENI_REGS_H
#define ZIYI_GENI_REGS_H
/* MiCode 24856283: gcc-diwali.c, msm-geni-se.h, i2c-msm-geni.c.
 * GCC window starts at GCC + 0x28000; VOTE at GCC + 0x60000.
 * All mapped windows exactly 16 KiB; accesses only the offsets listed here. */
#define ZG_GCC_PA 0x00128000u
#define ZG_VOTE_PA 0x00160000u
#define ZG_GPIO_PA 0x0f130000u
#define ZG_SE_PA 0x00a90000u
#define ZG_MAP_SIZE 0x4000u
#define G_M_AHB 0x004u
#define G_S_AHB 0x008u
#define G_SE 0x4dcu
#define G_CMD 0x4e4u
#define G_CFG 0x4e8u
#define G_DFS 0x4f8u
#define G_PERF(i) (0x500u + 4u*(i))
#define G_VOTE 0x2008u
#define V_AHB ((1u<<20)|(1u<<21))
#define V_SE (1u<<26)
#define V_OWN (V_AHB|V_SE)
#define CLK_OFF (1u<<31)
#define CFG_MASK 0x371fu
#define CFG_XO 1u /* F(19200000, P_BI_TCXO, 1, 0, 0) => HID=1 */
#define P_CFG(i) (0x1000u*(i))
#define P_IO(i) (P_CFG(i)+4u)
#define P_MASK 0x3ffu /* pull, mux, drive, OE; never touch egpio or IO latch */
#define P_ACTIVE 7u /* mux1, 2 mA, pull-up, OE=0 */
#define S_OUT 0x024u
#define S_CGC 0x028u
#define S_STATUS 0x040u
#define S_MCLK 0x048u
#define S_FIFO_DISABLE 0x064u
#define S_FW 0x068u
#define S_FW_S 0x06cu
#define S_CLK_SEL 0x07cu
#define S_NOISE 0x234u
#define S_BYTE 0x254u
#define S_DMA 0x258u
#define S_TX_PACK0 0x260u
#define S_TX_PACK1 0x264u
#define S_TX_LEN 0x26cu
#define S_RX_LEN 0x270u
#define S_SCL 0x278u
#define S_RX_PACK0 0x284u
#define S_RX_PACK1 0x288u
#define S_CMD 0x600u
#define S_CTRL 0x604u
#define S_IRQ 0x610u
#define S_IRQ_EN 0x614u
#define S_CLEAR 0x618u
#define S_S_IRQ 0x640u
#define S_S_CLEAR 0x648u
#define S_RX_EVENTS ((1u<<26)|(1u<<27))
#define M_RX_NOTIFY (1u<<7)
#define ACK_EVENTS (EVENTS|M_RX_NOTIFY)
#define S_TX 0x700u
#define S_RX 0x780u
#define S_TX_COUNT 0x800u
#define S_RX_COUNT 0x804u
#define S_TX_WM 0x80cu
#define S_RX_WM 0x810u
#define S_RX_RFR 0x814u
#define S_IOS 0x908u
#define S_GSI 0xe18u
#define S_TOP_IRQ 0xe1cu
#define S_HW_TX 0xe24u
#define S_HW_RX 0xe28u
#define ACTIVE 0x1001u
#define TX_COUNT 0x0fffffffu
#define RX_COUNT 0x01ffffffu
#define DONE 1u
#define CANCEL (1u<<4)
#define ABORT (1u<<5)
#define NACK (1u<<10)
#define PROTO (1u<<12)
#define ARB (1u<<13)
#define ERRORS (0x3eu | (0x3fu<<9) | (3u<<24) | (3u<<28))
#define WATERMARKS ((3u<<26)|(1u<<30))
#define EVENTS (DONE|ERRORS|WATERMARKS)
#define PACK0 0x0007f8feu
#define PACK1 0x000ffefeu
#define STOCK_MCLK 0x21u /* 19.2 MHz / 2 */
#define STOCK_SCL ((7u<<20)|(10u<<10)|24u) /* 400 kHz stock default */
#endif
