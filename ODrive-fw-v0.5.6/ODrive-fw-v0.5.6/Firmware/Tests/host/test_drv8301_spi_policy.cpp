#include "Drivers/DRV8301/drv8301_spi_policy.h"

#include <cassert>

int main() {
    assert(drv8301_spi_classify(true, false) == DRV8301_SPI_SUCCESS);
    assert(drv8301_spi_classify(false, true) == DRV8301_SPI_CONTENDED);
    assert(drv8301_spi_classify(false, false) == DRV8301_SPI_HARDWARE_ERROR);
    // A contention indication cannot override a completed successful transfer.
    assert(drv8301_spi_classify(true, true) == DRV8301_SPI_SUCCESS);
    return 0;
}
