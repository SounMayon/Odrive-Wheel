#!/usr/bin/env python3
"""Apply the T300 RS / HEF4021 patch to an Odrive-Wheel source checkout.

Targets the public Odrive-Wheel main tree inspected on 2026-11-02
(commit a2beb5cfc9e42a103f42e0aa1cb5e2b8daf5c6a2). The script first checks
all expected anchors, then writes any file; it refuses partial/ambiguous edits.
"""
from __future__ import annotations

import argparse
import datetime as _dt
import shutil
import subprocess
import sys
from pathlib import Path

BASE_COMMIT = "a2beb5cfc9e42a103f42e0aa1cb5e2b8daf5c6a2"


def replace_once(text: str, old: str, new: str, label: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(f"{label}: expected exactly one patch anchor, found {count}")
    return text.replace(old, new, 1)


def read_text(root: Path, rel: str) -> str:
    path = root / rel
    if not path.is_file():
        raise RuntimeError(f"Missing expected file: {rel}")
    return path.read_text(encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=".", help="Odrive-Wheel repository root (folder containing Odrive-Wheel/ and ODrive-fw-v0.5.6/)")
    parser.add_argument("--dry-run", action="store_true", help="check all anchors without changing files")
    parser.add_argument("--allow-dirty", action="store_true", help="allow pre-existing modifications to target files")
    args = parser.parse_args()

    kit = Path(__file__).resolve().parent
    root = Path(args.repo).resolve()
    project = root / "Odrive-Wheel"
    firmware = root / "ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware"

    if not project.is_dir() or not firmware.is_dir():
        print("ERROR: --repo must point to the Odrive-Wheel repository root.", file=sys.stderr)
        print("Expected Odrive-Wheel/ and ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/.", file=sys.stderr)
        return 2

    try:
        head = subprocess.check_output(["git", "-C", str(root), "rev-parse", "HEAD"], text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        head = "(Git HEAD unavailable)"

    if head not in (BASE_COMMIT, "(Git HEAD unavailable)"):
        print(f"NOTE: checkout HEAD is {head}; patch anchors were inspected against {BASE_COMMIT}.")

    target_paths = [
        "Odrive-Wheel/Makefile",
        "Odrive-Wheel/src/ffb_task.cpp",
        "Odrive-Wheel/src/gpio_inputs.cpp",
        "Odrive-Wheel/inc/gpio_inputs.h",
        "ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.hpp",
        "ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp",
    ]
    new_paths = ["Odrive-Wheel/inc/t300_buttons.h", "Odrive-Wheel/src/t300_buttons.cpp"]

    if not args.allow_dirty:
        try:
            changed = subprocess.check_output(
                ["git", "-C", str(root), "status", "--porcelain", "--", *target_paths, *new_paths],
                text=True,
                stderr=subprocess.DEVNULL,
            ).strip()
        except Exception:
            changed = ""
        if changed:
            raise RuntimeError("Target files already have local changes. Commit/stash them first, or rerun with --allow-dirty.\n" + changed)

    # Prepare all modified file contents in memory. Nothing is written until
    # every unique anchor and all new-file destinations have been validated.
    modified: dict[str, str] = {}

    arb_h = read_text(root, "ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.hpp")
    arb_h = replace_once(
        arb_h,
        "    /**\n     * @brief Completion method to be called from HAL_SPI_TxCpltCallback,",
        "    /**\n     * @brief Captures a parallel-load register whose PL/LATCH is active HIGH,\n     *        then receives bytes over this arbiter's shared SPI bus.\n     *\n     * Unlike transfer(), this method does not use an active-low chip-select.\n     * It uses the same re-entrancy guard as the other polled transfers.\n     */\n    bool transfer_latch_high(SPI_InitTypeDef config, Stm32Gpio latch_gpio,\n                             uint8_t* rx_buf, size_t length,\n                             uint32_t latch_high_us, uint32_t timeout_ms);\n\n    /**\n     * @brief Completion method to be called from HAL_SPI_TxCpltCallback,",
        "stm32_spi_arbiter.hpp declaration",
    )
    modified["ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.hpp"] = arb_h

    arb_cpp = read_text(root, "ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp")
    arb_method = r'''

// Polling transfer for active-HIGH parallel-load devices (e.g. T300 HEF4021BT).
// The caller supplies a PL/LATCH GPIO instead of an active-low SPI CS pin.
bool Stm32SpiArbiter::transfer_latch_high(SPI_InitTypeDef config,
                                           Stm32Gpio latch_gpio,
                                           uint8_t* rx_buf,
                                           size_t length,
                                           uint32_t latch_high_us,
                                           uint32_t timeout_ms) {
    if (!hspi_ || !latch_gpio || !rx_buf || length == 0 || length > 0xFFFFU) {
        return false;
    }

    // Never change SPI3 while another polled caller is using it.
    if (__atomic_exchange_n(&in_transfer_, true, __ATOMIC_ACQUIRE)) {
        return false;
    }

    bool ok = false;

    // The current Odrive-Wheel build uses polled transfers. If an asynchronous
    // queue is ever enabled, do not steal the peripheral from that queue.
    bool queue_busy = false;
    CRITICAL_SECTION() {
        queue_busy = (task_list_ != nullptr);
    }
    if (queue_busy || HAL_SPI_GetState(hspi_) != HAL_SPI_STATE_READY) {
        latch_gpio.write(false);
        __atomic_store_n(&in_transfer_, false, __ATOMIC_RELEASE);
        return false;
    }

    // Reconfigure only SPI CR1/CR2. Do not DeInit/Init: that would re-run MSP
    // initialization and disturb the existing SPI3 GPIO/DMA setup.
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

    // HEF4021 PL is active HIGH: capture parallel inputs, then return LOW
    // before clocking the serial stream. It is not an active-low CS signal.
    latch_gpio.write(true);
    if (latch_high_us != 0) {
        delay_us(latch_high_us);
    }
    latch_gpio.write(false);

    // In 2-line master mode HAL_SPI_Receive generates the clocks while reading
    // MISO. The T300 profile uses 8-bit, LSB-first, CPOL=0, CPHA=1EDGE.
    const HAL_StatusTypeDef status = HAL_SPI_Receive(
        hspi_, rx_buf, (uint16_t)length, timeout_ms);
    ok = (status == HAL_OK);

    // Leave PL inactive on every completed path and release the arbiter guard.
    latch_gpio.write(false);
    __atomic_store_n(&in_transfer_, false, __ATOMIC_RELEASE);
    return ok;
}
'''
    arb_cpp = replace_once(
        arb_cpp,
        "void Stm32SpiArbiter::on_complete() {",
        arb_method + "\nvoid Stm32SpiArbiter::on_complete() {",
        "stm32_spi_arbiter.cpp method",
    )
    modified["ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp"] = arb_cpp

    ffb = read_text(root, "Odrive-Wheel/src/ffb_task.cpp")
    ffb = replace_once(
        ffb,
        'extern "C" {\n#include "gpio_inputs.h"\n}\n',
        'extern "C" {\n#include "gpio_inputs.h"\n}\n#include "t300_buttons.h"\n',
        "ffb_task.cpp include",
    )
    ffb = replace_once(
        ffb,
        "    gpio_inputs_init();\n\n    s_effects_calc =",
        "    gpio_inputs_init();\n    t300_buttons_init();  // T300 RS: SPI3 + GPIO6/PB2 PL output\n\n    s_effects_calc =",
        "ffb_task.cpp initialization",
    )
    ffb = replace_once(
        ffb,
        "            gpio_inputs_update_report(&rpt.buttons, &rpt.RX, &rpt.RY, &rpt.RZ, &rpt.Slider);\n",
        "            gpio_inputs_update_report(&rpt.buttons, &rpt.RX, &rpt.RY, &rpt.RZ, &rpt.Slider);\n"
        "            // Poll T300 at 250 Hz, not on every 1 kHz HID report.\n"
        "            static uint8_t t300_poll_divider = 0;\n"
        "            if (++t300_poll_divider >= 4) {\n"
        "                t300_poll_divider = 0;\n"
        "                (void)t300_buttons_update();  // Busy SPI: retain last valid state.\n"
        "            }\n"
        "            // T300 buttons use HID bits 40..63; existing GPIO indexes stay unchanged.\n"
        "            rpt.buttons |= t300_buttons_get_hid_mask();\n",
        "ffb_task.cpp report integration",
    )
    modified["Odrive-Wheel/src/ffb_task.cpp"] = ffb

    gpio_h = read_text(root, "Odrive-Wheel/inc/gpio_inputs.h")
    gpio_h = replace_once(
        gpio_h,
        "//   GPIO 6 = PB2 (sem ADC)     — APENAS button (digital only)",
        "//   GPIO 6 = PB2 (sem ADC)     — reservado ao PL/LATCH dos HEF4021 T300",
        "gpio_inputs.h GPIO6 comment",
    )
    gpio_h = replace_once(
        gpio_h,
        "#define GPIO_INPUTS_COUNT    5\n",
        "#define GPIO_INPUTS_COUNT    5  // slot 4 retained for EEPROM layout; GPIO6/PB2 is reserved\n#define GPIO_INPUT_T300_LATCH_IDX  4  // internal slot for GPIO6/PB2\n#define GPIO_INPUT_T300_LATCH_INST 6  // GPIO6/PB2 is reserved by the T300 SPI driver\n",
        "gpio_inputs.h reserved instance constant",
    )
    modified["Odrive-Wheel/inc/gpio_inputs.h"] = gpio_h

    gpio_cpp = read_text(root, "Odrive-Wheel/src/gpio_inputs.cpp")
    gpio_cpp = replace_once(
        gpio_cpp,
        "        case 6: return 4;\n",
        "        case 6: return -1; // GPIO6/PB2 reserved for the T300 HEF4021 PL/LATCH\n",
        "gpio_inputs.cpp GPIO6 mapping",
    )
    gpio_cpp = replace_once(
        gpio_cpp,
        "    if (idx0 < 0 || idx0 >= GPIO_INPUTS_COUNT) return;\n",
        "    if (idx0 < 0 || idx0 >= GPIO_INPUTS_COUNT) return;\n"
        "    if (idx0 == GPIO_INPUT_T300_LATCH_IDX) return; // reserved T300 LATCH: never reconfigure PB2 here\n",
        "gpio_inputs.cpp apply_pin_mode guard",
    )
    gpio_cpp = replace_once(
        gpio_cpp,
        "    uint16_t v;\n    for (int i = 0; i < GPIO_INPUTS_COUNT; i++) {\n        if (Flash_Read(s_addr_cfg[i], &v, false) && v != 0xFFFF) {\n",
        "    uint16_t v;\n    for (int i = 0; i < GPIO_INPUTS_COUNT; i++) {\n"
        "        if (i == GPIO_INPUT_T300_LATCH_IDX) continue; // do not restore the old GPIO6 EEPROM config\n"
        "        if (Flash_Read(s_addr_cfg[i], &v, false) && v != 0xFFFF) {\n",
        "gpio_inputs.cpp EEPROM load guard",
    )
    gpio_cpp = replace_once(
        gpio_cpp,
        "    int writes = 0, errors = 0;\n    for (int i = 0; i < GPIO_INPUTS_COUNT; i++) {\n        if (!Flash_Write(s_addr_cfg[i],\n",
        "    int writes = 0, errors = 0;\n    for (int i = 0; i < GPIO_INPUTS_COUNT; i++) {\n"
        "        if (i == GPIO_INPUT_T300_LATCH_IDX) continue; // GPIO6 is owned by the T300 LATCH driver\n"
        "        if (!Flash_Write(s_addr_cfg[i],\n",
        "gpio_inputs.cpp EEPROM save guard",
    )
    gpio_cpp = replace_once(
        gpio_cpp,
        "    for (int i = 0; i < GPIO_INPUTS_COUNT; i++) {\n        // c eh REFERENCIA mutavel pra permitir autocal escrever em amin/amax\n",
        "    for (int i = 0; i < GPIO_INPUTS_COUNT; i++) {\n"
        "        if (i == GPIO_INPUT_T300_LATCH_IDX) continue; // GPIO6/PB2 is not a generic HID input anymore\n"
        "        // c eh REFERENCIA mutavel pra permitir autocal escrever em amin/amax\n",
        "gpio_inputs.cpp report loop guard",
    )
    modified["Odrive-Wheel/src/gpio_inputs.cpp"] = gpio_cpp

    makefile = read_text(root, "Odrive-Wheel/Makefile")
    makefile = replace_once(
        makefile,
        "  src/gpio_inputs.cpp \\\n",
        "  src/gpio_inputs.cpp \\\n  src/t300_buttons.cpp \\\n",
        "Makefile source list",
    )
    modified["Odrive-Wheel/Makefile"] = makefile

    # Validate destinations for new files before writing anything.
    new_file_sources = {
        "Odrive-Wheel/inc/t300_buttons.h": kit / "files/Odrive-Wheel/inc/t300_buttons.h",
        "Odrive-Wheel/src/t300_buttons.cpp": kit / "files/Odrive-Wheel/src/t300_buttons.cpp",
    }
    for rel, source in new_file_sources.items():
        if (root / rel).exists():
            raise RuntimeError(f"Refusing to overwrite existing new-file destination: {rel}")
        if not source.is_file():
            raise RuntimeError(f"Patch bundle is missing: {source}")

    if args.dry_run:
        print("DRY RUN PASS: every target file and unique insertion point was found.")
        print(f"Base inspected: {BASE_COMMIT}")
        print("Files that would be modified:")
        for rel in sorted(modified):
            print("  M " + rel)
        for rel in sorted(new_file_sources):
            print("  A " + rel)
        return 0

    stamp = _dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    backup_root = root.parent / (root.name + ".t300-patch-backup") / stamp
    backup_root.mkdir(parents=True, exist_ok=False)

    for rel, content in modified.items():
        path = root / rel
        backup = backup_root / rel
        backup.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, backup)
        path.write_text(content, encoding="utf-8", newline="")

    for rel, source in new_file_sources.items():
        destination = root / rel
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, destination)

    print("PATCH APPLIED.")
    print(f"Backups of modified originals: {backup_root}")
    print("Next: run git diff --check, then the native decoder test and firmware build.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)
