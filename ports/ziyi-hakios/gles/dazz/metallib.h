#ifndef DAZZ_METALLIB_H
#define DAZZ_METALLIB_H
#include <stddef.h>
#include <stdint.h>
/* Pure bounds-checked parser. Does not execute or translate any AIR. */
int dazz_mtlb_entry(const void *data, size_t size, const char *name,
                   uint8_t *kind, uint8_t *type, char *error, size_t error_size);
#endif
