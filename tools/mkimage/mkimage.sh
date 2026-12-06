#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Builds the pedal's SD card image (sd-card-layout spec, design D2):
#   MBR with four 4 MiB-aligned FAT32 partitions of 64, 64, 64 and 256 MiB
#   1 Boot      pinned Raspberry Pi firmware, config.txt, bootloader kernel8.img,
#               16384 reserved sectors holding the boot-state record (both copies)
#   2 Slot A    app.bin
#   3 Slot B    app.bin
#   4 Settings  default settings document
# and ends with a check of the finished image.
#
# Called by `make image`. mtools formats the partitions and copies the files
# inside the image file, so no root rights or loop devices are needed. The
# layout, the MBR, the boot-state record and the settings come from
# pedal_image, which uses the firmware's own definitions in core/.

set -euo pipefail

usage() {
    cat <<'EOF'
Usage: tools/mkimage/mkimage.sh --output <image> --bootloader <kernel8.img>
                                --app <app.bin> --tool <pedal_image>
                                [--effect-settings <json>]

  --output           image file to write (replaced only when the build succeeds)
  --bootloader       bootloader, copied to partition 1 as kernel8.img
  --app              application image, copied to partitions 2 and 3 as app.bin
  --tool             the pedal_image host tool (built by `make image`)
  --effect-settings  effect section of the default settings (default: {})

The Raspberry Pi firmware comes from $PEDAL_TOOLCHAIN/rpi-firmware/<tag>/
(default: toolchain/ at the repository root), with the tag and the SHA-256 of
each file from tools/toolchain.lock.
EOF
}

die() {
    echo "mkimage: $*" >&2
    exit 1
}

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "$script_dir/../.." && pwd)"
lock_file="$repo_root/tools/toolchain.lock"
config_file="$script_dir/config.txt"
toolchain="${PEDAL_TOOLCHAIN:-$repo_root/toolchain}"

output=""
bootloader=""
app=""
tool=""
effect_settings=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --output) output="${2:-}"; shift 2 ;;
        --bootloader) bootloader="${2:-}"; shift 2 ;;
        --app) app="${2:-}"; shift 2 ;;
        --tool) tool="${2:-}"; shift 2 ;;
        --effect-settings) effect_settings="${2:-}"; shift 2 ;;
        --help) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done
[[ -n "$output" && -n "$bootloader" && -n "$app" && -n "$tool" ]] || { usage >&2; exit 2; }

[[ -x "$tool" ]] || die "pedal_image not found: $tool"
[[ -f "$bootloader" ]] || die "bootloader not found: $bootloader (run 'make bootloader')"
[[ -f "$app" ]] || die "app.bin not found: $app (run 'make app', or pass APP_BIN=<file>)"

for program in mformat mcopy mdir mtype; do
    command -v "$program" >/dev/null 2>&1 ||
        die "'$program' not found: install mtools (macOS: brew install mtools; Debian/Ubuntu: apt install mtools)"
done
# Image partitions have no floppy geometry, and a user's ~/.mtoolsrc must not
# change the result.
export MTOOLS_SKIP_CHECK=1
export MTOOLSRC=/dev/null

sha256_of() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d' ' -f1
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "$1" | cut -d' ' -f1
    else
        die "neither 'sha256sum' nor 'shasum' is available."
    fi
}

# --- pinned firmware ---------------------------------------------------------------

[[ -f "$lock_file" ]] || die "lock file not found: $lock_file"
firmware_tag=""
firmware_names=()
firmware_sums=()
while read -r kind first second _; do
    case "$kind" in
        firmware-tag) firmware_tag="$first" ;;
        firmware) firmware_names+=("$first"); firmware_sums+=("$second") ;;
    esac
