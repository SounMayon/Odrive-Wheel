#ifndef HEF_EEPROM_MIGRATION_H_
#define HEF_EEPROM_MIGRATION_H_

#include <stdbool.h>
#include <stdint.h>

typedef bool (*hef_ee_read_fn)(void *context, uint16_t address, uint16_t *value);
typedef bool (*hef_ee_write_fn)(void *context, uint16_t address, uint16_t value);

#define HEF_EE_MIGRATION_IN_PROGRESS 0x4021U

#ifdef __cplusplus
extern "C" {
#endif

// Move the ADDD-Patched v5 button mask away from EAGABRIEL's motor controls.
// The writes are ordered and restartable; false means the caller must keep
// motor arming inhibited and retry on the next boot.
bool hef_eeprom_migrate_patched_v5(void *context,
                                  hef_ee_read_fn read_value,
                                  hef_ee_write_fn write_value);

#ifdef __cplusplus
}
#endif

#endif
