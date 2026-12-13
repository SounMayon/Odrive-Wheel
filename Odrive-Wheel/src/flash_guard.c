#include "flash_guard.h"

#include <stdio.h>

flash_guard_verdict_t flash_guard_check(const flash_guard_axis_t *axes,
                                        size_t axis_count, bool busy) {
    if (busy) return FLASH_GUARD_BUSY;

    flash_guard_verdict_t verdict = FLASH_GUARD_ALLOWED;
    for (size_t i = 0; i < axis_count; ++i) {
        if (axes[i].armed) return FLASH_GUARD_ARMED;
        if (axes[i].state_requested) {
            verdict = FLASH_GUARD_REQUESTED;
        } else if (axes[i].state_active && verdict == FLASH_GUARD_ALLOWED) {
            verdict = FLASH_GUARD_ACTIVE;
        }
    }
    return verdict;
}

bool flash_guard_try_begin(flash_guard_t *guard,
                           const flash_guard_axis_t *axes, size_t axis_count) {
    if (!guard->storage_ready) {
        ++guard->blocked;
        guard->last_block = FLASH_GUARD_NOT_READY;
        return false;
    }
    const bool occupied = guard->busy || guard->arm_in_progress != 0;
    const flash_guard_verdict_t verdict =
        flash_guard_check(axes, axis_count, occupied);
    if (verdict != FLASH_GUARD_ALLOWED) {
        ++guard->blocked;
        guard->last_block = verdict;
        return false;
    }
    guard->busy = true;
    return true;
}

bool flash_guard_try_begin_recovery(flash_guard_t *guard,
                                    const flash_guard_axis_t *axes,
                                    size_t axis_count) {
    const bool occupied = guard->busy || guard->arm_in_progress != 0;
    const flash_guard_verdict_t verdict =
        flash_guard_check(axes, axis_count, occupied);
    if (verdict != FLASH_GUARD_ALLOWED) {
        ++guard->blocked;
        guard->last_block = verdict;
        return false;
    }
    guard->busy = true;
    return true;
}

void flash_guard_finish(flash_guard_t *guard) {
    guard->busy = false;
}

void flash_guard_set_storage_ready(flash_guard_t *guard, bool ready) {
    guard->storage_ready = ready;
}

bool flash_guard_arm_begin(flash_guard_t *guard) {
    if (!guard->storage_ready || guard->busy
        || guard->arm_in_progress == UINT32_MAX) {
        ++guard->arm_refused;
        return false;
    }
    ++guard->arm_in_progress;
    return true;
}

void flash_guard_arm_end(flash_guard_t *guard) {
    if (guard->arm_in_progress != 0) {
        --guard->arm_in_progress;
    }
}

const char *flash_guard_verdict_name(flash_guard_verdict_t verdict) {
    switch (verdict) {
        case FLASH_GUARD_ALLOWED: return "allowed";
        case FLASH_GUARD_NOT_READY: return "notready";
        case FLASH_GUARD_BUSY: return "busy";
        case FLASH_GUARD_ARMED: return "armed";
        case FLASH_GUARD_REQUESTED: return "requested";
        case FLASH_GUARD_ACTIVE: return "active";
    }
    return "unknown";
}

void flash_guard_format_status(const flash_guard_t *guard,
                               flash_guard_verdict_t now,
                               char *buf, size_t buf_size) {
    if (!buf || buf_size == 0) return;
    (void)snprintf(buf, buf_size,
                   "now=%s busy=%u arming=%lu blocked=%lu last=%s armrefused=%lu",
                   flash_guard_verdict_name(now), guard->busy ? 1U : 0U,
                   (unsigned long)guard->arm_in_progress,
                   (unsigned long)guard->blocked,
                   guard->blocked == 0 ? "none"
                                       : flash_guard_verdict_name(guard->last_block),
                   (unsigned long)guard->arm_refused);
}
