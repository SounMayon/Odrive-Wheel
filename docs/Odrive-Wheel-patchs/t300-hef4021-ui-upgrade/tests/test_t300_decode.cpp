#include <cassert>
#include <cstdint>
#include <cstdio>

#include "t300_buttons.h"

int main() {
    uint8_t released[T300_SPI_FRAME_BYTES] = {0xA5, 0xFF, 0xFF, 0xFF};
    assert(t300_buttons_decode_frame(released) == 0x00000000UL);

    uint8_t pressed[T300_SPI_FRAME_BYTES] = {0x5A, 0x00, 0x00, 0x00};
    assert(t300_buttons_decode_frame(pressed) == T300_BUTTON_MASK);

    /* Every one of the 24 input positions must survive independently. */
    for (uint8_t bit = 0; bit < T300_BUTTON_COUNT; ++bit) {
        uint8_t frame[T300_SPI_FRAME_BYTES] = {0x00, 0xFF, 0xFF, 0xFF};
        frame[1 + (bit / 8)] &= (uint8_t)~(1u << (bit % 8));
        const uint32_t expected = (uint32_t)1u << bit;
        assert(t300_buttons_decode_frame(frame) == expected);
    }

    /* Prefix/ID byte is not part of the 24-button result. */
    uint8_t a[T300_SPI_FRAME_BYTES] = {0x00, 0xFE, 0xFD, 0xFB};
    uint8_t b[T300_SPI_FRAME_BYTES] = {0xFF, 0xFE, 0xFD, 0xFB};
    assert(t300_buttons_decode_frame(a) == t300_buttons_decode_frame(b));

    std::puts("T300 decoder tests: PASS (24 bits, inversion, prefix discard)");
    return 0;
}
