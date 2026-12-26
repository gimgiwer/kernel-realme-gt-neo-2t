#!/usr/bin/env bash
# Universal kernel build script for Realme GT Neo 2T (RMX3357 / Dimensity 1200)
# Supports local environment and GitHub Actions CI runner

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ -f "$SCRIPT_DIR/../../Makefile" ]; then
    SRC_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
elif [ -f "$SCRIPT_DIR/../Makefile" ]; then
    SRC_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
elif [ -n "${GITHUB_WORKSPACE:-}" ] && [ -f "$GITHUB_WORKSPACE/Makefile" ]; then
    SRC_ROOT="$GITHUB_WORKSPACE"
else
    SRC_ROOT="$(pwd)"
fi

echo "=== Kernel Source Root: $SRC_ROOT ==="

# Tool paths and pinned SHA-256 digests
BUILD_TOOLS_DIR="$SRC_ROOT/scripts/build"
MAGISKBOOT="${MAGISKBOOT:-$BUILD_TOOLS_DIR/magiskboot}"
BOOT_TEMPLATE="${BOOT_TEMPLATE:-$BUILD_TOOLS_DIR/boot-rmx3357-stock-500.img}"
EXPECTED_BOOT_SHA256="07812d9d9498bc076562f864595dc4b6e3f5a2561aece1c97c951bce3b77bcd3"
EXPECTED_MAGISKBOOT_SHA256="1ef29846a363db25d3f277de5619e01878241ff3d9bf760bddda994419198dcc"

