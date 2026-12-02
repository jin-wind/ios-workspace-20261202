/* GD2 stock entries are WORD/WORD except the BYTE stream-on entry.
 * No burst coalescing: repeated 0x6f12 writes and delays retain vendor order. */
#ifndef ZIYI_FRONT_RX_WIRE_H
#define ZIYI_FRONT_RX_WIRE_H
#include <stdbool.h>
#include <stdint.h>
struct zfr_entry {
    uint16_t reg, value;
    uint8_t address_bytes, data_bytes;
    uint32_t delay_us;
};
static inline unsigned zfr_encode(const struct zfr_entry *e, uint8_t out[4])
{
    if (!e || !out || e->address_bytes != 2 ||
        (e->data_bytes != 1 && e->data_bytes != 2) ||
        (e->data_bytes == 1 && e->value > 255)) return 0;
    out[0] = (uint8_t)(e->reg >> 8); out[1] = (uint8_t)e->reg;
    if (e->data_bytes == 2) {
        out[2] = (uint8_t)(e->value >> 8); out[3] = (uint8_t)e->value;
    } else out[2] = (uint8_t)e->value;
    return 2 + e->data_bytes;
}
#endif
