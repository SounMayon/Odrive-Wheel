#ifndef FLASH_GUARD_H_
#define FLASH_GUARD_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FLASH_GUARD_ALLOWED = 0,
    FLASH_GUARD_NOT_READY,
    FLASH_GUARD_BUSY,
    FLASH_GUARD_ARMED,
    FLASH_GUARD_REQUESTED,
    FLASH_GUARD_ACTIVE,
} flash_guard_verdict_t;

typedef struct {
    bool armed;
    bool state_requested;
    bool state_active;
} flash_guard_axis_t;

typedef struct {
    uint32_t blocked;
    uint32_t arm_refused;
    uint32_t arm_in_progress;
    flash_guard_verdict_t last_block;
    bool storage_ready;
    bool busy;
} flash_guard_t;

flash_guard_verdict_t flash_guard_check(const flash_guard_axis_t *axes,
                                        size_t axis_count, bool busy);
bool flash_guard_try_begin(flash_guard_t *guard,
                           const flash_guard_axis_t *axes, size_t axis_count);
/* Explicit destructive recovery may run while storage_ready is false, but it
 * still requires every axis idle and no flash/arm reservation in progress. */
bool flash_guard_try_begin_recovery(flash_guard_t *guard,
                                   const flash_guard_axis_t *axes,
                                   size_t axis_count);
void flash_guard_finish(flash_guard_t *guard);
void flash_guard_set_storage_ready(flash_guard_t *guard, bool ready);

// Reserve an arming attempt before releasing the mechanical brake. Flash
// acquisition sees this reservation until the motor state has been updated.
bool flash_guard_arm_begin(flash_guard_t *guard);
void flash_guard_arm_end(flash_guard_t *guard);

const char *flash_guard_verdict_name(flash_guard_verdict_t verdict);
void flash_guard_format_status(const flash_guard_t *guard,
                               flash_guard_verdict_t now,
                               char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif

#endif
