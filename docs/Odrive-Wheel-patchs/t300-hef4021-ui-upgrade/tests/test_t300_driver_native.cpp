#include <cassert>
#include <cstdint>
#include <cstdio>
#include "board.h"
#include "stm32f4xx_hal.h"
#include "t300_buttons.h"

GPIO_TypeDef test_gpio_b{};
SPI_HandleTypeDef hspi3{};
static Stm32SpiArbiter mock_arbiter;
Stm32SpiArbiter& ext_spi_arbiter = mock_arbiter;
static bool mock_transfer_ok = true;

bool Stm32SpiArbiter::transfer_latch_high(SPI_InitTypeDef config, Stm32Gpio,
                                           uint8_t* rx, size_t length,
                                           uint32_t latch_us, uint32_t timeout_ms) {
    assert(config.DataSize == SPI_DATASIZE_8BIT);
    assert(config.FirstBit == SPI_FIRSTBIT_LSB);
    assert(config.CLKPolarity == SPI_POLARITY_LOW);
    assert(config.CLKPhase == SPI_PHASE_1EDGE);
    assert(length == 4 && latch_us == 5 && timeout_ms == 1);
    if (!mock_transfer_ok) return false;
    // ID/prefix 0xA5 followed by all released, then bit 0 active-low pressed.
    rx[0] = 0xA5; rx[1] = 0xFE; rx[2] = 0xFF; rx[3] = 0xFF;
    return true;
}

int main() {
    t300_buttons_init();
    assert(t300_buttons_is_initialized());
    assert(t300_buttons_get_success_count() == 0);
    assert(t300_buttons_get_error_count() == 0);

    assert(t300_buttons_update());
    assert(t300_buttons_get_success_count() == 1);
    assert(t300_buttons_get_raw_frame() == 0xFFFFFEA5UL);
    assert(t300_buttons_get_state() == 0x000001UL);
    assert(t300_buttons_get_hid_mask() == (uint64_t(1) << 40));

    // A skipped/failed SPI transaction increments the error counter but
    // must retain the last valid frame and must not increment success.
    mock_transfer_ok = false;
    assert(!t300_buttons_update());
    assert(t300_buttons_get_success_count() == 1);
    assert(t300_buttons_get_error_count() == 1);
    assert(t300_buttons_get_state() == 0x000001UL);

    std::puts("T300 driver native integration: PASS (ready/success/error/cache)");
    return 0;
}
