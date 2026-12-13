#include "eeprom_addresses.h"
#include "hef_eeprom_migration.h"

#include <array>
#include <cassert>
#include <cstdint>

struct FakeEe {
    std::array<uint16_t, 0x1000> values{};
    std::array<bool, 0x1000> present{};
    int writes = 0;
    int fail_write_at = 0;
};

static bool read_value(void *context, uint16_t address, uint16_t *value) {
    auto& ee = *static_cast<FakeEe*>(context);
    if (address >= ee.values.size() || !ee.present[address]) return false;
    *value = ee.values[address];
    return true;
}

static bool write_value(void *context, uint16_t address, uint16_t value) {
    auto& ee = *static_cast<FakeEe*>(context);
    ++ee.writes;
    if (ee.writes == ee.fail_write_at || address >= ee.values.size()) return false;
    ee.values[address] = value;
    ee.present[address] = true;
    return true;
}

static void set(FakeEe& ee, uint16_t address, uint16_t value) {
    ee.values[address] = value;
    ee.present[address] = true;
}

static FakeEe patched_v5(bool mask_valid = true) {
    FakeEe ee{};
    set(ee, ADR_FLASH_VERSION, 0x0005U);
    set(ee, ADR_GPIO6_CFG,
        (uint16_t)(GPIO6_CFG_HEF4021_MODE | GPIO6_CFG_HEF4021_ENABLED
                   | (mask_valid ? GPIO6_CFG_HEF4021_MASK_VALID : 0U)));
    set(ee, 0x0275U, 0x5AA5U);
    set(ee, 0x0276U, 0x00C3U);
    set(ee, 0x0204U, 0x1234U);
    return ee;
}

static void assert_migrated(const FakeEe& ee, bool mask_valid = true) {
    assert(ee.present[ADR_FLASH_VERSION]);
    assert(ee.values[ADR_FLASH_VERSION] == EE_LAYOUT_VERSION);
    assert(ee.present[ADR_MOTOR_FF_FLAGS] && ee.values[ADR_MOTOR_FF_FLAGS] == 0xFFFFU);
    assert(ee.present[ADR_MOTOR_BEMF_HZ_X10] && ee.values[ADR_MOTOR_BEMF_HZ_X10] == 0xFFFFU);
    assert(ee.present[ADR_GPIO6_CFG]);
    assert(ee.present[ADR_T300_MASK_LO] && ee.present[ADR_T300_MASK_HI]);
    assert(ee.values[ADR_T300_MASK_LO] == (mask_valid ? 0x5AA5U : 0xFFFFU));
    assert(ee.values[ADR_T300_MASK_HI] == (mask_valid ? 0x00C3U : 0xFFFFU));
    assert(ee.values[0x0204U] == 0x1234U);
}

int main() {
    {
        FakeEe ee = patched_v5();
        assert(hef_eeprom_migrate_patched_v5(&ee, read_value, write_value));
        assert_migrated(ee);
    }

    // Every failed critical write must be restartable without losing a mask
    // or allowing the old mask words to become motor settings.
    for (int fail_at = 1; fail_at <= 6; ++fail_at) {
        FakeEe ee = patched_v5();
        ee.fail_write_at = fail_at;
        assert(!hef_eeprom_migrate_patched_v5(&ee, read_value, write_value));
        ee.fail_write_at = 0;
        assert(hef_eeprom_migrate_patched_v5(&ee, read_value, write_value));
        assert_migrated(ee);
    }

    {
        FakeEe ee = patched_v5(false);
        assert(hef_eeprom_migrate_patched_v5(&ee, read_value, write_value));
        assert_migrated(ee, false);
    }
    return 0;
}
