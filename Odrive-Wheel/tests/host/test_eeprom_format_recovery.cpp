#include "eeprom_format_recovery.h"

#include <cassert>
#include <cstdint>

struct FakeFormat {
    uint16_t format_rc = 0;
    uint16_t write_rc = 0;
    uint16_t read_rc = 0;
    uint16_t stored_cookie = 0xFFFFU;
    bool corrupt_after_write = false;
    unsigned format_calls = 0;
    unsigned write_calls = 0;
    unsigned read_calls = 0;
};

static uint16_t fake_format(void *context) {
    auto& fake = *static_cast<FakeFormat *>(context);
    ++fake.format_calls;
    return fake.format_rc;
}

static uint16_t fake_write_cookie(void *context, uint16_t cookie) {
    auto& fake = *static_cast<FakeFormat *>(context);
    ++fake.write_calls;
    if (fake.write_rc == 0U) fake.stored_cookie = cookie;
    return fake.write_rc;
}

static uint16_t fake_read_cookie(void *context, uint16_t *cookie) {
    auto& fake = *static_cast<FakeFormat *>(context);
    ++fake.read_calls;
    if (fake.read_rc != 0U) return fake.read_rc;
    *cookie = fake.corrupt_after_write
        ? (uint16_t)(fake.stored_cookie ^ 1U) : fake.stored_cookie;
    return 0U;
}

static eeprom_format_recovery_result_t run(FakeFormat& fake) {
    return eeprom_format_recovery_run(&fake, 0x0004U, fake_format,
                                      fake_write_cookie, fake_read_cookie);
}

int main() {
    {
        FakeFormat fake;
        const auto result = run(fake);
        assert(result.status == EEPROM_FORMAT_RECOVERY_OK);
        assert(fake.format_calls == 1 && fake.write_calls == 1 && fake.read_calls == 1);
        assert(result.cookie_value == 0x0004U);
    }
    {
        FakeFormat fake;
        fake.format_rc = 2U;
        const auto result = run(fake);
        assert(result.status == EEPROM_FORMAT_RECOVERY_FORMAT_ERROR);
        assert(fake.write_calls == 0 && fake.read_calls == 0);
    }
    {
        FakeFormat fake;
        fake.write_rc = 3U;
        const auto result = run(fake);
        assert(result.status == EEPROM_FORMAT_RECOVERY_COOKIE_WRITE_ERROR);
        assert(fake.read_calls == 0);
    }
    {
        FakeFormat fake;
        fake.read_rc = 4U;
        const auto result = run(fake);
        assert(result.status == EEPROM_FORMAT_RECOVERY_COOKIE_READ_ERROR);
    }
    {
        FakeFormat fake;
        fake.corrupt_after_write = true;
        const auto result = run(fake);
        assert(result.status == EEPROM_FORMAT_RECOVERY_COOKIE_VERIFY_ERROR);
    }
    return 0;
}
