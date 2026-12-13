#include "eeprom_recovery_auth.h"

#include <string.h>

eeprom_recovery_decision_t eeprom_recovery_authorize(
    eeprom_recovery_auth_t *auth, eeprom_recovery_command_t command,
    const char *value, uint32_t now_ms) {
    if (!auth) return EEPROM_RECOVERY_REJECTED;
    if (command == EEPROM_RECOVERY_GET) return EEPROM_RECOVERY_QUERY;
    if (command == EEPROM_RECOVERY_SET) {
        if (!value || strcmp(value, EEPROM_RECOVERY_CONFIRM_TOKEN) != 0) {
            auth->pending = false;
            return EEPROM_RECOVERY_REJECTED;
        }
        auth->expires_at = now_ms + EEPROM_RECOVERY_CONFIRM_MS;
        auth->pending = true;
        return EEPROM_RECOVERY_ARMED;
    }
    if (command != EEPROM_RECOVERY_EXEC) return EEPROM_RECOVERY_REJECTED;

    const bool authorized = auth->pending
        && (int32_t)(auth->expires_at - now_ms) >= 0;
    auth->pending = false;
    return authorized ? EEPROM_RECOVERY_EXECUTE : EEPROM_RECOVERY_REJECTED;
}
