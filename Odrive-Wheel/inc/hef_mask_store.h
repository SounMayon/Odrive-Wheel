#ifndef HEF_MASK_STORE_H_
#define HEF_MASK_STORE_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*hef_mask_read_fn)(void *context, uint16_t address, uint16_t *value);
typedef int (*hef_mask_write_fn)(void *context, uint16_t address, uint16_t value);

typedef enum {
    HEF_MASK_STORE_OK = 0,
    HEF_MASK_STORE_LEGACY = 1,
    HEF_MASK_STORE_DEFAULT = 2,
    HEF_MASK_STORE_IO_ERROR = -1,
    HEF_MASK_STORE_CORRUPT = -2,
    HEF_MASK_STORE_WRITE_ERROR = -3,
    HEF_MASK_STORE_VERIFY_ERROR = -4
} hef_mask_store_status_t;

hef_mask_store_status_t hef_mask_store_load(
    hef_mask_read_fn read_value, void *context, bool legacy_valid,
    uint32_t legacy_mask, uint32_t *mask_out);

hef_mask_store_status_t hef_mask_store_save(
    hef_mask_read_fn read_value, hef_mask_write_fn write_value,
    void *context, bool legacy_valid, uint32_t legacy_mask,
    uint32_t new_mask, unsigned *writes_out);

uint16_t hef_mask_store_crc(uint32_t mask);

#ifdef __cplusplus
}
#endif

#endif
