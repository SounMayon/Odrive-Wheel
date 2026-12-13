#ifndef EFFECTS_FLASH_STORE_H_
#define EFFECTS_FLASH_STORE_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t address;
    uint16_t value;
} effects_flash_item_t;

typedef int (*effects_flash_write_fn)(void *context, uint16_t address,
                                      uint16_t value);

typedef struct {
    unsigned writes;
    unsigned errors;
} effects_flash_result_t;

effects_flash_result_t effects_flash_store_write(
    const effects_flash_item_t *items, unsigned count,
    effects_flash_write_fn write_value, void *context);

#ifdef __cplusplus
}
#endif

#endif
