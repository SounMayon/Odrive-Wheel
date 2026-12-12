#include "t300_buttons.h"

#include "board.h"
#include "eeprom_addresses.h"
#include "flash_helpers.h"
#include "gpio_inputs.h"
#include "Drivers/STM32/stm32_spi_arbiter.hpp"
#include "utils.hpp"

extern Stm32SpiArbiter& ext_spi_arbiter;

extern "C" {
#include "spi.h"
#include "eeprom.h"
}

namespace {

const uint32_t T300_POLL_INTERVAL_MS = 5U;
const uint8_t T300_DEBOUNCE_SAMPLES = 3U;
const Stm32Gpio s_latch_gpio{GPIOB, GPIO_PIN_2};

volatile uint32_t s_mask = T300_BUTTON_MASK;
volatile uint32_t s_raw_frame = T300_BUTTON_MASK;
volatile uint32_t s_state = 0;
volatile uint32_t s_error_count = 0;
volatile uint32_t s_success_count = 0;
volatile bool s_enabled = false;
volatile bool s_reading = false;
volatile bool s_reset_debounce = true;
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
        } else if (s_sample_count[bit] < T300_DEBOUNCE_SAMPLES) {
            ++s_sample_count[bit];
        }

        if (s_sample_count[bit] >= T300_DEBOUNCE_SAMPLES) {
            stable = sample_set ? (stable | bit_mask) : (stable & ~bit_mask);
            s_sample_count[bit] = 0;
        }
    }
    return stable;
}

bool write_if_changed(uint16_t address, uint16_t value) {
    uint16_t current = 0xFFFFU;
    if (Flash_Read(address, &current, false) && current == value) return true;
    return Flash_Write(address, value);
}

} // namespace

