#include "t300_buttons.h"

#include "board.h"
#include "stm32f4xx_hal.h"

namespace {

/* MKS XDrive Mini V1.0 / ODrive board v3.6: SPI3 SCK=PC10, MISO=PC11. */
Stm32Gpio s_t300_latch_gpio{GPIOB, GPIO_PIN_2};  // GPIO6 / PB2, active HIGH

volatile uint32_t s_t300_buttons = 0;
volatile uint32_t s_t300_raw_frame = 0xFFFFFFFFUL;
volatile uint32_t s_t300_error_count = 0;
bool s_t300_initialized = false;

SPI_InitTypeDef make_t300_spi_config(void) {
    SPI_InitTypeDef config = {};
    config.Mode = SPI_MODE_MASTER;
    config.Direction = SPI_DIRECTION_2LINES;
    config.DataSize = SPI_DATASIZE_8BIT;
    config.CLKPolarity = SPI_POLARITY_LOW;
    config.CLKPhase = SPI_PHASE_1EDGE;       // Thrustmaster HEF4021 mode 0
    config.NSS = SPI_NSS_SOFT;
    config.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_32;
    config.FirstBit = SPI_FIRSTBIT_LSB;      // required by T300 button stream
    config.TIMode = SPI_TIMODE_DISABLE;
    config.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    config.CRCPolynomial = 10;
    return config;
}

} // namespace

extern "C" void t300_buttons_init(void) {
    /* GPIOB is normally enabled by MX_GPIO_Init; enabling it again is safe. */
    __HAL_RCC_GPIOB_CLK_ENABLE();

    s_t300_initialized = s_t300_latch_gpio.config(
        GPIO_MODE_OUTPUT_PP,
        GPIO_NOPULL,
        GPIO_SPEED_FREQ_LOW
    );

    /* HEF4021 parallel-load is inactive LOW between scans. */
    s_t300_latch_gpio.write(false);

    s_t300_buttons = 0;
    s_t300_raw_frame = 0xFFFFFFFFUL;
    s_t300_error_count = 0;
}

extern "C" bool t300_buttons_update(void) {
    if (!s_t300_initialized) {
        __atomic_add_fetch(&s_t300_error_count, 1u, __ATOMIC_RELAXED);
        return false;
    }

    uint8_t rx[T300_SPI_FRAME_BYTES] = {0, 0, 0, 0};
    const SPI_InitTypeDef config = make_t300_spi_config();

    /*
     * PL is not a conventional active-low SPI chip-select. The arbiter method
     * raises PL for 5 us, lowers it, then clocks four bytes through SPI3.
     * If another SPI3 client currently owns the bus, this call is skipped and
     * the previous button state remains valid for the next HID report.
     */
    const bool ok = ext_spi_arbiter.transfer_latch_high(
        config,
        s_t300_latch_gpio,
        rx,
        sizeof(rx),
        5,      // PL HIGH pulse, microseconds
        1       // HAL timeout, milliseconds
    );

    if (!ok) {
        __atomic_add_fetch(&s_t300_error_count, 1u, __ATOMIC_RELAXED);
        return false;
    }

    const uint32_t wire = ((uint32_t)rx[0])
                        | ((uint32_t)rx[1] << 8)
                        | ((uint32_t)rx[2] << 16)
                        | ((uint32_t)rx[3] << 24);
    const uint32_t buttons = t300_buttons_decode_frame(rx);

    __atomic_store_n(&s_t300_raw_frame, wire, __ATOMIC_RELEASE);
    __atomic_store_n(&s_t300_buttons, buttons, __ATOMIC_RELEASE);
    return true;
}

extern "C" uint32_t t300_buttons_get_state(void) {
    return __atomic_load_n(&s_t300_buttons, __ATOMIC_ACQUIRE);
}

extern "C" uint32_t t300_buttons_get_raw_frame(void) {
    return __atomic_load_n(&s_t300_raw_frame, __ATOMIC_ACQUIRE);
}

extern "C" uint32_t t300_buttons_get_error_count(void) {
    return __atomic_load_n(&s_t300_error_count, __ATOMIC_ACQUIRE);
}

extern "C" uint64_t t300_buttons_get_hid_mask(void) {
    return ((uint64_t)t300_buttons_get_state()) << T300_HID_FIRST_BIT;
}
