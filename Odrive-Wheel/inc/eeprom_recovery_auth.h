#ifndef EEPROM_RECOVERY_AUTH_H_
#define EEPROM_RECOVERY_AUTH_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EEPROM_RECOVERY_CONFIRM_TOKEN "ERASE"
#define EEPROM_RECOVERY_CONFIRM_MS 30000U

typedef enum {
    EEPROM_RECOVERY_GET = 0,
    EEPROM_RECOVERY_SET,
    EEPROM_RECOVERY_EXEC
} eeprom_recovery_command_t;

typedef enum {
    EEPROM_RECOVERY_QUERY = 0,
    EEPROM_RECOVERY_ARMED,
    EEPROM_RECOVERY_EXECUTE,
    EEPROM_RECOVERY_REJECTED
} eeprom_recovery_decision_t;

typedef struct {
    bool pending;
    uint32_t expires_at;
} eeprom_recovery_auth_t;

eeprom_recovery_decision_t eeprom_recovery_authorize(
    eeprom_recovery_auth_t *auth, eeprom_recovery_command_t command,
    const char *value, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif
