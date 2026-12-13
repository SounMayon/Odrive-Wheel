#ifndef EEPROM_BOOT_POLICY_H_
#define EEPROM_BOOT_POLICY_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EEPROM_BOOT_COOKIE_V4 0x0004U
#define EEPROM_BOOT_COOKIE_PATCHED_V5 0x0005U
#define EEPROM_BOOT_STATUS_ERASED 0xFFFFU
#define EEPROM_BOOT_STATUS_RECEIVE 0xEEEEU
#define EEPROM_BOOT_STATUS_VALID 0x0000U
#define EEPROM_BOOT_READ_OK 0U
#define EEPROM_BOOT_READ_NOT_FOUND 1U

typedef enum {
    EEPROM_BOOT_READY_V4 = 0,
    EEPROM_BOOT_FORMATTED_BLANK,
    EEPROM_BOOT_MIGRATED_V5,
    EEPROM_BOOT_PAGE_READ_ERROR,
    EEPROM_BOOT_PAGE_SCAN_ERROR,
    EEPROM_BOOT_FLASH_UNLOCK_ERROR,
    EEPROM_BOOT_FLASH_LOCK_ERROR,
    EEPROM_BOOT_PAGE_STATE_UNSAFE,
    EEPROM_BOOT_INIT_ERROR,
    EEPROM_BOOT_FORMAT_ERROR,
    EEPROM_BOOT_COOKIE_READ_ERROR,
    EEPROM_BOOT_COOKIE_MISSING_WITH_DATA,
    EEPROM_BOOT_COOKIE_WRITE_ERROR,
    EEPROM_BOOT_COOKIE_VERIFY_ERROR,
    EEPROM_BOOT_UNKNOWN_COOKIE,
    EEPROM_BOOT_MIGRATION_ERROR
} eeprom_boot_status_t;

typedef struct {
    eeprom_boot_status_t status;
    uint16_t page0_status;
    uint16_t page1_status;
    uint16_t init_rc;
    uint16_t format_rc;
    uint16_t cookie_read_rc;
    uint16_t cookie_value;
    uint16_t cookie_write_rc;
} eeprom_boot_result_t;

typedef struct {
    void *context;
    int (*read_page_headers)(void *context, uint16_t *page0, uint16_t *page1);
    /* Return 1 when true, 0 when false, and -1 when the scan itself failed. */
    int (*pages_fully_erased)(void *context);
    int (*records_empty)(void *context);
    uint16_t (*init_recoverable)(void *context);
    uint16_t (*format_verified_blank)(void *context);
    uint16_t (*read_cookie)(void *context, uint16_t *cookie);
    uint16_t (*write_cookie)(void *context, uint16_t cookie);
    int (*migrate_patched_v5)(void *context);
} eeprom_boot_ops_t;

eeprom_boot_result_t eeprom_boot_run(const eeprom_boot_ops_t *ops);
const char *eeprom_boot_status_name(eeprom_boot_status_t status);

#ifdef __cplusplus
}
#endif

#endif
