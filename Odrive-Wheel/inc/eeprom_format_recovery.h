#ifndef EEPROM_FORMAT_RECOVERY_H_
#define EEPROM_FORMAT_RECOVERY_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint16_t (*eeprom_format_fn)(void *context);
typedef uint16_t (*eeprom_format_write_fn)(void *context, uint16_t cookie);
typedef uint16_t (*eeprom_format_read_fn)(void *context, uint16_t *cookie);

typedef enum {
    EEPROM_FORMAT_RECOVERY_OK = 0,
    EEPROM_FORMAT_RECOVERY_FORMAT_ERROR,
    EEPROM_FORMAT_RECOVERY_COOKIE_WRITE_ERROR,
    EEPROM_FORMAT_RECOVERY_COOKIE_READ_ERROR,
    EEPROM_FORMAT_RECOVERY_COOKIE_VERIFY_ERROR
} eeprom_format_recovery_status_t;

typedef struct {
    eeprom_format_recovery_status_t status;
    uint16_t format_rc;
    uint16_t cookie_write_rc;
    uint16_t cookie_read_rc;
    uint16_t cookie_value;
} eeprom_format_recovery_result_t;

eeprom_format_recovery_result_t eeprom_format_recovery_run(
    void *context, uint16_t expected_cookie, eeprom_format_fn format,
    eeprom_format_write_fn write_cookie, eeprom_format_read_fn read_cookie);

#ifdef __cplusplus
}
#endif

#endif
