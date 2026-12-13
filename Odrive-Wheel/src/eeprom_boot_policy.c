#include "eeprom_boot_policy.h"

static int recoverable_page_pair(uint16_t page0, uint16_t page1) {
    if (page0 == EEPROM_BOOT_STATUS_ERASED) {
        return page1 == EEPROM_BOOT_STATUS_VALID
            || page1 == EEPROM_BOOT_STATUS_RECEIVE;
    }
    if (page0 == EEPROM_BOOT_STATUS_RECEIVE) {
        return page1 == EEPROM_BOOT_STATUS_VALID
            || page1 == EEPROM_BOOT_STATUS_ERASED;
    }
    if (page0 == EEPROM_BOOT_STATUS_VALID) {
        return page1 == EEPROM_BOOT_STATUS_ERASED
            || page1 == EEPROM_BOOT_STATUS_RECEIVE;
    }
    return 0;
}

static eeprom_boot_result_t result_with(eeprom_boot_result_t result,
                                       eeprom_boot_status_t status) {
    result.status = status;
    return result;
}

eeprom_boot_result_t eeprom_boot_run(const eeprom_boot_ops_t *ops) {
    eeprom_boot_result_t result = {
        EEPROM_BOOT_PAGE_READ_ERROR,
        EEPROM_BOOT_STATUS_ERASED,
        EEPROM_BOOT_STATUS_ERASED,
        0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU
    };
    if (!ops || !ops->read_page_headers || !ops->pages_fully_erased
        || !ops->records_empty || !ops->init_recoverable
        || !ops->format_verified_blank || !ops->read_cookie
        || !ops->write_cookie || !ops->migrate_patched_v5) {
        return result;
    }

    if (ops->read_page_headers(ops->context, &result.page0_status,
                               &result.page1_status) != 0) {
        return result_with(result, EEPROM_BOOT_PAGE_READ_ERROR);
    }

    const bool both_erased = result.page0_status == EEPROM_BOOT_STATUS_ERASED
                          && result.page1_status == EEPROM_BOOT_STATUS_ERASED;
    if (both_erased) {
        const int scan = ops->pages_fully_erased(ops->context);
        if (scan < 0) return result_with(result, EEPROM_BOOT_PAGE_SCAN_ERROR);
        if (scan == 0) return result_with(result, EEPROM_BOOT_PAGE_STATE_UNSAFE);

        result.format_rc = ops->format_verified_blank(ops->context);
        if (result.format_rc != 0) {
            return result_with(result, EEPROM_BOOT_FORMAT_ERROR);
        }
    } else {
        if (!recoverable_page_pair(result.page0_status, result.page1_status)) {
            return result_with(result, EEPROM_BOOT_PAGE_STATE_UNSAFE);
        }
        result.init_rc = ops->init_recoverable(ops->context);
        if (result.init_rc != 0) {
            return result_with(result, EEPROM_BOOT_INIT_ERROR);
        }
    }

    result.cookie_value = 0xFFFFU;
    result.cookie_read_rc = ops->read_cookie(ops->context,
                                              &result.cookie_value);
    if (result.cookie_read_rc == EEPROM_BOOT_READ_OK) {
        if (result.cookie_value == EEPROM_BOOT_COOKIE_V4) {
            return result_with(result, EEPROM_BOOT_READY_V4);
        }
        if (result.cookie_value == EEPROM_BOOT_COOKIE_PATCHED_V5) {
            if (!ops->migrate_patched_v5(ops->context)) {
                return result_with(result, EEPROM_BOOT_MIGRATION_ERROR);
            }
            result.cookie_value = 0xFFFFU;
            result.cookie_read_rc = ops->read_cookie(ops->context,
                                                      &result.cookie_value);
            if (result.cookie_read_rc != EEPROM_BOOT_READ_OK
                || result.cookie_value != EEPROM_BOOT_COOKIE_V4) {
                return result_with(result, EEPROM_BOOT_COOKIE_VERIFY_ERROR);
            }
            return result_with(result, EEPROM_BOOT_MIGRATED_V5);
        }
        return result_with(result, EEPROM_BOOT_UNKNOWN_COOKIE);
    }

    if (result.cookie_read_rc != EEPROM_BOOT_READ_NOT_FOUND) {
        return result_with(result, EEPROM_BOOT_COOKIE_READ_ERROR);
    }

    const int empty = ops->records_empty(ops->context);
    if (empty < 0) return result_with(result, EEPROM_BOOT_PAGE_SCAN_ERROR);
    if (empty == 0) {
        return result_with(result, EEPROM_BOOT_COOKIE_MISSING_WITH_DATA);
    }

    result.cookie_write_rc = ops->write_cookie(ops->context,
                                                EEPROM_BOOT_COOKIE_V4);
    if (result.cookie_write_rc != 0) {
        return result_with(result, EEPROM_BOOT_COOKIE_WRITE_ERROR);
    }
    result.cookie_value = 0xFFFFU;
    result.cookie_read_rc = ops->read_cookie(ops->context,
                                              &result.cookie_value);
    if (result.cookie_read_rc != EEPROM_BOOT_READ_OK
        || result.cookie_value != EEPROM_BOOT_COOKIE_V4) {
        return result_with(result, EEPROM_BOOT_COOKIE_VERIFY_ERROR);
    }
    return result_with(result, EEPROM_BOOT_FORMATTED_BLANK);
}

const char *eeprom_boot_status_name(eeprom_boot_status_t status) {
    switch (status) {
        case EEPROM_BOOT_READY_V4: return "ready-v4";
        case EEPROM_BOOT_FORMATTED_BLANK: return "initialized-blank";
        case EEPROM_BOOT_MIGRATED_V5: return "migrated-v5";
        case EEPROM_BOOT_PAGE_READ_ERROR: return "page-read-error";
        case EEPROM_BOOT_PAGE_SCAN_ERROR: return "page-scan-error";
        case EEPROM_BOOT_FLASH_UNLOCK_ERROR: return "flash-unlock-error";
        case EEPROM_BOOT_FLASH_LOCK_ERROR: return "flash-lock-error";
        case EEPROM_BOOT_PAGE_STATE_UNSAFE: return "unsafe-page-state";
        case EEPROM_BOOT_INIT_ERROR: return "init-error";
        case EEPROM_BOOT_FORMAT_ERROR: return "format-error";
        case EEPROM_BOOT_COOKIE_READ_ERROR: return "cookie-read-error";
        case EEPROM_BOOT_COOKIE_MISSING_WITH_DATA: return "cookie-missing-data";
        case EEPROM_BOOT_COOKIE_WRITE_ERROR: return "cookie-write-error";
        case EEPROM_BOOT_COOKIE_VERIFY_ERROR: return "cookie-verify-error";
        case EEPROM_BOOT_UNKNOWN_COOKIE: return "unknown-cookie";
        case EEPROM_BOOT_MIGRATION_ERROR: return "migration-error";
    }
    return "invalid-status";
}
