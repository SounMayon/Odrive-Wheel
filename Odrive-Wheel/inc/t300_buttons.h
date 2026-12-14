#ifndef T300_BUTTONS_H_
#define T300_BUTTONS_H_

#include <stdbool.h>
#include <stdint.h>

#define T300_BUTTON_MASK 0x00FFFFFFUL

typedef struct {
    uint32_t raw;
    uint32_t state;
    uint32_t age_ms;
    uint32_t success_count;
    uint32_t error_count;
    uint32_t contention_count;
    bool has_sample;
    bool enabled;
} t300_buttons_snapshot_t;

#ifdef __cplusplus
extern "C" {
#endif

void t300_buttons_init(void);
bool t300_buttons_update(void);
bool t300_buttons_is_enabled(void);
bool t300_buttons_set_enabled(bool enabled);
uint32_t t300_buttons_get_mask(void);
void t300_buttons_set_mask(uint32_t mask);
bool t300_buttons_mask_valid(void);
uint32_t t300_buttons_get_state(void);
uint32_t t300_buttons_get_raw_frame(void);
uint32_t t300_buttons_get_error_count(void);
uint32_t t300_buttons_get_contention_count(void);
uint32_t t300_buttons_get_success_count(void);
bool t300_buttons_has_sample(void);
uint32_t t300_buttons_get_sample_age_ms(void);
void t300_buttons_get_snapshot(t300_buttons_snapshot_t *snapshot);
int t300_buttons_save(int *writes_out, int *errors_out);
// Read the committed EEPROM mask independently of the current RAM mask.
int t300_buttons_read_saved_mask(uint32_t *mask_out);
void t300_buttons_merge_hid(uint64_t *buttons);
bool t300_buttons_is_reading(void);

#ifdef __cplusplus
}
#endif

#endif