extern "C" void t300_buttons_init(void) {
    uint16_t config = 0xFFFFU;
    uint16_t mask_lo = 0xFFFFU;
    uint16_t mask_hi = 0xFFFFU;
    const bool config_valid = Flash_Read(ADR_GPIO6_CFG, &config, false) && config != 0xFFFFU;
    const bool mask_valid = config_valid
        && (config & GPIO6_CFG_HEF4021_MASK_VALID) != 0
        && Flash_Read(ADR_T300_MASK_LO, &mask_lo, false)
        && Flash_Read(ADR_T300_MASK_HI, &mask_hi, false)
        && mask_hi <= 0x00FFU;

    uint32_t mask = T300_BUTTON_MASK;
    if (mask_valid) {
        mask = ((uint32_t)mask_lo | ((uint32_t)mask_hi << 16)) & T300_BUTTON_MASK;
    }
    __atomic_store_n(&s_mask, mask, __ATOMIC_RELEASE);
    __atomic_store_n(&s_raw_frame, T300_BUTTON_MASK, __ATOMIC_RELEASE);
    __atomic_store_n(&s_state, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_error_count, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_success_count, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
    __atomic_store_n(&s_reset_debounce, true, __ATOMIC_RELEASE);
    __atomic_store_n(&s_last_poll_ms, HAL_GetTick(), __ATOMIC_RELEASE);

    const bool enabled = config_valid
        && (config & GPIO6_CFG_HEF4021_ENABLED) != 0
        && gpio_inputs_get_mode(6) == GPIO_INPUT_HEF4021;
    __atomic_store_n(&s_enabled, enabled, __ATOMIC_RELEASE);
}

extern "C" bool t300_buttons_update(void) {
    if (!t300_buttons_is_enabled() || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) return false;

    const uint32_t now = HAL_GetTick();
    const uint32_t last_poll = __atomic_load_n(&s_last_poll_ms, __ATOMIC_ACQUIRE);
    if ((uint32_t)(now - last_poll) < T300_POLL_INTERVAL_MS) return false;
    __atomic_store_n(&s_last_poll_ms, now, __ATOMIC_RELEASE);

    if (__atomic_exchange_n(&s_reading, true, __ATOMIC_ACQUIRE)) return false;
    if (!t300_buttons_is_enabled() || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) {
        __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
        return false;
    }

    uint8_t rx[3] = {0, 0, 0};
    const bool ok = ext_spi_arbiter.transfer_latch_high(
        make_spi_config(), s_latch_gpio, rx, 3U, 2U, 1U);
    if (!ok) {
        __atomic_add_fetch(&s_error_count, 1U, __ATOMIC_RELAXED);
        __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
        return false;
    }

    const uint32_t raw = ((uint32_t)rx[0]
                        | ((uint32_t)rx[1] << 8)
                        | ((uint32_t)rx[2] << 16)) & T300_BUTTON_MASK;
    const bool active_high = gpio_inputs_get_invert(6) != 0;
    const uint32_t decoded = active_high ? raw : ((~raw) & T300_BUTTON_MASK);

    if (__atomic_exchange_n(&s_reset_debounce, false, __ATOMIC_ACQ_REL)) {
        s_candidate_state = 0;
        for (uint8_t bit = 0; bit < 24; ++bit) s_sample_count[bit] = 0;
    }

    if (t300_buttons_is_enabled() && gpio_inputs_get_mode(6) == GPIO_INPUT_HEF4021) {
        __atomic_store_n(&s_raw_frame, raw, __ATOMIC_RELEASE);
        __atomic_store_n(&s_state, debounce(decoded), __ATOMIC_RELEASE);
        __atomic_add_fetch(&s_success_count, 1U, __ATOMIC_RELAXED);
    }
    __atomic_store_n(&s_reading, false, __ATOMIC_RELEASE);
    return true;
}

extern "C" bool t300_buttons_is_enabled(void) {
    return __atomic_load_n(&s_enabled, __ATOMIC_ACQUIRE);
}

extern "C" bool t300_buttons_set_enabled(bool enabled) {
    if (enabled && gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) return false;
    __atomic_store_n(&s_enabled, enabled, __ATOMIC_RELEASE);
    __atomic_store_n(&s_state, 0U, __ATOMIC_RELEASE);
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

extern "C" uint32_t t300_buttons_get_state(void) {
    return __atomic_load_n(&s_state, __ATOMIC_ACQUIRE) & T300_BUTTON_MASK;
}

extern "C" uint32_t t300_buttons_get_raw_frame(void) {
    return __atomic_load_n(&s_raw_frame, __ATOMIC_ACQUIRE) & T300_BUTTON_MASK;
}

extern "C" uint32_t t300_buttons_get_error_count(void) {
    return __atomic_load_n(&s_error_count, __ATOMIC_RELAXED);
}

extern "C" uint32_t t300_buttons_get_success_count(void) {
    return __atomic_load_n(&s_success_count, __ATOMIC_RELAXED);
}

extern "C" int t300_buttons_save(int *writes_out, int *errors_out) {
    const uint32_t mask = t300_buttons_get_mask();
    int errors = 0;
    int writes = 0;
    if (!write_if_changed(ADR_T300_MASK_LO, (uint16_t)(mask & 0xFFFFU))) ++errors;
    ++writes;
    if (!write_if_changed(ADR_T300_MASK_HI, (uint16_t)((mask >> 16) & 0x00FFU))) ++errors;
    ++writes;
    if (writes_out) *writes_out = writes;
    if (errors_out) *errors_out = errors;
    return errors == 0 ? 1 : 0;
}

extern "C" void t300_buttons_merge_hid(uint64_t *buttons) {
    if (!buttons || !t300_buttons_is_enabled()
        || gpio_inputs_get_mode(6) != GPIO_INPUT_HEF4021) return;
    const uint64_t state = (uint64_t)(t300_buttons_get_state() & t300_buttons_get_mask());
    *buttons |= state << 8;
}

extern "C" bool t300_buttons_is_reading(void) {
    return __atomic_load_n(&s_reading, __ATOMIC_ACQUIRE);
}
