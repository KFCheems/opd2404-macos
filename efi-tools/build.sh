#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="${1:-$SCRIPT_DIR/out}"
mkdir -p "$OUT_DIR"

COMMON_CFLAGS=(
  --target=aarch64-unknown-windows
  -ffreestanding
  -fno-stack-protector
  -fno-builtin
  -fshort-wchar
  -mno-red-zone
  -O2
  -Wall
  -Wextra
)

echo "[1/2] Building SpmiButtons.efi (EFI boot service driver)..."
clang "${COMMON_CFLAGS[@]}" -c "$SCRIPT_DIR/spmi_buttons.c" -o "$OUT_DIR/spmi_buttons.obj"
lld-link \
  /subsystem:efi_boot_service_driver \
  /entry:efi_main \
  /nodefaultlib \
  /opt:ref \
  /out:"$OUT_DIR/SpmiButtons.efi" \
  "$OUT_DIR/spmi_buttons.obj"

echo "[2/2] Building SlotSwitch.efi (EFI application)..."
clang "${COMMON_CFLAGS[@]}" -c "$SCRIPT_DIR/slot_switch.c" -o "$OUT_DIR/slot_switch.obj"
lld-link \
  /subsystem:efi_application \
  /entry:efi_main \
  /nodefaultlib \
  /opt:ref \
  /out:"$OUT_DIR/SlotSwitch.efi" \
  "$OUT_DIR/slot_switch.obj"

rm -f "$OUT_DIR/spmi_buttons.obj" "$OUT_DIR/slot_switch.obj"
ls -la "$OUT_DIR/SpmiButtons.efi" "$OUT_DIR/SlotSwitch.efi"
