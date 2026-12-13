#include "eeprom_format_recovery.h"

eeprom_format_recovery_result_t eeprom_format_recovery_run(
    void *context, uint16_t expected_cookie, eeprom_format_fn format,
    eeprom_format_write_fn write_cookie, eeprom_format_read_fn read_cookie) {
    eeprom_format_recovery_result_t result = {
        EEPROM_FORMAT_RECOVERY_FORMAT_ERROR, 0xFFFFU, 0xFFFFU, 0xFFFFU, 0xFFFFU
    };
    if (!format || !write_cookie || !read_cookie) return result;

    result.format_rc = format(context);
    if (result.format_rc != 0U) {
        result.status = EEPROM_FORMAT_RECOVERY_FORMAT_ERROR;
        return result;
    }
    result.cookie_write_rc = write_cookie(context, expected_cookie);
    if (result.cookie_write_rc != 0U) {
        result.status = EEPROM_FORMAT_RECOVERY_COOKIE_WRITE_ERROR;
        return result;
    }
    result.cookie_read_rc = read_cookie(context, &result.cookie_value);
    if (result.cookie_read_rc != 0U) {
        result.status = EEPROM_FORMAT_RECOVERY_COOKIE_READ_ERROR;
        return result;
    }
    if (result.cookie_value != expected_cookie) {
        result.status = EEPROM_FORMAT_RECOVERY_COOKIE_VERIFY_ERROR;
        return result;
    }
    result.status = EEPROM_FORMAT_RECOVERY_OK;
    return result;
}
