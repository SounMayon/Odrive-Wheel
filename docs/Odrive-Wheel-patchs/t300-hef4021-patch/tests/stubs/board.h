#pragma once
#include <cstddef>
#include <cstdint>
struct GPIO_TypeDef { int unused; };
extern GPIO_TypeDef test_gpio_b;
#define GPIOB (&test_gpio_b)
#define GPIO_PIN_2 (1u << 2)
struct SPI_InitTypeDef {
    uint32_t Mode, Direction, DataSize, CLKPolarity, CLKPhase, NSS;
    uint32_t BaudRatePrescaler, FirstBit, TIMode, CRCCalculation, CRCPolynomial;
};
struct SPI_HandleTypeDef { SPI_InitTypeDef Init; };
extern SPI_HandleTypeDef hspi3;
class Stm32Gpio {
public:
    Stm32Gpio(GPIO_TypeDef*, uint16_t) {}
    bool config(uint32_t, uint32_t, uint32_t) { return true; }
    void write(bool) {}
};
class Stm32SpiArbiter {
public:
    bool transfer_latch_high(SPI_InitTypeDef, Stm32Gpio, uint8_t*, size_t,
                             uint32_t, uint32_t);
};
extern Stm32SpiArbiter& ext_spi_arbiter;
