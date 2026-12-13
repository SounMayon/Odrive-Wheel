#include "hef_mask_store.h"

#include "eeprom_addresses.h"

#define HEF_MASK_BITS 0x00FFFFFFUL
#define HEF_COMMIT_SLOTS 2U

typedef struct {
    bool present;
    bool valid;
    uint8_t sequence;
    uint8_t bank;
    uint8_t slot;
    uint32_t mask;
} commit_t;

static uint16_t bank_low_address(uint8_t bank) {
    return bank == 0U ? ADR_T300_MASK_LO : ADR_T300_MASK_B_LO;
}

static uint16_t bank_high_address(uint8_t bank) {
    return bank == 0U ? ADR_T300_MASK_HI : ADR_T300_MASK_B_HI;
}

static uint16_t bank_crc_address(uint8_t bank) {
    return bank == 0U ? ADR_T300_MASK_CRC_A : ADR_T300_MASK_CRC_B;
}

static uint16_t commit_address(uint8_t slot) {
    return slot == 0U ? ADR_T300_MASK_COMMIT0 : ADR_T300_MASK_COMMIT1;
}

uint16_t hef_mask_store_crc(uint32_t mask) {
    uint16_t crc = 0xFFFFU;
    mask &= HEF_MASK_BITS;
    for (uint8_t byte_index = 0; byte_index < 3U; ++byte_index) {
        crc ^= (uint16_t)((mask >> (8U * byte_index)) & 0xFFU) << 8;
        for (uint8_t bit = 0; bit < 8U; ++bit) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static int read_bank(hef_mask_read_fn read_value, void *context,
                     uint8_t bank, uint32_t *mask_out) {
    uint16_t low = 0xFFFFU, high = 0xFFFFU, crc = 0xFFFFU;
    int rc = read_value(context, bank_low_address(bank), &low);
    if (rc != 0) return rc;
    rc = read_value(context, bank_high_address(bank), &high);
    if (rc != 0) return rc;
    rc = read_value(context, bank_crc_address(bank), &crc);
    if (rc != 0) return rc;
    if (high > 0x00FFU) return 1;
    const uint32_t mask = ((uint32_t)low | ((uint32_t)high << 16)) & HEF_MASK_BITS;
    if (crc != hef_mask_store_crc(mask)) return 1;
    *mask_out = mask;
    return 0;
}

static uint16_t encode_commit(uint8_t sequence, uint8_t bank) {
    const uint8_t low = (uint8_t)(((sequence & 0x7FU) << 1) | (bank & 1U));
    const uint8_t high = (uint8_t)~low;
    return (uint16_t)(((uint16_t)high << 8) | low);
}

static int decode_commit(uint8_t slot,
                         hef_mask_read_fn read_value, void *context,
                         commit_t *commit) {
    commit->present = false;
    commit->valid = false;
    commit->slot = slot;
    uint16_t value = 0xFFFFU;
    const int rc = read_value(context, commit_address(slot), &value);
    if (rc == 1) return 0;
    if (rc != 0) return -1;
    commit->present = true;
    const uint8_t low = (uint8_t)value;
    const uint8_t high = (uint8_t)(value >> 8);
    if ((uint8_t)~low != high) return 0;

    commit->sequence = (uint8_t)(low >> 1);
    commit->bank = (uint8_t)(low & 1U);
    const int bank_rc = read_bank(read_value, context, commit->bank, &commit->mask);
    if (bank_rc < 0 || bank_rc > 1) return -1;
    commit->valid = bank_rc == 0;
    return 0;
}

static int select_commit(commit_t *a, commit_t *b, commit_t **selected) {
    if (a->valid && !b->valid) { *selected = a; return 0; }
    if (b->valid && !a->valid) { *selected = b; return 0; }
    if (!a->valid && !b->valid) { *selected = 0; return 0; }
    const uint8_t delta = (uint8_t)((b->sequence - a->sequence) & 0x7FU);
    if (delta == 0U) {
        if (a->bank != b->bank || a->mask != b->mask) return -1;
        *selected = b;
        return 0;
    }
    if (delta == 64U) return -1;
    *selected = delta < 64U ? b : a;
    return 0;
}

static int inspect(hef_mask_read_fn read_value, void *context,
                   commit_t *a, commit_t *b, commit_t **selected) {
    if (!read_value) return -1;
    if (decode_commit(0U, read_value, context, a) != 0
        || decode_commit(1U, read_value, context, b) != 0) return -1;
    if (select_commit(a, b, selected) != 0) return -2;
    return 0;
}

static int legacy_fallback_is_safe(hef_mask_read_fn read_value, void *context,
                                   bool legacy_valid, uint32_t legacy_mask) {
    if (!legacy_valid || ((legacy_mask >> 16) & 0xFFFFU) > 0x00FFU) return 0;
    uint16_t bank_a_crc = 0xFFFFU;
    const int rc = read_value(context, ADR_T300_MASK_CRC_A, &bank_a_crc);
    if (rc == 1) return 1;
    return rc == 0 ? 0 : -1;
}

hef_mask_store_status_t hef_mask_store_load(
    hef_mask_read_fn read_value, void *context, bool legacy_valid,
    uint32_t legacy_mask, uint32_t *mask_out) {
    if (!read_value || !mask_out) return HEF_MASK_STORE_IO_ERROR;
    commit_t a = {}, b = {}, *selected = 0;
    const int scan = inspect(read_value, context, &a, &b, &selected);
    if (scan == -1) return HEF_MASK_STORE_IO_ERROR;
    if (scan == -2) return HEF_MASK_STORE_CORRUPT;
    if (selected) {
        *mask_out = selected->mask;
        return HEF_MASK_STORE_OK;
    }
    if (a.present || b.present) {
        const int fallback = legacy_fallback_is_safe(
            read_value, context, legacy_valid, legacy_mask);
        if (fallback < 0) return HEF_MASK_STORE_IO_ERROR;
        if (!fallback) return HEF_MASK_STORE_CORRUPT;
    }
    if (legacy_valid && ((legacy_mask >> 16) & 0xFFFFU) <= 0x00FFU) {
        *mask_out = legacy_mask & HEF_MASK_BITS;
        return HEF_MASK_STORE_LEGACY;
    }
    *mask_out = 0U;
    return HEF_MASK_STORE_DEFAULT;
}

static int write_and_verify(hef_mask_read_fn read_value,
                            hef_mask_write_fn write_value, void *context,
                            uint16_t address, uint16_t value,
                            unsigned *writes_out) {
    if (writes_out) ++*writes_out;
    if (write_value(context, address, value) != 0) return -1;
    uint16_t readback = 0xFFFFU;
    if (read_value(context, address, &readback) != 0) return -1;
    return readback == value ? 0 : -1;
}

hef_mask_store_status_t hef_mask_store_save(
    hef_mask_read_fn read_value, hef_mask_write_fn write_value,
    void *context, bool legacy_valid, uint32_t legacy_mask,
    uint32_t new_mask, unsigned *writes_out) {
    if (writes_out) *writes_out = 0U;
    if (!read_value || !write_value) return HEF_MASK_STORE_IO_ERROR;
    commit_t a = {}, b = {}, *selected = 0;
    const int scan = inspect(read_value, context, &a, &b, &selected);
    if (scan == -1) return HEF_MASK_STORE_IO_ERROR;
    bool torn_first_commit = false;
    if (scan == -2) return HEF_MASK_STORE_CORRUPT;
    if (!selected && (a.present || b.present)) {
        const int fallback = legacy_fallback_is_safe(
            read_value, context, legacy_valid, legacy_mask);
        if (fallback < 0) return HEF_MASK_STORE_IO_ERROR;
        if (!fallback) return HEF_MASK_STORE_CORRUPT;
        torn_first_commit = true;
    }

    uint8_t target_bank = 0U;
    uint8_t target_slot = 0U;
    uint8_t next_sequence = 0U;
    if (selected) {
        target_bank = (uint8_t)(selected->bank ^ 1U);
        target_slot = (uint8_t)(selected->slot ^ 1U);
        next_sequence = (uint8_t)((selected->sequence + 1U) & 0x7FU);
    } else if (legacy_valid
               && ((legacy_mask >> 16) & 0xFFFFU) <= 0x00FFU) {
        target_bank = 1U;
        if (torn_first_commit) target_slot = a.present ? 0U : 1U;
    }

    new_mask &= HEF_MASK_BITS;
    const uint16_t low = (uint16_t)new_mask;
    const uint16_t high = (uint16_t)(new_mask >> 16);
    const uint16_t crc = hef_mask_store_crc(new_mask);
    if (write_and_verify(read_value, write_value, context,
                         bank_low_address(target_bank), low, writes_out) != 0
        || write_and_verify(read_value, write_value, context,
                            bank_high_address(target_bank), high, writes_out) != 0
        || write_and_verify(read_value, write_value, context,
                            bank_crc_address(target_bank), crc, writes_out) != 0) {
        return HEF_MASK_STORE_WRITE_ERROR;
    }

    const uint16_t commit = encode_commit(next_sequence, target_bank);
    if (writes_out) ++*writes_out;
    if (write_value(context, commit_address(target_slot), commit) != 0)
        return HEF_MASK_STORE_WRITE_ERROR;
    uint16_t readback = 0xFFFFU;
    uint32_t verified_mask = 0U;
    if (read_value(context, commit_address(target_slot), &readback) != 0
        || readback != commit
        || read_bank(read_value, context, target_bank, &verified_mask) != 0
        || verified_mask != new_mask) {
        return HEF_MASK_STORE_VERIFY_ERROR;
    }
    return HEF_MASK_STORE_OK;
}
