
#include "stm32_spi_arbiter.hpp"
#include "stm32_system.h"
#include "utils.hpp"
#include <cmsis_os.h>

bool equals(const SPI_InitTypeDef& lhs, const SPI_InitTypeDef& rhs) {
  return (lhs.Mode == rhs.Mode)
      && (lhs.Direction == rhs.Direction)
      && (lhs.DataSize == rhs.DataSize)
      && (lhs.CLKPolarity == rhs.CLKPolarity)
      && (lhs.CLKPhase == rhs.CLKPhase)
      && (lhs.NSS == rhs.NSS)
      && (lhs.BaudRatePrescaler == rhs.BaudRatePrescaler)
      && (lhs.FirstBit == rhs.FirstBit)
      && (lhs.TIMode == rhs.TIMode)
      && (lhs.CRCCalculation == rhs.CRCCalculation)
      && (lhs.CRCPolynomial == rhs.CRCPolynomial);
}

bool Stm32SpiArbiter::acquire_task(SpiTask* task) {
    return !__atomic_exchange_n(&task->is_in_use, true, __ATOMIC_SEQ_CST);
}

void Stm32SpiArbiter::release_task(SpiTask* task) {
    task->is_in_use = false;
}

bool Stm32SpiArbiter::start() {
    if (!task_list_) {
        return false;
    }

    SpiTask& task = *task_list_;
    if (!equals(task.config, hspi_->Init)) {
        HAL_SPI_DeInit(hspi_);
        hspi_->Init = task.config;
        HAL_SPI_Init(hspi_);
        __HAL_SPI_ENABLE(hspi_);
    }
    task.ncs_gpio.write(false);
    
    HAL_StatusTypeDef status = HAL_ERROR;

    if (hspi_->hdmatx->State != HAL_DMA_STATE_READY || hspi_->hdmarx->State != HAL_DMA_STATE_READY) {
        // This can happen if the DMA or interrupt priorities are not configured properly.
        status = HAL_BUSY;
    } else if (task.tx_buf && task.rx_buf) {
        status = HAL_SPI_TransmitReceive_DMA(hspi_, (uint8_t*)task.tx_buf, task.rx_buf, task.length);
    } else if (task.tx_buf) {
        status = HAL_SPI_Transmit_DMA(hspi_, (uint8_t*)task.tx_buf, task.length);
    } else if (task.rx_buf) {
        status = HAL_SPI_Receive_DMA(hspi_, task.rx_buf, task.length);
    }

    if (status != HAL_OK) {
        task.ncs_gpio.write(true);
    }

    return status == HAL_OK;
}

void Stm32SpiArbiter::transfer_async(SpiTask* task) {
    if (!task) return;
    task->next = nullptr;
    bool should_start = false;
    CRITICAL_SECTION() {
        SpiTask** ptr = &task_list_;
        while (*ptr)
            ptr = &(*ptr)->next;
        *ptr = task;
        if (!bus_reserved_ && !async_active_) {
            async_active_ = true;
            should_start = true;
        }
    }
    if (should_start) start_async_queue();
}

void Stm32SpiArbiter::start_async_queue() {
    for (;;) {
        if (start()) return;

        SpiTask* failed = nullptr;
        bool retry = false;
        CRITICAL_SECTION() {
            if (async_active_ && task_list_) {
                failed = task_list_;
                task_list_ = task_list_->next;
                async_active_ = false;
                if (task_list_ && !bus_reserved_) {
                    async_active_ = true;
                    retry = true;
                }
            }
        }
        if (failed && failed->on_complete)
            (*failed->on_complete)(failed->on_complete_ctx, false);
        if (!retry) return;
    }
}

