#include "eeprom_boot_policy.h"

#include <cassert>
#include <cstdint>

struct FakeBoot {
    uint16_t page0 = EEPROM_BOOT_STATUS_VALID;
    uint16_t page1 = EEPROM_BOOT_STATUS_ERASED;
    uint16_t cookie = EEPROM_BOOT_COOKIE_V4;
    uint16_t read_cookie_rc = EEPROM_BOOT_READ_OK;
    uint16_t init_rc = 0;
    uint16_t format_rc = 0;
    uint16_t write_rc = 0;
    bool headers_read = true;
    int pages_erased = 0;
    int records_empty = 0;
    bool migrate_ok = true;
    int init_calls = 0;
    int format_calls = 0;
    int write_calls = 0;
    int migrate_calls = 0;
    int cookie_reads = 0;
};

static int read_headers(void *context, uint16_t *p0, uint16_t *p1) {
    auto& f = *static_cast<FakeBoot*>(context);
    if (!f.headers_read) return -1;
    *p0 = f.page0;
    *p1 = f.page1;
    return 0;
}
static int pages_erased(void *context) {
    return static_cast<FakeBoot*>(context)->pages_erased;
}
static int records_empty(void *context) {
    return static_cast<FakeBoot*>(context)->records_empty;
}
static uint16_t init_recoverable(void *context) {
    auto& f = *static_cast<FakeBoot*>(context);
    ++f.init_calls;
    return f.init_rc;
}
static uint16_t format_blank(void *context) {
    auto& f = *static_cast<FakeBoot*>(context);
    ++f.format_calls;
    if (f.format_rc == 0) {
        f.page0 = EEPROM_BOOT_STATUS_VALID;
        f.page1 = EEPROM_BOOT_STATUS_ERASED;
    }
    return f.format_rc;
}
static uint16_t read_cookie(void *context, uint16_t *cookie) {
    auto& f = *static_cast<FakeBoot*>(context);
    ++f.cookie_reads;
    *cookie = f.cookie;
    return f.read_cookie_rc;
}
static uint16_t write_cookie(void *context, uint16_t cookie) {
    auto& f = *static_cast<FakeBoot*>(context);
    ++f.write_calls;
    if (f.write_rc == 0) {
        f.cookie = cookie;
        f.read_cookie_rc = EEPROM_BOOT_READ_OK;
    }
    return f.write_rc;
}
static int migrate_v5(void *context) {
    auto& f = *static_cast<FakeBoot*>(context);
    ++f.migrate_calls;
    if (f.migrate_ok) f.cookie = EEPROM_BOOT_COOKIE_V4;
    return f.migrate_ok ? 1 : 0;
}
static eeprom_boot_result_t run(FakeBoot& fake) {
    eeprom_boot_ops_t ops{
        &fake, read_headers, pages_erased, records_empty, init_recoverable,
        format_blank, read_cookie, write_cookie, migrate_v5
    };
    return eeprom_boot_run(&ops);
}

int main() {
    {
        FakeBoot f;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_READY_V4);
        assert(f.init_calls == 1 && f.format_calls == 0);
    }
    {
        FakeBoot f;
        f.cookie = EEPROM_BOOT_COOKIE_PATCHED_V5;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_MIGRATED_V5);
        assert(f.migrate_calls == 1 && f.format_calls == 0);
        assert(f.cookie == EEPROM_BOOT_COOKIE_V4);
    }
    {
        FakeBoot f;
        f.page0 = EEPROM_BOOT_STATUS_ERASED;
        f.page1 = EEPROM_BOOT_STATUS_ERASED;
        f.pages_erased = 1;
        f.records_empty = 1;
        f.read_cookie_rc = EEPROM_BOOT_READ_NOT_FOUND;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_FORMATTED_BLANK);
        assert(f.format_calls == 1 && f.init_calls == 0 && f.write_calls == 1);
    }
    {
        FakeBoot f;
        f.headers_read = false;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_PAGE_READ_ERROR);
        assert(f.init_calls == 0 && f.format_calls == 0);
    }
    {
        FakeBoot f;
        f.page0 = EEPROM_BOOT_STATUS_ERASED;
        f.page1 = EEPROM_BOOT_STATUS_ERASED;
        f.pages_erased = 0;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_PAGE_STATE_UNSAFE);
        assert(f.format_calls == 0 && f.init_calls == 0);
    }
    {
        FakeBoot f;
        f.init_rc = 2;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_INIT_ERROR);
        assert(f.format_calls == 0 && f.cookie_reads == 0);
    }
    {
        FakeBoot f;
        f.cookie = 0x1234;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_UNKNOWN_COOKIE);
        assert(f.format_calls == 0 && f.write_calls == 0);
    }
    {
        FakeBoot f;
        f.read_cookie_rc = 0x00AB;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_COOKIE_READ_ERROR);
        assert(f.format_calls == 0 && f.write_calls == 0);
    }
    {
        FakeBoot f;
        f.read_cookie_rc = EEPROM_BOOT_READ_NOT_FOUND;
        f.records_empty = 0;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_COOKIE_MISSING_WITH_DATA);
        assert(f.format_calls == 0 && f.write_calls == 0);
    }
    {
        FakeBoot f;
        f.cookie = EEPROM_BOOT_COOKIE_PATCHED_V5;
        f.migrate_ok = false;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_MIGRATION_ERROR);
        assert(f.format_calls == 0);
    }
    {
        FakeBoot f;
        f.page0 = EEPROM_BOOT_STATUS_ERASED;
        f.page1 = EEPROM_BOOT_STATUS_ERASED;
        f.pages_erased = 1;
        f.records_empty = 1;
        f.read_cookie_rc = EEPROM_BOOT_READ_NOT_FOUND;
        f.format_rc = 3;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_FORMAT_ERROR);
        assert(f.write_calls == 0);
    }
    {
        FakeBoot f;
        f.read_cookie_rc = EEPROM_BOOT_READ_NOT_FOUND;
        f.records_empty = 1;
        f.write_rc = 4;
        auto r = run(f);
        assert(r.status == EEPROM_BOOT_COOKIE_WRITE_ERROR);
    }
    return 0;
}
