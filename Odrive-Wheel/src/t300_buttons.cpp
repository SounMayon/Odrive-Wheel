#include "t300_buttons.h"

#include "board.h"
#include "eeprom_addresses.h"
#include "hef_mask_store.h"
#include "flash_helpers.h"
#include "gpio_inputs.h"
#include "Drivers/STM32/stm32_spi_arbiter.hpp"
#include "Drivers/STM32/stm32_system.h"
#include "utils.hpp"

extern Stm32SpiArbiter& ext_spi_arbiter;
extern "C" int ffb_storage_ready(void);

extern "C" {
#include "spi.h"
}

namespace {

constexpr uint32_t kPollIntervalMs = 5U;
constexpr uint8_t kDebounceSamples = 3U;
const Stm32Gpio s_latch_gpio{GPIOB, GPIO_PIN_2};

volatile uint32_t s_mask = T300_BUTTON_MASK;
volatile uint32_t s_raw_frame = 0;
volatile uint32_t s_state = 0;
volatile uint32_t s_error_count = 0;
volatile uint32_t s_contention_count = 0;
volatile uint32_t s_success_count = 0;
volatile bool s_enabled = false;
volatile bool s_mask_valid = false;
volatile bool s_reading = false;
volatile bool s_reset_debounce = true;
volatile bool s_have_sample = false;
volatile uint32_t s_last_sample_ms = 0U;
uint32_t s_last_poll_ms = 0;
uint32_t s_candidate_state = 0;
uint8_t s_sample_count[24] = {};

SPI_InitTypeDef make_spi_config(void) {
    SPI_InitTypeDef config = {};
    config.Mode = SPI_MODE_MASTER;
    config.Direction = SPI_DIRECTION_2LINES;
    config.DataSize = SPI_DATASIZE_8BIT;
    config.CLKPolarity = SPI_POLARITY_LOW;
    config.CLKPhase = SPI_PHASE_2EDGE;
    config.NSS = SPI_NSS_SOFT;
    // SPI3 APB1 clock / 64 = about 656 kHz on the MKS XDrive Mini.
    config.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
    config.FirstBit = SPI_FIRSTBIT_LSB;
    config.TIMode = SPI_TIMODE_DISABLE;
    config.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    config.CRCPolynomial = 10;
    return config;
}

uint32_t debounce(uint32_t sample) {
    uint32_t stable = __atomic_load_n(&s_state, __ATOMIC_ACQUIRE);
    sample &= T300_BUTTON_MASK;

    for (uint8_t bit = 0; bit < 24; ++bit) {
        const uint32_t bit_mask = 1UL << bit;
        const bool sample_set = (sample & bit_mask) != 0;
        const bool stable_set = (stable & bit_mask) != 0;
        const bool candidate_set = (s_candidate_state & bit_mask) != 0;

        if (sample_set == stable_set) {
            s_candidate_state = sample_set ? (s_candidate_state | bit_mask)
                                           : (s_candidate_state & ~bit_mask);
            s_sample_count[bit] = 0;
        } else if (sample_set != candidate_set) {
            s_candidate_state = sample_set ? (s_candidate_state | bit_mask)
                                           : (s_candidate_state & ~bit_mask);
            s_sample_count[bit] = 1;
        } else if (s_sample_count[bit] < kDebounceSamples) {
            ++s_sample_count[bit];
        }

        if (s_sample_count[bit] >= kDebounceSamples) {
            stable = sample_set ? (stable | bit_mask) : (stable & ~bit_mask);
            s_sample_count[bit] = 0;
        }
    }
    return stable;
}

int hef_mask_read(void *, uint16_t address, uint16_t *value) {
    const uint16_t rc = EE_ReadVariable(address, value);
    if (rc == 0U) return 0;
    return rc == 1U ? 1 : -1;
}

int hef_mask_write(void *, uint16_t address, uint16_t value) {
    return EE_WriteVariable(address, value) == 0U ? 0 : -1;
}

} // namespace

extern "C" void t300_buttons_init(void) {
    uint16_t config = 0xFFFFU;
    uint16_t mask_lo = 0xFFFFU;
    uint16_t mask_hi = 0xFFFFU;
    const bool config_valid = Flash_Read(ADR_GPIO6_CFG, &config, false)
                           && config != 0xFFFFU;
    const bool legacy_valid = config_valid
        && (config & GPIO6_CFG_HEF4021_MASK_VALID) != 0
        && Flash_Read(ADR_T300_MASK_LO, &mask_lo, false)
        && Flash_Read(ADR_T300_MASK_HI, &mask_hi, false)
        && mask_hi <= 0x00FFU;

    uint32_t mask = T300_BUTTON_MASK;
    const uint32_t legacy_mask = (uint32_t)mask_lo | ((uint32_t)mask_hi << 16);
    const hef_mask_store_status_t load_status = hef_mask_store_load(
        hef_mask_read, 0, legacy_valid, legacy_mask, &mask);
    const bool mask_valid = load_status == HEF_MASK_STORE_OK
                         || load_status == HEF_MASK_STORE_LEGACY;
    if (!mask_valid) mask = T300_BUTTON_MASK;
    __atomic_store_n(&s_mask, mask, __ATOMIC_RELEASE);
    __atomic_store_n(&s_mask_valid, mask_valid, __ATOMIC_RELEASE);
    __atomic_store_n(&s_raw_frame, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_state, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_error_count, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_contention_count, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_success_count, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_have_sample, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_last_sample_ms, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_reset_debounce, true, __ATOMIC_RELEASE);
    __atomic_store_n(&s_last_poll_ms, HAL_GetTick(), __ATOMIC_RELEASE);

    const bool enabled = ffb_storage_ready() != 0 && config_valid
        && (config & GPIO6_CFG_HEF4021_ENABLED) != 0
        && gpio_inputs_get_mode(6) == GPIO_INPUT_HEF4021;
    __atomic_store_n(&s_enabled, enabled, __ATOMIC_RELEASE);
}

