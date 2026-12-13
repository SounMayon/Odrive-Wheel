#include "effects_flash_store.h"

#include <cassert>
#include <cstdint>

struct FakeFlash {
    unsigned calls = 0;
    unsigned fail_on = 0;
    uint16_t seen_addresses[7]{};
    uint16_t seen_values[7]{};
};

static int fake_write(void *context, uint16_t address, uint16_t value) {
    auto& flash = *static_cast<FakeFlash *>(context);
    const unsigned index = flash.calls++;
    if (index < 7U) {
        flash.seen_addresses[index] = address;
        flash.seen_values[index] = value;
    }
    return flash.calls == flash.fail_on ? 0 : 1;
}

int main() {
    const effects_flash_item_t items[7] = {
        {0x0100U, 0x0101U}, {0x0101U, 0x0202U}, {0x0102U, 0x0303U},
        {0x0103U, 0x0404U}, {0x0104U, 0x0505U}, {0x0105U, 0x0606U},
        {0x0106U, 0x0707U}
    };
    {
        FakeFlash flash;
        const auto result = effects_flash_store_write(items, 7U, fake_write, &flash);
        assert(result.writes == 7U && result.errors == 0U && flash.calls == 7U);
        for (unsigned i = 0; i < 7U; ++i) {
            assert(flash.seen_addresses[i] == items[i].address);
            assert(flash.seen_values[i] == items[i].value);
        }
    }
    for (unsigned fail_at = 1U; fail_at <= 7U; ++fail_at) {
        FakeFlash flash;
        flash.fail_on = fail_at;
        const auto result = effects_flash_store_write(items, 7U, fake_write, &flash);
        assert(result.writes == 7U && result.errors == 1U && flash.calls == 7U);
    }
    return 0;
}
