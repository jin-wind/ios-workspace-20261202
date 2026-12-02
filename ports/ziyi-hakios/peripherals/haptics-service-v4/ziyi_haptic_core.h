/* ziyi-only haptic bring-up. Register facts: pinned MiCode aw_haptic/aw8622x/aw8624.
 * Transport and PCM endpoint reuse HakiOS 8851317 (APSL-2.0); no donor board values.
 */
#ifndef ZIYI_HAPTIC_CORE_H
#define ZIYI_HAPTIC_CORE_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum zh_chip { ZH_UNKNOWN, ZH_AW8624, ZH_AW86224_5, ZH_AW86223 };
enum zh_error { ZH_OK, ZH_IO, ZH_ID, ZH_FIRMWARE, ZH_VERIFY, ZH_FAULT, ZH_TIMEOUT, ZH_POLICY };
#define ZH_MAX_MS 100u
#define ZH_GAIN_CAP 0x20u
struct zh_io {
    void *ctx;
    bool (*read)(void *, uint8_t, uint8_t, uint8_t *, unsigned);
    bool (*write)(void *, uint8_t, uint8_t, const uint8_t *, unsigned);
    void (*wait_ms)(void *, unsigned);
    uint64_t (*now_ms)(void *);
    void (*kill)(void *); /* assert this device's reset, never a power/reset controller */
    void (*log)(void *, const char *, uint32_t, uint32_t);
};
struct zh_device {
    struct zh_io io;
    enum zh_chip chip;
    enum zh_error error;
    uint8_t address, id, efuse, gain;
    uint32_t states_seen;
    unsigned wave_count;
    uint64_t started_ms;
    bool may_write, ready, active_seen;
};
bool zh_probe(struct zh_device *);
const char *zh_firmware_name(const struct zh_device *);
bool zh_validate_firmware(const struct zh_device *, const uint8_t *, size_t);
bool zh_prepare(struct zh_device *, const uint8_t *, size_t);
bool zh_start(struct zh_device *, unsigned waveform, bool loop, uint8_t gain);
bool zh_stop(struct zh_device *);
bool zh_poll(struct zh_device *, uint8_t *state);
bool zh_play_once(struct zh_device *, unsigned waveform);
#endif
