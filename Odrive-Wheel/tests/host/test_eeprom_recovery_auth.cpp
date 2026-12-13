#include "eeprom_recovery_auth.h"

#include <cassert>

int main() {
    eeprom_recovery_auth_t auth{};
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_GET, nullptr, 1)
           == EEPROM_RECOVERY_QUERY);
    assert(!auth.pending);
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_EXEC, nullptr, 2)
           == EEPROM_RECOVERY_REJECTED);
    assert(!auth.pending);

    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_SET, "erase", 10)
           == EEPROM_RECOVERY_REJECTED);
    assert(!auth.pending);
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_SET,
                                    EEPROM_RECOVERY_CONFIRM_TOKEN, 100)
           == EEPROM_RECOVERY_ARMED);
    assert(auth.pending);
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_GET, nullptr, 101)
           == EEPROM_RECOVERY_QUERY);
    assert(auth.pending);
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_EXEC, nullptr,
                                    100 + EEPROM_RECOVERY_CONFIRM_MS)
           == EEPROM_RECOVERY_EXECUTE);
    assert(!auth.pending);
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_EXEC, nullptr,
                                    100 + EEPROM_RECOVERY_CONFIRM_MS + 1)
           == EEPROM_RECOVERY_REJECTED);

    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_SET,
                                    EEPROM_RECOVERY_CONFIRM_TOKEN, 0xFFFFFFF0U)
           == EEPROM_RECOVERY_ARMED);
    assert(eeprom_recovery_authorize(&auth, EEPROM_RECOVERY_EXEC, nullptr, 10U)
           == EEPROM_RECOVERY_EXECUTE);
    return 0;
}
