#include "flash_guard.h"

#include <cassert>
#include <cstring>

int main() {
    flash_guard_t guard{};
    flash_guard_axis_t axes[2]{};

    assert(!flash_guard_try_begin(&guard, axes, 2));
    assert(guard.last_block == FLASH_GUARD_NOT_READY);
    assert(!flash_guard_arm_begin(&guard));
    flash_guard_set_storage_ready(&guard, true);
    assert(flash_guard_check(axes, 2, false) == FLASH_GUARD_ALLOWED);
    assert(flash_guard_try_begin(&guard, axes, 2));
    assert(!flash_guard_arm_begin(&guard));
    assert(guard.arm_refused == 2);
    flash_guard_finish(&guard);

    // Explicit recovery can run when storage is untrusted but still cannot
    // overlap motion or an arming transition.
    flash_guard_t recovery_guard{};
    flash_guard_set_storage_ready(&recovery_guard, false);
    assert(flash_guard_try_begin_recovery(&recovery_guard, axes, 2));
    flash_guard_finish(&recovery_guard);
    axes[0].state_active = true;
    assert(!flash_guard_try_begin_recovery(&recovery_guard, axes, 2));
    axes[0].state_active = false;
    flash_guard_set_storage_ready(&recovery_guard, true);
    assert(flash_guard_arm_begin(&recovery_guard));
    assert(!flash_guard_try_begin_recovery(&recovery_guard, axes, 2));
    flash_guard_arm_end(&recovery_guard);

    // The arm reservation closes the window before Motor::arm publishes
    // is_armed_: a flash operation must not begin during that transition.
    assert(flash_guard_arm_begin(&guard));
    assert(!flash_guard_try_begin(&guard, axes, 2));
    assert(guard.last_block == FLASH_GUARD_BUSY);
    assert(guard.blocked == 2);
    flash_guard_arm_end(&guard);
    assert(flash_guard_try_begin(&guard, axes, 2));
    flash_guard_finish(&guard);

    axes[0].state_active = true;
    assert(flash_guard_check(axes, 2, false) == FLASH_GUARD_ACTIVE);
    assert(!flash_guard_try_begin(&guard, axes, 2));
    axes[0].state_requested = true;
    assert(flash_guard_check(axes, 2, false) == FLASH_GUARD_REQUESTED);
    axes[1].armed = true;
    assert(flash_guard_check(axes, 2, false) == FLASH_GUARD_ARMED);

    char status[128]{};
    flash_guard_format_status(&guard, FLASH_GUARD_ARMED, status, sizeof(status));
    assert(std::strstr(status, "now=armed") != nullptr);
    assert(std::strstr(status, "blocked=3") != nullptr);
    assert(std::strstr(status, "armrefused=2") != nullptr);
    return 0;
}
