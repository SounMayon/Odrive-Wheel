#ifndef T300_BUTTONS_H_
#define T300_BUTTONS_H_

#include <stdbool.h>
#include <stdint.h>

#define T300_BUTTON_MASK 0x00FFFFFFUL

#ifdef __cplusplus
extern "C" {
#endif

void t300_buttons_init(void);
bool t300_buttons_update(void);
bool t300_buttons_is_enabled(void);
bool t300_buttons_set_enabled(bool enabled);
uint32_t t300_buttons_get_mask(void);
void t300_buttons_set_mask(uint32_t mask);
uint32_t t300_buttons_get_state(void);
uint32_t t300_buttons_get_raw_frame(void);
uint32_t t300_buttons_get_error_count(void);
uint32_t t300_buttons_get_success_count(void);
int t300_buttons_save(int *writes_out, int *errors_out);
void t300_buttons_merge_hid(uint64_t *buttons);
bool t300_buttons_is_reading(void);

#ifdef __cplusplus
}
#endif

#endif // T300_BUTTONS_H_