OUT_DIR="${OUT_DIR:-$SRC_ROOT/out}"
# Resolve caller-relative inputs before changing to the source and staging dirs.
[[ "$OUT_DIR" == /* ]] || OUT_DIR="$PWD/$OUT_DIR"
[[ "$BOOT_TEMPLATE" == /* ]] || BOOT_TEMPLATE="$PWD/$BOOT_TEMPLATE"
[[ "$MAGISKBOOT" == /* ]] || MAGISKBOOT="$PWD/$MAGISKBOOT"

ARCH="${ARCH:-arm64}"
CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
CROSS_COMPILE_ARM32="${CROSS_COMPILE_ARM32:-arm-linux-gnueabi-}"
CLANG_TRIPLE="${CLANG_TRIPLE:-aarch64-linux-gnu-}"

verify_sha256() {
    local file="$1"
    local expected="$2"
    local actual
    if [ ! -f "$file" ]; then
        echo "::error::Required file not found: $file"
        exit 1
    fi
    actual="$(sha256sum "$file" | awk '{print $1}')"
    if [ "$actual" != "$expected" ]; then
        echo "::error::SHA-256 mismatch for $file (got $actual, expected $expected)"
        exit 1
    fi
    echo "[+] Verified SHA-256 for $(basename "$file"): $actual"
}

verify_sha256 "$BOOT_TEMPLATE" "$EXPECTED_BOOT_SHA256"
verify_sha256 "$MAGISKBOOT" "$EXPECTED_MAGISKBOOT_SHA256"

if [ ! -x "$MAGISKBOOT" ]; then
    chmod +x "$MAGISKBOOT" 2>/dev/null || true
fi
if [ ! -x "$MAGISKBOOT" ]; then
    echo "::error::magiskboot not executable: $MAGISKBOOT"
    exit 1
fi

# Setup toolchain PATH if CLANG_PATH provided
if [ -n "${CLANG_PATH:-}" ]; then
    export PATH="$CLANG_PATH:$PATH"
    CLANG_CC="$CLANG_PATH/clang"
    LD_LLD="$CLANG_PATH/ld.lld"
    LLVM_AR="$CLANG_PATH/llvm-ar"
    LLVM_NM="$CLANG_PATH/llvm-nm"
    LLVM_OBJCOPY="$CLANG_PATH/llvm-objcopy"
    LLVM_OBJDUMP="$CLANG_PATH/llvm-objdump"
    LLVM_STRIP="$CLANG_PATH/llvm-strip"
else
    CLANG_CC="$(command -v clang || true)"
    LD_LLD="$(command -v ld.lld || true)"
    LLVM_AR="$(command -v llvm-ar || true)"
    LLVM_NM="$(command -v llvm-nm || true)"
    LLVM_OBJCOPY="$(command -v llvm-objcopy || true)"
    LLVM_OBJDUMP="$(command -v llvm-objdump || true)"
    LLVM_STRIP="$(command -v llvm-strip || true)"
fi

if [ -z "$CLANG_CC" ] || [ ! -x "$CLANG_CC" ]; then
    echo "[-] ERROR: Clang binary not found. Set CLANG_PATH environment variable."
    exit 1
fi

if [ "${NEOCORE_COLOROS17_BPF:-0}" != 0 ]; then
    echo "::error::The kernel version override has been retired. Unset NEOCORE_COLOROS17_BPF."
    exit 1
fi
"$CLANG_CC" -std=c11 -fsyntax-only "$BUILD_TOOLS_DIR/check_coloros17_uapi.c"
echo "[+] ColorOS 17 BPF map IDs, socket helpers and SKB layout OK."

# Setup ccache if available
if command -v ccache &>/dev/null; then
    export CCACHE_BASEDIR="${CCACHE_BASEDIR:-$SRC_ROOT}"
    export CCACHE_COMPILERCHECK="${CCACHE_COMPILERCHECK:-content}"
    export CCACHE_SLOPPINESS="${CCACHE_SLOPPINESS:-time_macros,include_file_mtime,locale}"
    CC="ccache $CLANG_CC"
    echo "[+] Using ccache compiler wrapper: $CC"
    ccache -s 2>/dev/null || true
else
    CC="$CLANG_CC"
    echo "[+] Using direct compiler: $CC"
fi

MAKE_VARS=(
    O="$OUT_DIR"
    ARCH="$ARCH"
    CC="$CC"
    CLANG_TRIPLE="$CLANG_TRIPLE"
    CROSS_COMPILE="$CROSS_COMPILE"
    CROSS_COMPILE_ARM32="$CROSS_COMPILE_ARM32"
    LD="$LD_LLD"
    AR="$LLVM_AR"
    NM="$LLVM_NM"
    OBJCOPY="$LLVM_OBJCOPY"
    OBJDUMP="$LLVM_OBJDUMP"
    STRIP="$LLVM_STRIP"
)

# The imported 4.19 vendor tree predates Clang's newer diagnostics. Clang 12
# rejects the two newer warning names, so keep the workaround version-gated.
CLANG_MAJOR="$($CLANG_CC --version | sed -n 's/.*clang version \([0-9][0-9]*\).*/\1/p' | head -n 1)"
if [[ "$CLANG_MAJOR" =~ ^[0-9]+$ ]] && (( CLANG_MAJOR >= 16 )); then
    MAKE_VARS+=(KCFLAGS="${KCFLAGS:-} -Wno-error=unused-but-set-variable -Wno-error=unused-but-set-global -Wno-error=implicit-int")
else
    MAKE_VARS+=(KCFLAGS="${KCFLAGS:-} -Wno-error=implicit-int")
fi

# Mask removed ENGINE_* OpenSSL 3.5+ symbols when compiling host scripts/extract-cert and sign-file
if [ -r /usr/include/openssl/engine.h ] && grep -q "OPENSSL_ENGINE_STUBS" /usr/include/openssl/engine.h 2>/dev/null; then
    MAKE_VARS+=(HOSTCFLAGS="${HOSTCFLAGS:+$HOSTCFLAGS }-DOPENSSL_ENGINE_STUBS")
fi

# Apply vendor patches idempotently (works in both git and non-git ../vendor trees)
VENDOR_DIR="${VENDOR_DIR:-$SRC_ROOT/../vendor}"
PATCH_DIR="$BUILD_TOOLS_DIR/patches"
if [ -d "$VENDOR_DIR" ] && [ -d "$PATCH_DIR" ]; then
    echo "::group::[0/5] Applying vendor patches idempotently"
    for patch_file in "$PATCH_DIR"/*.patch; do
        [ -e "$patch_file" ] || continue
        if [ -d "$VENDOR_DIR/.git" ] && git -C "$VENDOR_DIR" apply --reverse --check "$patch_file" >/dev/null 2>&1; then
            echo "[=] Already applied (git): $(basename "$patch_file")"
        elif patch -d "$VENDOR_DIR" -p1 --reverse --dry-run --silent --force --fuzz=3 < "$patch_file" >/dev/null 2>&1; then
            echo "[=] Already applied: $(basename "$patch_file")"
        else
            echo "[+] Applying vendor patch: $(basename "$patch_file")"
            patch -d "$VENDOR_DIR" -p1 --forward --batch --fuzz=3 < "$patch_file"
        fi
    done
    echo "::endgroup::"
fi

# Configuration merge
echo "::group::[1/5] Merging defconfig and custom_rmx3357.config"
echo "=== [1/5] Merging defconfig and custom_rmx3357.config ==="
mkdir -p "$OUT_DIR"
cd "$SRC_ROOT"

DEFCONFIG_BASE="${DEFCONFIG_BASE:-arch/arm64/configs/stock.config}"
CONFIG_FRAGMENT="${CONFIG_FRAGMENT:-arch/arm64/configs/custom_rmx3357.config}"
NEOCORE_BUILD_PROFILE="${NEOCORE_BUILD_PROFILE:-development}"
CONFIG_FRAGMENTS=("$CONFIG_FRAGMENT")
case "$NEOCORE_BUILD_PROFILE" in
    development) ;;
    release)
        if [ -e "$OUT_DIR/boot-rmx3357-neocore-permissive.img" ]; then
            echo "::error::Use a separate OUT_DIR for the release build"
            exit 1
        fi
        CONFIG_FRAGMENTS+=(arch/arm64/configs/release_rmx3357.config)
        ;;
    *)
        echo "::error::Unknown NeoCore build profile: $NEOCORE_BUILD_PROFILE"
        exit 1
        ;;
esac

if [ ! -f "$DEFCONFIG_BASE" ]; then
    echo "::error::Base defconfig not found: $DEFCONFIG_BASE"
    exit 1
fi

if [ ! -f "$CONFIG_FRAGMENT" ]; then
    echo "::error::Config fragment not found: $CONFIG_FRAGMENT"
    exit 1
fi

ARCH="$ARCH" scripts/kconfig/merge_config.sh -m -O "$OUT_DIR" "$DEFCONFIG_BASE" "${CONFIG_FRAGMENTS[@]}"
make "${MAKE_VARS[@]}" olddefconfig
if [ "$NEOCORE_BUILD_PROFILE" = release ]; then
    # Kconfig dependencies can override fragments. Check the resolved settings.
    while IFS= read -r setting; do
        case "$setting" in
            '# CONFIG_'*' is not set')
                symbol="${setting#\# }"
                symbol="${symbol% is not set}"
                if grep -q "^${symbol}=" "$OUT_DIR/.config"; then
                    echo "::error::Release kernel enables $symbol"
                    exit 1
                fi
                ;;
            CONFIG_*)
                if ! grep -Fxq "$setting" "$OUT_DIR/.config"; then
                    echo "::error::Release kernel requires $setting"
                    exit 1
                fi
                ;;
        esac
    done < arch/arm64/configs/release_rmx3357.config
fi
echo "::endgroup::"

# Kernel compilation
echo "::group::[2/5] Compiling Kernel Image.gz and Modules"
echo "=== [2/5] Compiling Kernel Image.gz and Modules ==="
JOBS="${JOBS:-$(nproc)}"
make "${MAKE_VARS[@]}" -j"$JOBS" Image.gz modules
echo "::endgroup::"

# Check struct offsets/sizes via pahole and verify touchpanel symbol linkage
echo "::group::[3/5] Checking KABI structs and vendor symbols"
echo "=== [3/5] Checking KABI structs and vendor symbols ==="
if ! command -v pahole &>/dev/null; then
    echo "::error::pahole utility not found in PATH! Aborting build."
    exit 1
fi

check_struct_size() {
    local struct_name="$1"
    local expected_size="$2"
    local actual_size
    actual_size=$(pahole -C "$struct_name" "$OUT_DIR/vmlinux" | sed -nE 's/.*\/\* size: ([0-9]+).*/\1/p' | awk 'END {print}')
    if [ "$actual_size" != "$expected_size" ]; then
        echo "::error::KABI error: sizeof(struct $struct_name) = '${actual_size:-unknown}' != $expected_size"
        exit 1
    fi
    echo "[+] Struct size OK: sizeof(struct $struct_name) == $expected_size bytes."
}

DEV_ADDR_OFFSET=$(pahole -C net_device "$OUT_DIR/vmlinux" | sed -nE 's/.*\*[[:space:]]*dev_addr;[[:space:]]*\/\*[[:space:]]*([0-9]+).*/\1/p' | awk 'NR==1 {print}')
if [ "$DEV_ADDR_OFFSET" != "752" ]; then
    echo "::error::KABI error: net_device.dev_addr offset '${DEV_ADDR_OFFSET:-unknown}' != 752"
    exit 1
fi
echo "[+] Struct offset OK: net_device.dev_addr == 752 bytes (0x2f0)."

THREAD_OFFSET=$(pahole -C task_struct "$OUT_DIR/vmlinux" | sed -nE 's/.*struct thread_struct[[:space:]]+thread;[[:space:]]*\/\*[[:space:]]*([0-9]+).*/\1/p' | awk 'NR==1 {print}')
if [ "$THREAD_OFFSET" != "3168" ]; then
    echo "::error::KABI error: task_struct.thread offset '${THREAD_OFFSET:-unknown}' != 3168"
    exit 1
fi
echo "[+] Struct offset OK: task_struct.thread == 3168 bytes."

check_struct_size vfsmount 64
check_struct_size sk_buff 248
check_struct_size tcp_sock 2248
check_struct_size inet_connection_sock 1440

TP_SYM=$("$LLVM_NM" "$OUT_DIR/vmlinux" | awk '$3 == "oplus_touch_set_high_frame_rate" {sym = $2} END {print sym}')
if [ "$TP_SYM" != "T" ]; then
    echo "::error::oplus_touch_set_high_frame_rate symbol type is '${TP_SYM:-missing}' (expected strong 'T')"
    exit 1
fi
echo "[+] Touchpanel symbol OK: oplus_touch_set_high_frame_rate is strong text (T)."

# Both stock conninfra.ko and fpsgo.ko import this symbol, even on release.
DDEBUG_CRC=$(awk '$2 == "__dynamic_pr_debug" && $3 == "vmlinux" {print $1}' \
    "$OUT_DIR/Module.symvers")
if [ "$DDEBUG_CRC" != "0x44b1d426" ]; then
    echo "::error::RMX3357 requires __dynamic_pr_debug CRC 0x44b1d426, got ${DDEBUG_CRC:-missing}"
    exit 1
fi
echo "[+] Verified vendor __dynamic_pr_debug CRC: $DDEBUG_CRC"
echo "::endgroup::"

# Image size verification and module packaging
echo "::group::[4/5] Verifying Image.gz size and Packaging Modules"
echo "=== [4/5] Verifying Image.gz size and Packaging Modules ==="
IMAGE_PATH="$OUT_DIR/arch/arm64/boot/Image.gz"
if [ ! -f "$IMAGE_PATH" ]; then
    echo "::error::Kernel image not found at $IMAGE_PATH!"
    exit 1
fi

IMAGE_SIZE=$(stat -c%s "$IMAGE_PATH")
IMAGE_SIZE_MB=$(awk "BEGIN {printf \"%.2f\", $IMAGE_SIZE/1048576}")
echo "Image.gz size: $IMAGE_SIZE bytes (~$IMAGE_SIZE_MB MB)"

if [ "$IMAGE_SIZE" -gt 31457280 ]; then
    echo "::error::Image.gz exceeds 30 MB (boot partition limit is 32 MB)"
    exit 1
fi
echo "[+] Image size OK: $IMAGE_SIZE bytes fits in 32 MB boot partition."
cp "$IMAGE_PATH" "$OUT_DIR/Image.gz"
echo "[+] Copied raw kernel image to $OUT_DIR/Image.gz"

KREL=$(cat "$OUT_DIR/include/config/kernel.release" 2>/dev/null || make "${MAKE_VARS[@]}" -s kernelrelease | tail -n 1)
MODULES_STAGE="$OUT_DIR/modules_stage"
rm -rf "$MODULES_STAGE"
make "${MAKE_VARS[@]}" INSTALL_MOD_PATH="$MODULES_STAGE" INSTALL_MOD_STRIP=1 modules_install
rm -f "$MODULES_STAGE/lib/modules/$KREL/source" "$MODULES_STAGE/lib/modules/$KREL/build"

if ! command -v depmod &>/dev/null; then
    echo "::error::depmod utility not found in PATH! Install kmod."
    exit 1
fi
depmod -b "$MODULES_STAGE" "$KREL"

MODULES_COUNT=$(find "$MODULES_STAGE/lib/modules/$KREL" -name "*.ko" | wc -l)
echo "[+] Staged and indexed $MODULES_COUNT kernel modules for $KREL"
tar -C "$MODULES_STAGE" -czf "$OUT_DIR/rmx3357-neocore-modules.tar.gz" lib
echo "[+] Packaged modules tarball: $OUT_DIR/rmx3357-neocore-modules.tar.gz"
echo "::endgroup::"

# Repack dual boot images (SELinux Enforcing for stock ROM + Permissive for beta custom ROMs)
echo "::group::[5/5] Repacking dual boot images"
echo "=== [5/5] Repacking dual boot images ==="

KSU_FORCE_FEATURES="${KSU_FORCE_FEATURES:-kernel_umount:1}"

repack_boot_image() (
    local out_img="$1"
    local extra_cmdline="$2"
    local repack_dir img_size kernel_size

    # Private sibling workspace; traps live only in this function's subshell.
    repack_dir=$(mktemp -d -- "${out_img%/*}/.rmx3357-repack.XXXXXXXX") || exit 1
    trap 'rm -rf -- "${repack_dir:?}"' EXIT
    trap 'exit 129' HUP
    trap 'exit 130' INT
    trap 'exit 143' TERM
    cd -P -- "$repack_dir" || exit 1

    # Preserve the packed ramdisk. Image.gz replaces the old compressed kernel.
    "$MAGISKBOOT" unpack -n -h "$BOOT_TEMPLATE" || exit 1
    cp -- "$IMAGE_PATH" kernel || exit 1
    if [ -n "$extra_cmdline" ]; then
        sed -i "s/^cmdline=.*/& ${extra_cmdline}/" header || exit 1
        echo "[+] Appended to $(basename "$out_img") cmdline: $extra_cmdline"
    fi
    "$MAGISKBOOT" repack "$BOOT_TEMPLATE" candidate.img || exit 1

    img_size=$(stat -c%s candidate.img) || exit 1
    if [ "$img_size" -ne 33554432 ]; then
        echo "::error::Boot image size ($img_size) != 33554432 (32 MB) for $out_img"
        exit 1
    fi
    # Compare packed ramdisk and DT, not bootability or signature validity.
    python3 -IB "$SRC_ROOT/tools/rmx3357/board-gate/board_gate.py" \
        --baseline "$BOOT_TEMPLATE" --baseline-sha256 "$EXPECTED_BOOT_SHA256" -- candidate.img || exit 1

    # The validated RMX3357 v2 profile places Image.gz at offset 2048.
    kernel_size=$(od --endian=little -An -tu4 -j8 -N4 candidate.img | tr -d '[:space:]') || exit 1
    if [ "$kernel_size" != "$IMAGE_SIZE" ] ||
        ! cmp -s -n "$IMAGE_SIZE" -i 0:2048 "$IMAGE_PATH" candidate.img; then
        echo "::error::Packaged kernel does not match Image.gz"
        exit 1
    fi
    # Atomic rename only; do not copy on a cross-filesystem error.
    python3 -IB -c 'import os, sys; os.replace("candidate.img", sys.argv[1])' "$out_img" || exit 1
    echo "Generated $out_img size: $img_size bytes"
    echo "[+] Boot image size OK: 33554432 bytes."
)

CMDLINE_ENFORCING="phx_rus_conf.main_on=0"
CMDLINE_PERMISSIVE="androidboot.selinux=permissive enforcing=0 phx_rus_conf.main_on=0"
if [ -n "$KSU_FORCE_FEATURES" ]; then
    CMDLINE_ENFORCING="$CMDLINE_ENFORCING kernelsu.force_feature=$KSU_FORCE_FEATURES"
    CMDLINE_PERMISSIVE="$CMDLINE_PERMISSIVE kernelsu.force_feature=$KSU_FORCE_FEATURES"
fi

if [ "${NEOCORE_COLOROS17_BPF:-0}" = 1 ]; then
    CMDLINE_ENFORCING="$CMDLINE_ENFORCING neocore.coloros17_bpf=1"
    CMDLINE_PERMISSIVE="$CMDLINE_PERMISSIVE neocore.coloros17_bpf=1"
fi

BOOT_IMAGES=(boot-rmx3357-neocore.img)
repack_boot_image "$OUT_DIR/${BOOT_IMAGES[0]}" "$CMDLINE_ENFORCING"
if [ "$NEOCORE_BUILD_PROFILE" = development ]; then
    BOOT_IMAGES+=(boot-rmx3357-neocore-permissive.img)
    repack_boot_image "$OUT_DIR/${BOOT_IMAGES[1]}" "$CMDLINE_PERMISSIVE"
fi

# Stock Fastboot rollback boot image
cp "$BOOT_TEMPLATE" "$OUT_DIR/boot-rmx3357-stock-500.img"
echo "Prepared stock rollback boot: $OUT_DIR/boot-rmx3357-stock-500.img ($(stat -c%s "$OUT_DIR/boot-rmx3357-stock-500.img") bytes)"

(
    cd "$OUT_DIR"
    sha256sum \
        "${BOOT_IMAGES[@]}" \
        boot-rmx3357-stock-500.img \
        Image.gz \
        rmx3357-neocore-modules.tar.gz > SHA256SUMS.txt
)
echo "[+] Wrote $OUT_DIR/SHA256SUMS.txt"

echo "::endgroup::"

echo "=========================================================="
echo "[+] Build and packaging completed successfully"
echo "=========================================================="
