#include "hef_mask_store.h"
#include "eeprom_addresses.h"

#include <cassert>
#include <cstdint>
#include <unordered_map>

struct FakeEeprom {
    std::unordered_map<uint16_t, uint16_t> words;
    unsigned writes = 0;
    unsigned fail_on_write = 0;
    bool tear_commit_on_failure = false;
};

static int fake_read(void *context, uint16_t address, uint16_t *value) {
    auto& eeprom = *static_cast<FakeEeprom *>(context);
    auto found = eeprom.words.find(address);
    if (found == eeprom.words.end()) return 1;
    *value = found->second;
    return 0;
}

static int fake_write(void *context, uint16_t address, uint16_t value) {
    auto& eeprom = *static_cast<FakeEeprom *>(context);
    ++eeprom.writes;
    if (eeprom.fail_on_write == eeprom.writes) {
        if (eeprom.tear_commit_on_failure
            && (address == ADR_T300_MASK_COMMIT0 || address == ADR_T300_MASK_COMMIT1))
            eeprom.words[address] = (uint16_t)(value ^ 0x0100U);
        return -1;
    }
    eeprom.words[address] = value;
    return 0;
}

static void seed_legacy(FakeEeprom& eeprom, uint32_t mask) {
    eeprom.words[ADR_T300_MASK_LO] = (uint16_t)mask;
    eeprom.words[ADR_T300_MASK_HI] = (uint16_t)(mask >> 16);
}

static uint32_t load(FakeEeprom& eeprom, bool legacy_valid = true,
                     uint32_t legacy = 0x00123456U) {
    uint32_t mask = 0;
    const auto status = hef_mask_store_load(fake_read, &eeprom, legacy_valid,
                                             legacy, &mask);
    assert(status == HEF_MASK_STORE_OK || status == HEF_MASK_STORE_LEGACY
           || status == HEF_MASK_STORE_DEFAULT);
    return mask;
}

int main() {
    constexpr uint32_t old_mask = 0x00123456U;
    constexpr uint32_t first_new_mask = 0x00ABCDEFU;
    constexpr uint32_t second_new_mask = 0x0055AA33U;

    {
        FakeEeprom eeprom;
        seed_legacy(eeprom, old_mask);
        assert(load(eeprom, true, old_mask) == old_mask);
    }

    // Interruption after each write of the first transaction leaves legacy
    // bank A authoritative because the commit record is written last.
    for (unsigned fail_at = 1; fail_at <= 4; ++fail_at) {
        FakeEeprom eeprom;
        seed_legacy(eeprom, old_mask);
        eeprom.fail_on_write = fail_at;
        unsigned writes = 0;
        auto status = hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                          old_mask, first_new_mask, &writes);
        assert(status == HEF_MASK_STORE_WRITE_ERROR);
        assert(writes == fail_at);
        assert(load(eeprom, true, old_mask) == old_mask);
    }

    {
        FakeEeprom eeprom;
        seed_legacy(eeprom, old_mask);
        eeprom.fail_on_write = 4U;
        eeprom.tear_commit_on_failure = true;
        unsigned writes = 0;
        assert(hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                   old_mask, first_new_mask, &writes)
               == HEF_MASK_STORE_WRITE_ERROR);
        assert(load(eeprom, true, old_mask) == old_mask);
        eeprom.fail_on_write = 0U;
        eeprom.writes = 0U;
        assert(hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                   old_mask, first_new_mask, &writes)
               == HEF_MASK_STORE_OK);
        assert(load(eeprom, true, old_mask) == first_new_mask);
    }

    // After an established commit, interruption during any of the three data
    // writes or the selector write leaves the previously committed mask active.
    for (unsigned fail_at = 1; fail_at <= 4; ++fail_at) {
        FakeEeprom eeprom;
        seed_legacy(eeprom, old_mask);
        unsigned writes = 0;
        assert(hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                   old_mask, first_new_mask, &writes)
               == HEF_MASK_STORE_OK);
        assert(load(eeprom, true, old_mask) == first_new_mask);

        eeprom.writes = 0;
        eeprom.fail_on_write = fail_at;
        writes = 0;
        auto status = hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                          first_new_mask, second_new_mask, &writes);
        assert(status == HEF_MASK_STORE_WRITE_ERROR);
        assert(writes == fail_at);
        assert(load(eeprom, true, old_mask) == first_new_mask);
    }

    {
        FakeEeprom eeprom;
        seed_legacy(eeprom, old_mask);
        unsigned writes = 0;
        assert(hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                   old_mask, first_new_mask, &writes)
               == HEF_MASK_STORE_OK);
        assert(hef_mask_store_save(fake_read, fake_write, &eeprom, true,
                                   first_new_mask, second_new_mask, &writes)
               == HEF_MASK_STORE_OK);
        assert(load(eeprom, true, old_mask) == second_new_mask);

        // Corruption of the latest bank falls back to the still-valid previous
        // selector and bank, rather than loading mixed words.
        eeprom.words[ADR_T300_MASK_LO] ^= 0x0001U;
        assert(load(eeprom, true, old_mask) == first_new_mask);
    }

    {
        FakeEeprom eeprom;
        uint32_t mask = 123U;
        assert(hef_mask_store_load(fake_read, &eeprom, false, 0U, &mask)
               == HEF_MASK_STORE_DEFAULT);
        assert(mask == 0U);
        assert(ADR_T300_MASK_COMMIT1 < ADR_GLOBAL_GAIN);
        assert(ADR_T300_MASK_LO != ADR_MOTOR_FF_FLAGS
               && ADR_T300_MASK_HI != ADR_MOTOR_BEMF_HZ_X10);
    }
    return 0;
}
