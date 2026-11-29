#!/usr/bin/env python3
"""Add T300 HEF4021 live telemetry to Odrive-Wheel firmware and web UI.

Run from the extracted repository root (folder containing Odrive-Wheel/):
  python apply_t300_ui_patch.py --repo . --dry-run
  python apply_t300_ui_patch.py --repo .

Requires the earlier t300-hef4021-patch to have been applied.
"""
from __future__ import annotations
import argparse
from datetime import datetime
from pathlib import Path
import re
import shutil
import sys


def replace_once(text: str, old: str, new: str, label: str) -> str:
    n = text.count(old)
    if n != 1:
        raise RuntimeError(f"{label}: expected exactly one anchor, found {n}")
    return text.replace(old, new, 1)


def insert_after_regex_twice(text: str, pattern: str, replacement_fn, label: str) -> str:
    matches = list(re.finditer(pattern, text, flags=re.MULTILINE))
    if len(matches) != 2:
        raise RuntimeError(f"{label}: expected 2 language entries, found {len(matches)}")
    for m in reversed(matches):
        text = text[:m.start()] + replacement_fn(m.group(0), len(text[:m.start()])) + text[m.end():]
    return text


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", default=".", help="Repository root containing Odrive-Wheel/")
    ap.add_argument("--dry-run", action="store_true", help="Validate all anchors without writing")
    args = ap.parse_args()
    root = Path(args.repo).resolve()
    project = root / "Odrive-Wheel"
    paths = {
        "header": project / "inc/t300_buttons.h",
        "driver": project / "src/t300_buttons.cpp",
        "commands": project / "src/cmd_table.cpp",
        "html": project / "tools/odrive-wheel.html",
    }
    for p in paths.values():
        if not p.is_file():
            print(f"ERROR: required file not found: {p}", file=sys.stderr)
            return 2

    src = {k: p.read_text(encoding="utf-8") for k, p in paths.items()}
    if "t300_buttons_get_success_count" in src["header"] or "t300.status" in src["commands"]:
        print("ERROR: T300 UI telemetry patch appears to be already applied.", file=sys.stderr)
        return 3

    # 1) Add read-only telemetry accessors to the existing T300 driver.
    h = src["header"]
    h = replace_once(
        h,
        "uint32_t t300_buttons_get_error_count(void);\n",
        "uint32_t t300_buttons_get_error_count(void);\n"
        "\n"
        "/* Live diagnostics: successful scans and init state. */\n"
        "uint32_t t300_buttons_get_success_count(void);\n"
        "bool t300_buttons_is_initialized(void);\n",
        "t300_buttons.h diagnostic API",
    )

    c = src["driver"]
    c = replace_once(
        c,
        "volatile uint32_t s_t300_error_count = 0;\n",
        "volatile uint32_t s_t300_error_count = 0;\n"
        "volatile uint32_t s_t300_success_count = 0;\n",
        "t300_buttons.cpp diagnostic counters",
    )
    c = replace_once(
        c,
        "    s_t300_error_count = 0;\n",
        "    s_t300_error_count = 0;\n"
        "    s_t300_success_count = 0;\n",
        "t300_buttons.cpp diagnostic init",
    )
    c = replace_once(
        c,
        "    __atomic_store_n(&s_t300_buttons, buttons, __ATOMIC_RELEASE);\n"
        "    return true;\n",
        "    __atomic_store_n(&s_t300_buttons, buttons, __ATOMIC_RELEASE);\n"
        "    __atomic_add_fetch(&s_t300_success_count, 1u, __ATOMIC_RELAXED);\n"
        "    return true;\n",
        "t300_buttons.cpp successful scan telemetry",
    )
    c = replace_once(
        c,
        "extern \"C\" uint64_t t300_buttons_get_hid_mask(void) {\n",
        "extern \"C\" uint32_t t300_buttons_get_success_count(void) {\n"
        "    return __atomic_load_n(&s_t300_success_count, __ATOMIC_ACQUIRE);\n"
        "}\n\n"
        "extern \"C\" bool t300_buttons_is_initialized(void) {\n"
        "    return s_t300_initialized;\n"
        "}\n\n"
        "extern \"C\" uint64_t t300_buttons_get_hid_mask(void) {\n",
        "t300_buttons.cpp diagnostic getters",
    )

    # 2) Expose one compact, read-only status command over the existing CDC cmdparser.
    cmd = src["commands"]
    cmd = replace_once(
        cmd,
        '#include "cmdparser.h"\n',
        '#include "cmdparser.h"\n#include "t300_buttons.h"\n',
        "cmd_table.cpp T300 include",
    )
    cmd = replace_once(
        cmd,
        "// sys.reboot — Configurator às vezes oferece botão. Stub respondendo OK\n",
        "// T300 / HEF4021 — one cached snapshot; this command does NOT initiate an SPI read.\n"
        "// Format is intentionally compact so the Web Serial queue gets one reply per poll.\n"
        "static int h_t300_status(uint8_t, CmdType t, const char*, char *r, size_t s) {\n"
        "    if (t != CMD_TYPE_GET) return -1;\n"
        "    snprintf(r, s, \"ready=%u mask=%06lX raw=%08lX ok=%lu err=%lu\",\n"
        "        t300_buttons_is_initialized() ? 1u : 0u,\n"
        "        (unsigned long)t300_buttons_get_state(),\n"
        "        (unsigned long)t300_buttons_get_raw_frame(),\n"
        "        (unsigned long)t300_buttons_get_success_count(),\n"
        "        (unsigned long)t300_buttons_get_error_count());\n"
        "    return 0;\n"
        "}\n\n"
        "// sys.reboot — Configurator às vezes oferece botão. Stub respondendo OK\n",
        "cmd_table.cpp T300 handler",
    )
    cmd = replace_once(
        cmd,
        '    { "gpio",  "filt",         h_gpio_filt },         // último valor filtrado (debug/UI)\n',
        '    { "gpio",  "filt",         h_gpio_filt },         // último valor filtrado (debug/UI)\n'
        '    { "t300",  "status",       h_t300_status },      // cached 24-bit HEF4021 state + SPI counters\n',
        "cmd_table.cpp T300 command registration",
    )

    # 3) Web UI: GPIO6 is no longer a generic input; PB2 is the T300 latch line.
    page = src["html"]
    page = replace_once(
        page,
        "  6: { adc: false, name: 'PB2 (digital only)' },\n",
        "",
        "odrive-wheel.html GPIO6 removal from generic input list",
    )
    page = replace_once(
        page,
        "'inputs.subtitle':    'GPIOs 1-4 e 6 da MKS XDrive Mini configuráveis como inputs do joystick HID. GPIOs 1-4 suportam Button e Axis (têm ADC); GPIO 6 é digital, só Button.',",
        "'inputs.subtitle':    'GPIOs 1-4 configuráveis como inputs do joystick HID. GPIO6/PB2 fica reservado ao LATCH do T300.',",
        "odrive-wheel.html Portuguese GPIO subtitle",
    )
    page = replace_once(
        page,
        "'inputs.subtitle':    'MKS XDrive Mini GPIOs 1-4 and 6 configurable as joystick inputs via HID. GPIOs 1-4 support Button and Axis (ADC-capable); GPIO 6 is digital, Button only.',",
        "'inputs.subtitle':    'MKS XDrive Mini GPIOs 1-4 are configurable as HID joystick inputs. GPIO6/PB2 is reserved for the T300 LATCH signal.',",
        "odrive-wheel.html English GPIO subtitle",
    )
    if page.count("'inputs.subtitle':") != 2:
        raise RuntimeError("odrive-wheel.html: expected the PT and EN inputs.subtitle entries")

    # Insert matching PT/EN labels immediately after each subtitle entry.
    subtitle_re = r"^([ \t]*'inputs\.subtitle':[^\n]*\n)"
    found = list(re.finditer(subtitle_re, page, flags=re.MULTILINE))
    if len(found) != 2:
        raise RuntimeError(f"odrive-wheel.html: expected 2 subtitle anchors, found {len(found)}")
    labels = [
        "    'inputs.t300_title':       'Thrustmaster T300 RS — 3 × HEF4021BT',\n"
        "    'inputs.t300_subtitle':    '24 bits em tempo real. Os 15 botões físicos testados ocupam a faixa HID 41–64; os bits sem botão permanecem livres.',\n"
        "    'inputs.t300_pin_info':    'SPI3: PC10 / SCK · PC11 / MISO · GPIO6 / PB2 = LATCH · alimentação lógica 3,3 V',\n"
        "    'inputs.t300_status_wait': 'Aguardando telemetria do firmware…',\n"
        "    'inputs.t300_status_ok':   'Leitura ativa',\n"
        "    'inputs.t300_status_stale':'Última leitura antiga',\n"
        "    'inputs.t300_status_err':  'Telemetria indisponível — verifique o firmware',\n"
        "    'inputs.t300_pressed':     'Pressionado',\n"
        "    'inputs.t300_released':    'Solto',\n",
        "    'inputs.t300_title':       'Thrustmaster T300 RS — 3 × HEF4021BT',\n"
        "    'inputs.t300_subtitle':    '24 live bits. The 15 tested physical buttons occupy HID buttons 41–64; unused bits remain available.',\n"
        "    'inputs.t300_pin_info':    'SPI3: PC10 / SCK · PC11 / MISO · GPIO6 / PB2 = LATCH · 3.3 V logic supply',\n"
        "    'inputs.t300_status_wait': 'Waiting for firmware telemetry…',\n"
        "    'inputs.t300_status_ok':   'Reading active',\n"
        "    'inputs.t300_status_stale':'Last read is stale',\n"
        "    'inputs.t300_status_err':  'Telemetry unavailable — check firmware version',\n"
        "    'inputs.t300_pressed':     'Pressed',\n"
        "    'inputs.t300_released':    'Released',\n",
    ]
    for idx in (1, 0):
        m = found[idx]
        page = page[:m.end()] + labels[idx] + page[m.end():]

    polling_unit_old = "'inputs.status_polling_unit':   'Hz (5 polls/s × 4 GPIOs)',"
    if page.count(polling_unit_old) != 2:
        raise RuntimeError("odrive-wheel.html: expected PT and EN polling frequency labels")
    page = page.replace(
        polling_unit_old,
        "'inputs.status_polling_unit':   'Hz (5 polls/s × 4 GPIOs + T300)',",
    )

    # The UI's button grid is built dynamically; it displays HID buttons 41–64.
    page = replace_once(
        page,
        "  }).join('');\n\n  return `\n    <div class=\"debug-section\" style=\"grid-column:1/-1;\">\n",
        "  }).join('');\n\n"
        "  const t300Bits = Array.from({ length: 24 }, (_, bit) => {\n"
        "    const hid = 41 + bit;\n"
        "    return `<div class=\"t300-bit\" id=\"t300-bit-${bit}\">\n"
        "      <span>HID ${hid}</span><b id=\"t300-bit-state-${bit}\">—</b>\n"
        "    </div>`;\n"
        "  }).join('');\n\n"
        "  return `\n    <div class=\"debug-section\" style=\"grid-column:1/-1;\">\n",
        "odrive-wheel.html dynamic T300 grid",
    )
    page = replace_once(
        page,
        "    ${cards}\n  `;\n}\n\nfunction wireInputsTab() {\n",
        "    ${cards}\n\n"
        "    <div class=\"debug-section\" id=\"t300-panel\" style=\"grid-column:1/-1;\">\n"
        "      <h3 data-i18n=\"inputs.t300_title\">Thrustmaster T300 RS — 3 × HEF4021BT</h3>\n"
        "      <p style=\"color:var(--fg-muted);font-size:14px;margin:0 0 10px\" data-i18n=\"inputs.t300_subtitle\"></p>\n"
        "      <div id=\"t300-fw-status\" style=\"font-family:var(--font-mono);margin-bottom:8px\" data-i18n=\"inputs.t300_status_wait\">Waiting…</div>\n"
        "      <p style=\"font-size:12px;color:var(--fg-muted);margin:0 0 12px\" data-i18n=\"inputs.t300_pin_info\"></p>\n"
        "      <div id=\"t300-button-grid\" style=\"display:grid;grid-template-columns:repeat(auto-fill,minmax(92px,1fr));gap:8px\">${t300Bits}</div>\n"
        "      <div style=\"display:flex;flex-wrap:wrap;gap:14px;margin-top:14px;font:12px var(--font-mono);color:var(--fg-muted)\">\n"
        "        <span>OK: <b id=\"t300-ok-count\">—</b></span>\n"
        "        <span>Errors/skips: <b id=\"t300-err-count\">—</b></span>\n"
        "        <span>SPI rate: <b id=\"t300-rate\">—</b></span>\n"
        "        <span>Raw frame: <b id=\"t300-raw\">—</b></span>\n"
        "        <span>Mask: <b id=\"t300-mask\">—</b></span>\n"
        "      </div>\n"
        "    </div>\n"
        "  `;\n}\n\nfunction wireInputsTab() {\n",
        "odrive-wheel.html T300 panel",
    )

    # Append CSS to the page's single main style block.
    t300_css = "\n  /* T300 / HEF4021 live button monitor */\n" \
        "  .t300-bit { display:flex; flex-direction:column; gap:4px; min-height:54px; justify-content:center; padding:8px; border:1px solid var(--border); border-radius:7px; background:var(--bg-card-2); color:var(--fg-muted); font:12px var(--font-mono); text-align:center; }\n" \
        "  .t300-bit b { color:var(--fg); font-size:11px; font-weight:500; }\n" \
        "  .t300-bit.pressed { border-color:var(--ok); background:rgba(16,185,129,.16); color:var(--ok); box-shadow:0 0 0 1px rgba(16,185,129,.15) inset; }\n" \
        "  .t300-bit.pressed b { color:var(--ok); font-weight:700; }\n"
    page = replace_once(page, "</style>", t300_css + "</style>", "odrive-wheel.html T300 CSS")

    # Poll cached firmware state once per Inputs poll (the existing UI polls at 5 Hz).
    poll_anchor = (
        "      }\n"
        "    }\n"
        "  };\n\n"
        "  // Iniciar/parar polling — manual via botão no header de status. Não roda\n"
    )
    poll_replacement = (
        "      }\n"
        "    }\n\n"
        "    // T300 status is a cached snapshot: this query does not touch SPI3.\n"
        "    const tr = await sendOffb('t300.status?', false);\n"
        "    const tm = tr && tr.match(/\\|ready=(\\d+)\\s+mask=([0-9A-Fa-f]{6})\\s+raw=([0-9A-Fa-f]{8})\\s+ok=(\\d+)\\s+err=(\\d+)\\]/);\n"
        "    const statusEl = document.getElementById('t300-fw-status');\n"
        "    if (!tm) {\n"
        "      if (statusEl) statusEl.textContent = t('inputs.t300_status_err');\n"
        "    } else {\n"
        "      const ready = tm[1] === '1';\n"
        "      const mask = parseInt(tm[2], 16) >>> 0;\n"
        "      const okCount = Number(tm[4]);\n"
        "      const now = Date.now();\n"
        "      if (window._t300LastOkCount !== undefined && okCount !== window._t300LastOkCount) {\n"
        "        const delta = (okCount - window._t300LastOkCount) >>> 0;\n"
        "        const elapsed = now - (window._t300LastOkAdvance || now);\n"
        "        if (elapsed > 0 && delta > 0) window._t300Rate = delta * 1000 / elapsed;\n"
        "      }\n"
        "      if (window._t300LastOkCount !== okCount) { window._t300LastOkCount = okCount; window._t300LastOkAdvance = now; }\n"
        "      const stale = !window._t300LastOkAdvance || (now - window._t300LastOkAdvance) > 1200;\n"
        "      if (statusEl) statusEl.textContent = !ready ? t('inputs.t300_status_err') : (stale ? t('inputs.t300_status_stale') : t('inputs.t300_status_ok'));\n"
        "      for (let bit = 0; bit < 24; bit++) {\n"
        "        const pressed = !!(mask & (1 << bit));\n"
        "        const cell = document.getElementById('t300-bit-' + bit);\n"
        "        const label = document.getElementById('t300-bit-state-' + bit);\n"
        "        if (cell) cell.classList.toggle('pressed', pressed);\n"
        "        if (label) label.textContent = pressed ? t('inputs.t300_pressed') : t('inputs.t300_released');\n"
        "      }\n"
        "      const put = (id, value) => { const el = document.getElementById(id); if (el) el.textContent = value; };\n"
        "      put('t300-ok-count', tm[4]);\n"
        "      put('t300-err-count', tm[5]);\n"
        "      put('t300-rate', Number.isFinite(window._t300Rate) ? window._t300Rate.toFixed(0) + ' Hz' : '—');\n"
        "      put('t300-raw', '0x' + tm[3].toUpperCase());\n"
        "      put('t300-mask', '0x' + tm[2].toUpperCase());\n"
        "    }\n"
        "  };\n\n"
        "  // Iniciar/parar polling — manual via botão no header de status. Não roda\n"
    )
    page = replace_once(page, poll_anchor, poll_replacement, "odrive-wheel.html T300 live polling")

    changed = {
        paths["header"]: h,
        paths["driver"]: c,
        paths["commands"]: cmd,
        paths["html"]: page,
    }
    print("Validated changes:")
    for path, content in changed.items():
        old = path.read_text(encoding="utf-8")
        print(f"  {path.relative_to(root)}: {len(old)} -> {len(content)} characters")

    if args.dry_run:
        print("DRY RUN PASS: all anchors were found exactly once; no files changed.")
        return 0

    backup_root = root.parent / (root.name + ".t300-ui-backup") / datetime.now().strftime("%Y%m%d-%H%M%S")
    for path in changed:
        dest = backup_root / path.relative_to(root)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, dest)
    for path, content in changed.items():
        path.write_text(content, encoding="utf-8", newline="\n")
    print(f"\nPatch applied. Backup: {backup_root}")
    print("Next: run git diff --check, the native T300 tests, then build ARM firmware. Do not flash before build passes.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)
