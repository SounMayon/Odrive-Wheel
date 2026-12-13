#include "effects_flash_store.h"

effects_flash_result_t effects_flash_store_write(
    const effects_flash_item_t *items, unsigned count,
    effects_flash_write_fn write_value, void *context) {
    effects_flash_result_t result = {0U, 0U};
    if ((!items && count != 0U) || !write_value) {
        result.errors = 1U;
        return result;
    }
    for (unsigned i = 0U; i < count; ++i) {
        ++result.writes;
        if (write_value(context, items[i].address, items[i].value) == 0)
            ++result.errors;
    }
    return result;
}