done < <(sed 's/#.*//' "$lock_file")
[[ -n "$firmware_tag" ]] || die "no firmware-tag in $lock_file"
[[ ${#firmware_names[@]} -gt 0 ]] || die "no firmware files in $lock_file"

firmware_dir="$toolchain/rpi-firmware/$firmware_tag"
firmware_paths=()
for i in "${!firmware_names[@]}"; do
    path="$firmware_dir/${firmware_names[$i]}"
    [[ -f "$path" ]] ||
        die "firmware file missing: $path; run 'make toolchain' (tools/setup-toolchain.sh)"
    [[ "$(sha256_of "$path")" == "${firmware_sums[$i]}" ]] ||
        die "firmware file altered (SHA-256 differs from $lock_file): $path; run 'make toolchain' (tools/setup-toolchain.sh)"
    firmware_paths+=("$path")
done

# --- layout ------------------------------------------------------------------------

# Lines "image <sectors>" and "<partition> <first sector> <sectors> <reserved>".
layout="$("$tool" layout)"
image_sectors=""
first_sector=()
partition_sectors=()
reserved_sectors=()
while read -r number first sectors reserved; do
    if [[ "$number" == image ]]; then
        image_sectors="$first"
    else
        first_sector[number]="$first"
        partition_sectors[number]="$sectors"
        reserved_sectors[number]="$reserved"
    fi
done <<<"$layout"
[[ -n "$image_sectors" && ${#first_sector[@]} -eq 4 ]] || die "unexpected layout from $tool"

labels=("" BOOT SLOT_A SLOT_B SETTINGS)
sector_size=512

partial="$output.partial"
work_dir="$(mktemp -d "${TMPDIR:-/tmp}/pedal-image.XXXXXX")"
cleanup() {
    rm -f "$partial" "$work_dir"/*
    rmdir "$work_dir" 2>/dev/null || true
}
trap cleanup EXIT

# mtools addresses a partition inside the image as <file>@@<byte offset>.
volume() {
    echo "$partial@@$((first_sector[$1] * sector_size))"
}

mkdir -p "$(dirname "$output")"
rm -f "$partial"
dd if=/dev/zero of="$partial" bs="$sector_size" count=0 seek="$image_sectors" 2>/dev/null
"$tool" mbr "$partial"

# Fixed serial numbers keep the volumes the same from build to build. The
# geometry (-h, -s) is nominal: the firmware and FatFs address by LBA.
for number in 1 2 3 4; do
    mformat -i "$(volume "$number")" -F \
        -T "${partition_sectors[number]}" -R "${reserved_sectors[number]}" \
        -H "${first_sector[number]}" -h 64 -s 32 \
        -N "$(printf '5044%04X' "$number")" -v "${labels[number]}" ::
done

# The boot state sits in raw sectors of partition 1's reserved region, which
# no file can reach.
"$tool" boot-state "$partial" "$app"

mcopy -i "$(volume 1)" "${firmware_paths[@]}" ::/
mcopy -i "$(volume 1)" "$config_file" ::/config.txt
mcopy -i "$(volume 1)" "$bootloader" ::/kernel8.img
mcopy -i "$(volume 2)" "$app" ::/app.bin
mcopy -i "$(volume 3)" "$app" ::/app.bin
if [[ -n "$effect_settings" ]]; then
    "$tool" settings "$work_dir" "$effect_settings"
else
    "$tool" settings "$work_dir"
fi
mcopy -i "$(volume 4)" "$work_dir"/* ::/

# --- check -------------------------------------------------------------------------

# Files: exactly the expected ones on each partition.
expect_files() {
    local number="$1"
    shift
    local expected actual
    expected="$(printf '::/%s\n' "$@" | LC_ALL=C sort)"
    actual="$(mdir -i "$(volume "$number")" -b ::/ | LC_ALL=C sort)"
    [[ "$actual" == "$expected" ]] ||
        die "partition $number holds unexpected files:"$'\n'"$actual"$'\n'"expected:"$'\n'"$expected"
}
expect_files 1 "${firmware_names[@]}" config.txt kernel8.img
expect_files 2 app.bin
expect_files 3 app.bin
expect_files 4 "$(cd "$work_dir" && echo *)"

# Contents: each copied file reads back byte for byte.
expect_content() {
    mtype -i "$(volume "$1")" "::/$2" | cmp -s - "$3" ||
        die "partition $1: $2 differs from $3"
}
for i in "${!firmware_names[@]}"; do
    expect_content 1 "${firmware_names[$i]}" "${firmware_paths[$i]}"
done
expect_content 1 config.txt "$config_file"
expect_content 1 kernel8.img "$bootloader"
expect_content 2 app.bin "$app"
expect_content 3 app.bin "$app"

# Layout: MBR, FAT32 boot sectors, reserved region, boot-state record.
"$tool" check "$partial" "$app"

mv "$partial" "$output"
echo "mkimage: $output ($((image_sectors * sector_size / 1024 / 1024)) MiB)"