extern "C" bool t300_buttons_update(void) {
    if (!t300_buttons_is_enabled()
        || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) return false;

    const uint32_t now = HAL_GetTick();
    const uint32_t last_poll = __atomic_load_n(&s_last_poll_ms, __ATOMIC_ACQUIRE);
    if ((uint32_t)(now - last_poll) < kPollIntervalMs) return false;
    __atomic_store_n(&s_last_poll_ms, now, __ATOMIC_RELEASE);

    if (__atomic_exchange_n(&s_reading, true, __ATOMIC_ACQUIRE)) return false;
    if (!t300_buttons_is_enabled()
        || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) {
        __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
        return false;
    }

    uint8_t rx[3] = {0, 0, 0};
    bool contended = false;
    const bool ok = ext_spi_arbiter.transfer_latch_high(
        make_spi_config(), s_latch_gpio, rx, sizeof(rx), 2U, 1U, &contended);
    if (!ok) {
        if (contended)
            __atomic_add_fetch(&s_contention_count, 1U, __ATOMIC_RELAXED);
        else
            __atomic_add_fetch(&s_error_count, 1U, __ATOMIC_RELAXED);
        __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
        return false;
    }

    // Keep the raw 24-bit stream untouched for diagnostics. Inversion and
    // debounce affect only the filtered logical button state.
    const uint32_t raw = ((uint32_t)rx[0]
                        | ((uint32_t)rx[1] << 8)
                        | ((uint32_t)rx[2] << 16)) & T300_BUTTON_MASK;
    const bool active_high = gpio_inputs_get_invert(6) != 0;
    const uint32_t decoded = active_high ? raw : ((~raw) & T300_BUTTON_MASK);

    if (__atomic_exchange_n(&s_reset_debounce, false, __ATOMIC_ACQ_REL)) {
        s_candidate_state = 0;
        for (uint8_t bit = 0; bit < 24; ++bit) s_sample_count[bit] = 0;
    }

    if (t300_buttons_is_enabled()
        && gpio_inputs_get_mode(6) == GPIO_INPUT_HEF4021) {
        const uint32_t filtered = debounce(decoded);
        CRITICAL_SECTION() {
            if (__atomic_load_n(&s_enabled, __ATOMIC_ACQUIRE)) {
                __atomic_store_n(&s_raw_frame, raw, __ATOMIC_RELEASE);
                __atomic_store_n(&s_state, filtered, __ATOMIC_RELEASE);
                __atomic_store_n(&s_last_sample_ms, HAL_GetTick(), __ATOMIC_RELEASE);
                __atomic_store_n(&s_have_sample, true, __ATOMIC_RELEASE);
            }
        }
        __atomic_add_fetch(&s_success_count, 1U, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
    return true;
}

extern "C" bool t300_buttons_is_enabled(void) {
    return __atomic_load_n(&s_enabled, __ATOMIC_ACQUIRE);
}

extern "C" bool t300_buttons_set_enabled(bool enabled) {
    if (enabled && (ffb_storage_ready() == 0
        || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021)) return false;
    CRITICAL_SECTION() {
        __atomic_store_n(&s_enabled, enabled, __ATOMIC_RELEASE);
        __atomic_store_n(&s_state, 0U, __ATOMIC_RELEASE);
        __atomic_store_n(&s_raw_frame, 0U, __ATOMIC_RELEASE);
        __atomic_store_n(&s_have_sample, false, __ATOMIC_RELEASE);
        __atomic_store_n(&s_last_sample_ms, 0U, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&s_reset_debounce, true, __ATOMIC_RELEASE);
    __atomic_store_n(&s_last_poll_ms, HAL_GetTick(), __ATOMIC_RELEASE);
    return true;
}

extern "C" uint32_t t300_buttons_get_mask(void) {
    return __atomic_load_n(&s_mask, __ATOMIC_ACQUIRE) & T300_BUTTON_MASK;
}

extern "C" void t300_buttons_set_mask(uint32_t mask) {
    __atomic_store_n(&s_mask, mask & T300_BUTTON_MASK, __ATOMIC_RELEASE);
}

extern "C" bool t300_buttons_mask_valid(void) {
    return __atomic_load_n(&s_mask_valid, __ATOMIC_ACQUIRE);
}

extern "C" uint32_t t300_buttons_get_state(void) {
    return __atomic_load_n(&s_state, __ATOMIC_ACQUIRE) & T300_BUTTON_MASK;
}

extern "C" uint32_t t300_buttons_get_raw_frame(void) {
    return __atomic_load_n(&s_raw_frame, __ATOMIC_ACQUIRE) & T300_BUTTON_MASK;
}

extern "C" uint32_t t300_buttons_get_error_count(void) {
    return __atomic_load_n(&s_error_count, __ATOMIC_RELAXED);
}

extern "C" uint32_t t300_buttons_get_contention_count(void) {
    return __atomic_load_n(&s_contention_count, __ATOMIC_RELAXED);
}

extern "C" uint32_t t300_buttons_get_success_count(void) {
    return __atomic_load_n(&s_success_count, __ATOMIC_RELAXED);
}

extern "C" bool t300_buttons_has_sample(void) {
    return __atomic_load_n(&s_have_sample, __ATOMIC_ACQUIRE);
}

extern "C" uint32_t t300_buttons_get_sample_age_ms(void) {
    if (!t300_buttons_has_sample()) return 0xFFFFFFFFUL;
    return HAL_GetTick() - __atomic_load_n(&s_last_sample_ms, __ATOMIC_ACQUIRE);
}

extern "C" void t300_buttons_get_snapshot(t300_buttons_snapshot_t *snapshot) {
    if (!snapshot) return;
    uint32_t sample_tick = 0U;
    CRITICAL_SECTION() {
        snapshot->raw = __atomic_load_n(&s_raw_frame, __ATOMIC_ACQUIRE)
                      & T300_BUTTON_MASK;
        snapshot->state = __atomic_load_n(&s_state, __ATOMIC_ACQUIRE)
                        & T300_BUTTON_MASK;
        snapshot->has_sample = __atomic_load_n(&s_have_sample, __ATOMIC_ACQUIRE);
        snapshot->enabled = __atomic_load_n(&s_enabled, __ATOMIC_ACQUIRE);
        sample_tick = __atomic_load_n(&s_last_sample_ms, __ATOMIC_ACQUIRE);
    }
    snapshot->age_ms = snapshot->has_sample ? HAL_GetTick() - sample_tick : 0xFFFFFFFFUL;
    snapshot->success_count = t300_buttons_get_success_count();
    snapshot->error_count = t300_buttons_get_error_count();
    snapshot->contention_count = t300_buttons_get_contention_count();
}

extern "C" int t300_buttons_read_saved_mask(uint32_t *mask_out) {
    if (!mask_out) return (int)HEF_MASK_STORE_IO_ERROR;

    uint16_t config = 0xFFFFU;
    uint16_t mask_lo = 0xFFFFU;
    uint16_t mask_hi = 0xFFFFU;
    const bool config_valid = Flash_Read(ADR_GPIO6_CFG, &config, false)
                           && config != 0xFFFFU;
    const bool legacy_valid = config_valid
        && (config & GPIO6_CFG_HEF4021_MASK_VALID) != 0
        && Flash_Read(ADR_T300_MASK_LO, &mask_lo, false)
        && Flash_Read(ADR_T300_MASK_HI, &mask_hi, false)
        && mask_hi <= 0x00FFU;
    const uint32_t legacy_mask = (uint32_t)mask_lo | ((uint32_t)mask_hi << 16);
    return (int)hef_mask_store_load(hef_mask_read, 0, legacy_valid,
                                   legacy_mask, mask_out);
}

extern "C" int t300_buttons_save(int *writes_out, int *errors_out) {
    const uint32_t mask = t300_buttons_get_mask();
    unsigned write_count = 0U;
    const hef_mask_store_status_t status = hef_mask_store_save(
        hef_mask_read, hef_mask_write, 0, t300_buttons_mask_valid(), mask,
        mask, &write_count);
    const int errors = status == HEF_MASK_STORE_OK ? 0 : 1;
    if (errors == 0) __atomic_store_n(&s_mask_valid, true, __ATOMIC_RELEASE);
    if (writes_out) *writes_out = (int)write_count;
    if (errors_out) *errors_out = errors;
    return errors == 0 ? 1 : 0;
}

extern "C" void t300_buttons_merge_hid(uint64_t *buttons) {
    if (!buttons || !t300_buttons_is_enabled() || !t300_buttons_has_sample()
        || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) return;
    t300_buttons_snapshot_t snapshot{};
    t300_buttons_get_snapshot(&snapshot);
    if (!snapshot.enabled || !snapshot.has_sample) return;
    const uint64_t state = (uint64_t)(snapshot.state & t300_buttons_get_mask());
    *buttons |= state << 8;
}

extern "C" bool t300_buttons_is_reading(void) {
    return __atomic_load_n(&s_reading, __ATOMIC_ACQUIRE);
}