// Transfer POLLED (sem DMA, sem arbiter async). Usa HAL_SPI_TransmitReceive
// blocking, igual ao firmware v0.5.1 que comprovadamente funciona na MKS Mini.
// O DMA async do v0.5.6 travava: DMA ISR nao disparava no nosso HW (conflito
// com DMA streams do USB OTG? priorities IRQ? MSP init?). Confirmado via
// odrv.testspi! (HAL_SPI polled direto funciona, arbiter+DMA nao).
bool Stm32SpiArbiter::transfer(SPI_InitTypeDef config, Stm32Gpio ncs_gpio, const uint8_t* tx_buf, uint8_t* rx_buf, size_t length, uint32_t timeout_ms, bool* contended) {
    if (contended) *contended = false;
    if (!hspi_) return false;

    // Reserve atomically against both another polled reader and the async DMA
    // queue. A missed encoder sample is preferable to reconfiguring SPI while
    // another device is clocking data.
    bool reserved = false;
    CRITICAL_SECTION() {
        if (!bus_reserved_ && !async_active_ && !task_list_
            && HAL_SPI_GetState(hspi_) == HAL_SPI_STATE_READY) {
            bus_reserved_ = true;
            reserved = true;
        }
    }
    if (!reserved) {
        if (contended) *contended = true;
        return false;
    }

    // Reconfiguração LEVE do SPI (só CR1/CR2), NÃO HAL_SPI_DeInit/Init.
    // O MT6835 (SPI mode 3) e o DRV8301 (mode 1) diferem só na polaridade do
    // clock, então a config muda a cada switch encoder<->DRV. Um DeInit/Init
    // completo refaz MspInit (GPIO + clock + DMA) e, chamado a 8 kHz no ISR de
    // alta prioridade, sufoca a CPU e derruba o loop USB/FFB — o HID OUT caía
    // de ~670 Hz pra 2-45 Hz. GPIO/clock/DMA já foram inicializados no boot
    // (MX_SPI3_Init); só precisamos reescrever os registros de protocolo,
    // exatamente como HAL_SPI_Init faz, mas sem o MspInit. Custa alguns
    // registradores (<1 µs) em vez de dezenas de µs.
    if (!equals(config, hspi_->Init)) {
        __HAL_SPI_DISABLE(hspi_);
        hspi_->Init = config;
        WRITE_REG(hspi_->Instance->CR1,
                  (config.Mode | config.Direction | config.DataSize |
                   config.CLKPolarity | config.CLKPhase | (config.NSS & SPI_CR1_SSM) |
                   config.BaudRatePrescaler | config.FirstBit | config.CRCCalculation));
        WRITE_REG(hspi_->Instance->CR2,
                  (((config.NSS >> 16U) & SPI_CR2_SSOE) | config.TIMode));
        __HAL_SPI_ENABLE(hspi_);
    }

    // Assert CS
    ncs_gpio.write(false);

    // Polled transfer
    HAL_StatusTypeDef st = HAL_ERROR;
    if (tx_buf && rx_buf) {
        st = HAL_SPI_TransmitReceive(hspi_, (uint8_t*)tx_buf, rx_buf, length, timeout_ms);
    } else if (tx_buf) {
        st = HAL_SPI_Transmit(hspi_, (uint8_t*)tx_buf, length, timeout_ms);
    } else if (rx_buf) {
        st = HAL_SPI_Receive(hspi_, rx_buf, length, timeout_ms);
    }

    // Release CS
    ncs_gpio.write(true);

    bool start_queued = false;
    CRITICAL_SECTION() {
        bus_reserved_ = false;
        if (task_list_ && !async_active_) {
            async_active_ = true;
            start_queued = true;
        }
    }
    if (start_queued) start_async_queue();
    return st == HAL_OK;
}

bool Stm32SpiArbiter::transfer_latch_high(SPI_InitTypeDef config,
                                           Stm32Gpio latch_gpio,
                                           uint8_t* rx_buf,
                                           size_t length,
                                           uint32_t latch_high_us,
                                           uint32_t timeout_ms,
                                           bool* contended) {
    if (contended) *contended = false;
    if (!hspi_ || !latch_gpio || !rx_buf || length == 0 || length > 0xFFFFU)
        return false;

    bool reserved = false;
    CRITICAL_SECTION() {
        if (!bus_reserved_ && !async_active_ && !task_list_
            && HAL_SPI_GetState(hspi_) == HAL_SPI_STATE_READY) {
            bus_reserved_ = true;
            reserved = true;
        }
    }
    if (!reserved) {
        if (contended) *contended = true;
        latch_gpio.write(true);
        return false;
    }

    // Keep GPIO, DMA and IRQ setup intact. Match EAGABRIEL's lightweight SPI
    // register update; do not call HAL_SPI_DeInit/Init on the encoder path.
    if (!equals(config, hspi_->Init)) {
        __HAL_SPI_DISABLE(hspi_);
        hspi_->Init = config;
        WRITE_REG(hspi_->Instance->CR1,
                  (config.Mode | config.Direction | config.DataSize |
                   config.CLKPolarity | config.CLKPhase | (config.NSS & SPI_CR1_SSM) |
                   config.BaudRatePrescaler | config.FirstBit | config.CRCCalculation));
        WRITE_REG(hspi_->Instance->CR2,
                  (((config.NSS >> 16U) & SPI_CR2_SSOE) | config.TIMode));
        __HAL_SPI_ENABLE(hspi_);
    }

    // PL high captures the three parallel bytes; PL low enables serial shift.
    latch_gpio.write(true);
    if (latch_high_us != 0) delay_us(latch_high_us);
    latch_gpio.write(false);
    delay_us(3U);
    const HAL_StatusTypeDef status = HAL_SPI_Receive(
        hspi_, rx_buf, (uint16_t)length, timeout_ms);
    latch_gpio.write(true);

    bool start_queued = false;
    CRITICAL_SECTION() {
        bus_reserved_ = false;
        if (task_list_ && !async_active_) {
            async_active_ = true;
            start_queued = true;
        }
    }
    if (start_queued) start_async_queue();
    return status == HAL_OK;
}

void Stm32SpiArbiter::on_complete() {
    if (!task_list_) {
        return; // this should not happen
    }

    // Wrap up transfer
    task_list_->ncs_gpio.write(true);
    if (task_list_->on_complete) {
        (*task_list_->on_complete)(task_list_->on_complete_ctx, true);
    }

    // Start next task if any. A task may have been appended by the callback,
    // so remove the completed head only after that callback returns.
    SpiTask* next = nullptr;
    CRITICAL_SECTION() {
        task_list_ = task_list_->next;
        next = task_list_;
        if (!next) async_active_ = false;
    }
    if (next) {
        start_async_queue();
    }
}
