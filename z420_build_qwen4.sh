#!/usr/bin/env bash
# z420_build_qwen4.sh — build sFNX for Qwen4-35B-A3B on the HP Z420: Dual Quadro P6000 (sm_61), Xeon E5-2697 v2 (Ivy Bridge).
set -euo pipefail
cd "$(dirname "$0")"
T=/mnt/samsung_storage/toolchains/cuda128
HOSTCXX="$T/bin/x86_64-conda-linux-gnu-g++"
HOSTCC="$T/bin/x86_64-conda-linux-gnu-gcc"
[ -x "$HOSTCXX" ] || HOSTCXX="$T/bin/g++"
[ -x "$HOSTCC" ] || HOSTCC="$T/bin/gcc"
CUOBJ="$(command -v cuobjdump || echo "$T/bin/cuobjdump")"
export PATH="$T/bin:$PATH"
export LD_LIBRARY_PATH="$T/lib:$T/targets/x86_64-linux/lib:${LD_LIBRARY_PATH:-}"
MK=(make ARCH=61 FNX_MODEL=qwen4_35b FNX_NCARD=2 CUDA="$T" HOSTCXX="$HOSTCXX" HOSTCC="$HOSTCC" CUOBJDUMP="$CUOBJ" HOST_LDFLAGS="-Wl,-rpath,$T/lib -Wl,-rpath-link,$PWD/llama.cpp/build/bin -Wl,--allow-shlib-undefined")
JOBS=${JOBS:-12}
TARGETS=("$@")
[ ${#TARGETS[@]} -gt 0 ] || TARGETS=(bin/sfnx bin/fnx_run bin/dflash2_unit_test bin/hc8_test bin/ple_test bin/card_check_test bin/build_qwen38_vhead_clusters bin/z420_devvault_proxy)
exec nice -n 10 "${MK[@]}" -j"$JOBS" "${TARGETS[@]}"
