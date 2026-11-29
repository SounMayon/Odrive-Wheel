#ifndef T300_BUTTONS_H_
#define T300_BUTTONS_H_

#include <stdbool.h>
#include <stdint.h>

/*
 * Thrustmaster T300 RS button board: three HEF4021BT in cascade.
 * The Thrustmaster/OpenFFBoard wire format contains one leading ID byte,
 * followed by the 24 button bits. The firmware therefore clocks 4 bytes,
 * discards byte 0, inverts the remaining 24 bits, and reports 1=pressed.
 */
#define T300_BUTTON_COUNT          24u
#define T300_BUTTON_MASK           0x00FFFFFFUL
#define T300_SPI_FRAME_BYTES       4u

/*
 * Keep the existing Odrive-Wheel GPIO button indexes (normally 0..39)
 * unchanged. T300 buttons occupy HID Button 41..64 (bits 40..63).
 */
#define T300_HID_FIRST_BIT         40u

#ifdef __cplusplus
extern "C" {
#endif

/* Configure PB2/GPIO6 as the active-high parallel-load (PL/LATCH) output. */
void t300_buttons_init(void);

/*
 * Read one 4-byte Thrustmaster frame through the shared SPI3 arbiter.
 * Returns true when a fresh frame was acquired; false when SPI3 was busy
 * or the HAL transfer failed. On failure the last valid state is retained.
 */
bool t300_buttons_update(void);

/* Last valid button state, bit 0..23; 1 means pressed. */
uint32_t t300_buttons_get_state(void);

/* Last complete 32-bit wire frame, bytes packed little-endian. */
uint32_t t300_buttons_get_raw_frame(void);

/* Number of failed/skipped acquisition attempts since initialization. */
uint32_t t300_buttons_get_error_count(void);

/* Convert the 24 buttons into their assigned positions in the 64-bit HID mask. */
uint64_t t300_buttons_get_hid_mask(void);

#ifdef __cplusplus
}
#endif

/*
 * Pure decoder shared with the native unit test.
 * rx[0] is the Thrustmaster identification/prefix byte and is discarded.
 * rx[1..3] are 24 active-low button bits, LSB-first within each byte.
 */
static inline uint32_t t300_buttons_decode_frame(const uint8_t rx[T300_SPI_FRAME_BYTES]) {
    if (rx == 0) {
        return 0;
    }

    const uint32_t wire = ((uint32_t)rx[0])
                        | ((uint32_t)rx[1] << 8)
                        | ((uint32_t)rx[2] << 16)
                        | ((uint32_t)rx[3] << 24);

    const uint32_t command_bits = (wire >> 8) & T300_BUTTON_MASK;
    return (~command_bits) & T300_BUTTON_MASK;
}

#endif /* T300_BUTTONS_H_ */
