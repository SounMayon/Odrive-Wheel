#ifndef __DRV8301_SPI_POLICY_H
#define __DRV8301_SPI_POLICY_H

#include <stdbool.h>

typedef enum {
    DRV8301_SPI_SUCCESS = 0,
    DRV8301_SPI_CONTENDED,
    DRV8301_SPI_HARDWARE_ERROR
} Drv8301SpiResult;

static inline Drv8301SpiResult drv8301_spi_classify(bool transfer_ok,
                                                     bool contended) {
    if (transfer_ok) return DRV8301_SPI_SUCCESS;
    return contended ? DRV8301_SPI_CONTENDED : DRV8301_SPI_HARDWARE_ERROR;
}

#endif
