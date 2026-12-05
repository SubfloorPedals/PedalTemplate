#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Installs the external build inputs pinned in tools/toolchain.lock:
#   $PEDAL_TOOLCHAIN/rpi-firmware/<tag>/   Raspberry Pi boot files
#   $PEDAL_TOOLCHAIN/gcc-aarch64/          Arm GNU Toolchain (aarch64-none-elf)
#
# PEDAL_TOOLCHAIN defaults to toolchain/ at the repository root. Every file is
# checked against its SHA-256 from the lock file; nothing is installed on a
# mismatch. Running the script again with an unchanged lock file downloads
# nothing.

set -euo pipefail

usage() {
    cat <<'EOF'
Usage: tools/setup-toolchain.sh [--check] [--help]

Downloads and verifies the pinned Raspberry Pi firmware and AArch64 compiler
into $PEDAL_TOOLCHAIN (default: toolchain/ at the repository root).

  --check   Verify the installation only; download nothing. Exits with
            status 1 if anything is missing or does not match the lock file.
  --help    Show this help.
EOF
}

mode=install
for arg in "$@"; do
    case "$arg" in
        --check) mode=check ;;
        -h|--help) usage; exit 0 ;;
        *) echo "setup-toolchain: unknown option: $arg" >&2; usage >&2; exit 2 ;;
    esac
done

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
lock_file="$repo_root/tools/toolchain.lock"
toolchain="${PEDAL_TOOLCHAIN:-$repo_root/toolchain}"

firmware_base_url="https://raw.githubusercontent.com/raspberrypi/firmware"
gcc_base_url="https://developer.arm.com/-/media/Files/downloads/gnu"

die() { echo "setup-toolchain: error: $*" >&2; exit 1; }
info() { echo "setup-toolchain: $*"; }

missing_hint() {
    if [[ "$mode" == check ]]; then
        echo "setup-toolchain: $1 Run tools/setup-toolchain.sh to install it." >&2
        exit 1
    fi
}

for tool in curl tar; do
    command -v "$tool" >/dev/null 2>&1 || die "'$tool' is required but not installed."
done
if [[ "$(uname -s)" == Linux ]] && ! command -v xz >/dev/null 2>&1; then
    die "'xz' is required to unpack the compiler archive but not installed."
fi

sha256_of() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d' ' -f1
    elif command -v shasum >/dev/null 2>&1; then
        shasum -a 256 "$1" | cut -d' ' -f1
    else
        die "neither 'sha256sum' nor 'shasum' is available."
    fi
}

# download <url> <destination> [quiet]
download() {
    local progress=(--progress-bar)
    [[ "${3:-}" == quiet ]] && progress=(--silent --show-error)
    curl --fail --location --retry 3 --proto '=https' --tlsv1.2 \
        "${progress[@]}" --output "$2" "$1"
}

# verify <file> <expected sha256>: deletes the file and fails on a mismatch.
verify() {
    local actual
    actual="$(sha256_of "$1")"
    if [[ "$actual" != "$2" ]]; then
        rm -f "$1"
        die "SHA-256 mismatch for $(basename "$1"): expected $2, got $actual."
    fi
}

# --- Read the lock file ------------------------------------------------------

[[ -f "$lock_file" ]] || die "lock file not found: $lock_file"

firmware_tag=""
firmware_files=()
firmware_sums=()
gcc_version=""
gcc_hosts=()
gcc_archives=()
gcc_sums=()

while read -r kind a b c _; do
    case "$kind" in
        ''|'#'*) ;;
        firmware-tag) firmware_tag="$a" ;;
        firmware) firmware_files+=("$a"); firmware_sums+=("$b") ;;
        gcc-version) gcc_version="$a" ;;
        gcc) gcc_hosts+=("$a"); gcc_archives+=("$b"); gcc_sums+=("$c") ;;
        *) die "unknown record '$kind' in $lock_file" ;;
    esac
done < "$lock_file"

[[ -n "$firmware_tag" ]] || die "no firmware-tag in $lock_file"
[[ ${#firmware_files[@]} -gt 0 ]] || die "no firmware files in $lock_file"
[[ -n "$gcc_version" ]] || die "no gcc-version in $lock_file"

# --- Raspberry Pi firmware ---------------------------------------------------

install_firmware() {
    local dir="$toolchain/rpi-firmware/$firmware_tag"
    local i file sum
    for i in "${!firmware_files[@]}"; do
        file="${firmware_files[$i]}"
        sum="${firmware_sums[$i]}"
        if [[ -f "$dir/$file" && "$(sha256_of "$dir/$file")" == "$sum" ]]; then
            continue
        fi
        missing_hint "firmware file $dir/$file is missing or does not match the lock file."
        mkdir -p "$dir"
        info "downloading firmware $firmware_tag/boot/$file"
        download "$firmware_base_url/$firmware_tag/boot/$file" "$dir/.$file.part" quiet
        verify "$dir/.$file.part" "$sum"
        mv -f "$dir/.$file.part" "$dir/$file"
    done
    info "firmware $firmware_tag OK ($dir)"
}

# --- Arm GNU Toolchain -------------------------------------------------------

host_id() {
    local os cpu
    case "$(uname -s)" in
        Darwin) os=darwin ;;
        Linux) os=linux ;;
        *) os="$(uname -s)" ;;
    esac
    case "$(uname -m)" in
        arm64|aarch64) cpu="$([[ $os == darwin ]] && echo arm64 || echo aarch64)" ;;
        x86_64|amd64) cpu=x86_64 ;;
        *) cpu="$(uname -m)" ;;
    esac
    echo "$os-$cpu"
}

install_gcc() {
    local host archive="" sum="" i
    host="$(host_id)"
    for i in "${!gcc_hosts[@]}"; do
        if [[ "${gcc_hosts[$i]}" == "$host" ]]; then
            archive="${gcc_archives[$i]}"
            sum="${gcc_sums[$i]}"
        fi
    done
    [[ -n "$archive" ]] || die "no Arm GNU Toolchain $gcc_version for host '$host' in the lock file (supported: ${gcc_hosts[*]})."

    local dir="$toolchain/gcc-aarch64"
    local stamp="$dir/.pedal-installed"
    local compiler="$dir/bin/aarch64-none-elf-gcc"
    if [[ -x "$compiler" && -f "$stamp" && "$(cat "$stamp")" == "$archive $sum" ]]; then
        info "compiler $gcc_version OK ($dir)"
        return
    fi
    missing_hint "compiler $gcc_version is not installed in $dir."

    local downloads="$toolchain/.downloads"
    local staging="$toolchain/.gcc-aarch64.staging"
    mkdir -p "$downloads"
    info "downloading $archive"
    download "$gcc_base_url/$gcc_version/binrel/$archive" "$downloads/$archive.part"
    verify "$downloads/$archive.part" "$sum"
    mv -f "$downloads/$archive.part" "$downloads/$archive"

    info "unpacking $archive"
    rm -rf "$staging"
    mkdir -p "$staging"
    tar -xJf "$downloads/$archive" -C "$staging" --strip-components=1
    [[ -x "$staging/bin/aarch64-none-elf-gcc" ]] || die "unpacked archive has no bin/aarch64-none-elf-gcc."

    rm -rf "$dir"
    mv "$staging" "$dir"
    echo "$archive $sum" > "$stamp"
    rm -f "$downloads/$archive"
    rmdir "$downloads" 2>/dev/null || true
    info "compiler $gcc_version OK ($dir)"
}

install_firmware
install_gcc
info "toolchain ready in $toolchain"
