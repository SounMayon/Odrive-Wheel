#include "hef_eeprom_migration.h"

#include "eeprom_addresses.h"

static bool read_value_or_fail(hef_ee_read_fn read_value, void *context,
                               uint16_t address, uint16_t *value) {
    return read_value && read_value(context, address, value);
}

bool hef_eeprom_migrate_patched_v5(void *context,
                                  hef_ee_read_fn read_value,
                                  hef_ee_write_fn write_value) {
    if (!read_value || !write_value) return false;

    uint16_t marker = 0xFFFFU;
    const bool staged = read_value(context, ADR_HEF_MIGRATION_STATE, &marker)
                     && marker == HEF_EE_MIGRATION_IN_PROGRESS;

    if (!staged) {
        uint16_t cfg = 0xFFFFU;
        uint16_t mask_lo = 0xFFFFU;
        uint16_t mask_hi = 0xFFFFU;
        const bool cfg_valid = read_value(context, ADR_GPIO6_CFG, &cfg)
                            && cfg != 0xFFFFU;
        const bool mask_valid = cfg_valid
                             && (cfg & GPIO6_CFG_HEF4021_MASK_VALID) != 0;

        // A mask marked valid must be readable before it can be moved. If it
        // is not valid, stage the erased-value defaults so the operation is
        // still restartable after clearing the colliding motor addresses.
        if (mask_valid
            && (!read_value_or_fail(read_value, context, 0x0275U, &mask_lo)
                || !read_value_or_fail(read_value, context, 0x0276U, &mask_hi))) {
            return false;
        }
        if (mask_valid && mask_hi > 0x00FFU) return false;

        if (!write_value(context, ADR_T300_MASK_LO, mask_lo)
            || !write_value(context, ADR_T300_MASK_HI, mask_hi)) {
            return false;
        }
        // This marker is written only after both destination values are safe.
        if (!write_value(context, ADR_HEF_MIGRATION_STATE,
                         HEF_EE_MIGRATION_IN_PROGRESS)) {
            return false;
        }
    } else {
        // The marker means the destination is authoritative. Check it before
        // touching the legacy slots so a torn/failed first stage is not hidden.
        uint16_t mask_lo = 0xFFFFU;
        uint16_t mask_hi = 0xFFFFU;
        if (!read_value_or_fail(read_value, context, ADR_T300_MASK_LO, &mask_lo)
            || !read_value_or_fail(read_value, context, ADR_T300_MASK_HI, &mask_hi)
            || (mask_hi != 0xFFFFU && mask_hi > 0x00FFU)) {
            return false;
        }
    }

    // Patched v5 used these EAGABRIEL motor-control slots for buttons. Clear
    // both before changing the cookie; a retry then reads the staged mask.
    if (!write_value(context, ADR_MOTOR_FF_FLAGS, 0xFFFFU)
        || !write_value(context, ADR_MOTOR_BEMF_HZ_X10, 0xFFFFU)
        || !write_value(context, ADR_FLASH_VERSION, EE_LAYOUT_VERSION)) {
        return false;
    }

    // A stale marker is harmless after the v4 cookie and cleared motor slots
    // are committed. Clearing it is best effort; the next v5 retry is no longer
    // selected once the current cookie is v4.
    (void)write_value(context, ADR_HEF_MIGRATION_STATE, 0xFFFFU);
    return true;
}
