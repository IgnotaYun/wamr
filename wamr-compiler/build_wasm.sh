#!/usr/bin/env bash
# Copyright (C) 2019 Intel Corporation. All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# Cross-compile LLVM (AArch64 + X86, plus optional Clang/LLD WebAssembly tools)
# and wamrc to wasm32-wasi using wasi-sdk.

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WAMR_ROOT="$(cd "${HERE}/.." && pwd)"

WASI_SDK="${WASI_SDK:-}"
for arg in "$@"; do
    case "${arg}" in
        --wasi-sdk=*) WASI_SDK="${arg#*=}" ;;
        --llvm-src=*) LLVM_SRC="${arg#*=}" ;;
        --build-clang-lld=*) BUILD_CLANG_LLD="${arg#*=}" ;;
        *)
            echo "error: unknown option '${arg}'" >&2
            exit 1
            ;;
    esac
done
if [[ -z "${WASI_SDK}" || ! -x "${WASI_SDK}/bin/clang" ]]; then
    echo "error: pass --wasi-sdk=/path/to/wasi-sdk (or set WASI_SDK)" >&2
    exit 1
fi

LLVM_BRANCH="${LLVM_BRANCH:-llvmorg-19.1.7}"
LLVM_REPO="${LLVM_REPO:-https://github.com/llvm/llvm-project.git}"
LLVM_SRC="${LLVM_SRC:-${WAMR_ROOT}/core/deps/llvm-project}"
LLVM_BUILD_DIR="${LLVM_BUILD_DIR:-${WAMR_ROOT}/core/deps/llvm-wasi-build}"
BUILD_DIR="${BUILD_DIR:-${HERE}/build-wasi}"
BUILD_CLANG_LLD="${BUILD_CLANG_LLD:-1}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"

if [[ ! -d "${LLVM_SRC}/llvm" ]]; then
    mkdir -p "$(dirname "${LLVM_SRC}")"
    git clone --depth 1 --branch "${LLVM_BRANCH}" "${LLVM_REPO}" "${LLVM_SRC}"
fi

PATCH_FILE="${HERE}/llvm-19-wasi.patch"
if [[ -f "${PATCH_FILE}" ]]; then
    if ! git -C "${LLVM_SRC}" apply --reverse --check "${PATCH_FILE}" >/dev/null 2>&1; then
        git -C "${LLVM_SRC}" apply "${PATCH_FILE}"
    fi
fi

# Resolve host llvm-tblgen / clang-tblgen (or bootstrap them if missing)
LLVM_NATIVE_TOOL_DIR="${LLVM_NATIVE_TOOL_DIR:-}"
if [[ -z "${LLVM_NATIVE_TOOL_DIR}" ]]; then
    if [[ -x "/usr/lib/llvm-19/bin/llvm-tblgen" && "${LLVM_BRANCH}" == *19* ]]; then
        LLVM_NATIVE_TOOL_DIR="/usr/lib/llvm-19/bin"
    fi
fi

if [[ -z "${LLVM_NATIVE_TOOL_DIR}" || ! -x "${LLVM_NATIVE_TOOL_DIR}/llvm-tblgen" ]]; then
    HOST_TBLGEN_BUILD="${WAMR_ROOT}/core/deps/llvm-host-tblgen"
    HOST_PROJECTS=""
    HOST_TARGETS="llvm-tblgen"
    if [[ "${BUILD_CLANG_LLD}" == "1" ]]; then
        HOST_PROJECTS="clang"
        HOST_TARGETS="llvm-tblgen clang-tblgen"
    fi
    cmake -G Ninja \
        -S "${LLVM_SRC}/llvm" \
        -B "${HOST_TBLGEN_BUILD}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DLLVM_TARGETS_TO_BUILD="" \
        -DLLVM_ENABLE_PROJECTS="${HOST_PROJECTS}" \
        -DLLVM_INCLUDE_TESTS=OFF \
        -DLLVM_INCLUDE_BENCHMARKS=OFF \
        -DLLVM_INCLUDE_UTILS=OFF
    ninja -C "${HOST_TBLGEN_BUILD}" -j "${JOBS}" ${HOST_TARGETS}
    LLVM_NATIVE_TOOL_DIR="${HOST_TBLGEN_BUILD}/bin"
fi

CCACHE_ARGS=()
if command -v ccache >/dev/null 2>&1; then
    if [[ -z "${CCACHE_DIR:-}" && ! -w "${HOME}/.cache/ccache" ]]; then
        export CCACHE_DIR="/tmp/wamrc-ccache"
        mkdir -p "${CCACHE_DIR}"
    fi
    CCACHE_ARGS=(
        "-DCMAKE_C_COMPILER_LAUNCHER=ccache"
        "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
    )
fi

WASI_COMMON_DEFS="-D_WASI_EMULATED_MMAN -D_WASI_EMULATED_SIGNAL -D_WASI_EMULATED_PROCESS_CLOCKS -D_WASI_EMULATED_GETPID -ffunction-sections -fdata-sections"
WASI_LINK_FLAGS="-lwasi-emulated-mman -lwasi-emulated-signal -lwasi-emulated-process-clocks -lwasi-emulated-getpid -Wl,--gc-sections -Wl,--strip-all -Wl,-z,stack-size=8388608"

if [[ "${BUILD_CLANG_LLD}" == "1" ]]; then
    LLVM_TARGETS="AArch64;X86;WebAssembly"
    LLVM_PROJECTS="clang;lld"
    LLVM_INCLUDE_TOOLS="ON"
    CLANG_EXTRA_ARGS=(
        "-DCLANG_TABLEGEN=${LLVM_NATIVE_TOOL_DIR}/clang-tblgen"
        "-DCLANG_ENABLE_ARCMT=OFF"
        "-DCLANG_ENABLE_STATIC_ANALYZER=OFF"
        "-DCLANG_BUILD_TOOLS=OFF"
        "-DCLANG_LINKS_TO_CREATE=clang++"
    )
else
    LLVM_TARGETS="AArch64;X86"
    LLVM_PROJECTS=""
    LLVM_INCLUDE_TOOLS="OFF"
    CLANG_EXTRA_ARGS=()
fi

if [[ ! -f "${LLVM_BUILD_DIR}/build.ninja" || "${RECONFIGURE:-0}" == "1" ]]; then
    cmake -G Ninja \
        -S "${LLVM_SRC}/llvm" \
        -B "${LLVM_BUILD_DIR}" \
        -DCMAKE_TOOLCHAIN_FILE="${WASI_SDK}/share/cmake/wasi-sdk.cmake" \
        -DUNIX=1 \
        -DCMAKE_EXECUTABLE_SUFFIX=".wasm" \
        -DCMAKE_BUILD_TYPE=MinSizeRel \
        -DCMAKE_C_FLAGS="${WASI_COMMON_DEFS}" \
        -DCMAKE_CXX_FLAGS="${WASI_COMMON_DEFS} -fno-exceptions -fno-rtti" \
        -DCMAKE_EXE_LINKER_FLAGS="${WASI_LINK_FLAGS}" \
        "${CCACHE_ARGS[@]}" \
        -DLLVM_NATIVE_TOOL_DIR="${LLVM_NATIVE_TOOL_DIR}" \
        -DLLVM_TABLEGEN="${LLVM_NATIVE_TOOL_DIR}/llvm-tblgen" \
        -DLLVM_TARGETS_TO_BUILD="${LLVM_TARGETS}" \
        -DLLVM_HOST_TRIPLE="wasm32-unknown-wasi" \
        -DLLVM_DEFAULT_TARGET_TRIPLE="wasm32-unknown-wasi" \
        -DLLVM_ENABLE_PROJECTS="${LLVM_PROJECTS}" \
        -DLLVM_ENABLE_PLUGINS=OFF \
        -DCLANG_PLUGIN_SUPPORT=OFF \
        -DLLVM_ENABLE_THREADS=OFF \
        -DHAVE_PTHREAD_H=0 \
        -DLLVM_ENABLE_PIC=OFF \
        -DLLVM_ENABLE_ZLIB=OFF \
        -DLLVM_ENABLE_ZSTD=OFF \
        -DLLVM_ENABLE_LIBXML2=OFF \
        -DLLVM_ENABLE_LIBEDIT=OFF \
        -DLLVM_ENABLE_TERMINFO=OFF \
        -DLLVM_ENABLE_FFI=OFF \
        -DLLVM_ENABLE_BACKTRACES=OFF \
        -DLLVM_ENABLE_CRASH_OVERRIDES=OFF \
        -DLLVM_ENABLE_UNWIND_TABLES=OFF \
        -DLLVM_BUILD_STATIC=ON \
        -DLLVM_LINK_LLVM_DYLIB=OFF \
        -DLLVM_INCLUDE_TOOLS="${LLVM_INCLUDE_TOOLS}" \
        -DLLVM_BUILD_TOOLS=OFF \
        -DLLVM_INCLUDE_UTILS=OFF \
        -DLLVM_INCLUDE_TESTS=OFF \
        -DLLVM_INCLUDE_BENCHMARKS=OFF \
        -DLLVM_INCLUDE_EXAMPLES=OFF \
        -DLLVM_INCLUDE_DOCS=OFF \
        "${CLANG_EXTRA_ARGS[@]}"
else
    cmake \
        -S "${LLVM_SRC}/llvm" \
        -B "${LLVM_BUILD_DIR}" \
        -DCMAKE_EXE_LINKER_FLAGS="${WASI_LINK_FLAGS}"
fi

# Build only the required LLVM libraries (and optional clang + lld WASI binaries)
LLVM_NINJA_TARGETS=(
    LLVMCore LLVMAnalysis LLVMPasses LLVMipo LLVMVectorize LLVMScalarOpts
    LLVMInstCombine LLVMAggressiveInstCombine LLVMTransformUtils
    LLVMBitWriter LLVMBitReader LLVMObject LLVMMC LLVMTarget LLVMTargetParser
    LLVMSupport LLVMProfileData
    LLVMAArch64CodeGen LLVMAArch64AsmParser LLVMAArch64Desc LLVMAArch64Info LLVMAArch64Utils
    LLVMX86CodeGen LLVMX86AsmParser LLVMX86Desc LLVMX86Info
)
if [[ "${BUILD_CLANG_LLD}" == "1" ]]; then
    LLVM_NINJA_TARGETS+=(clang lld)
fi

ninja -C "${LLVM_BUILD_DIR}" -j "${JOBS}" "${LLVM_NINJA_TARGETS[@]}"

# Configure and build wamrc.wasm
cmake -G Ninja \
    -S "${HERE}" \
    -B "${BUILD_DIR}" \
    -DCMAKE_TOOLCHAIN_FILE="${WASI_SDK}/share/cmake/wasi-sdk.cmake" \
    -DCMAKE_FIND_ROOT_PATH="${WASI_SDK}/share/wasi-sysroot;${LLVM_BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS="${WASI_COMMON_DEFS}" \
    -DCMAKE_CXX_FLAGS="${WASI_COMMON_DEFS} -fno-exceptions -fno-rtti" \
    -DCMAKE_EXE_LINKER_FLAGS="${WASI_LINK_FLAGS}" \
    "${CCACHE_ARGS[@]}" \
    -DWAMR_BUILD_PLATFORM=wasi \
    -DWAMR_BUILD_TARGET=WASM32 \
    -DWAMR_BUILD_WITH_CUSTOM_LLVM=1 \
    -DLLVM_DIR="${LLVM_BUILD_DIR}/lib/cmake/llvm"

ninja -C "${BUILD_DIR}" -j "${JOBS}"

echo "Built WASI artifacts:"
ls -lh "${BUILD_DIR}/wamrc"*
if [[ "${BUILD_CLANG_LLD}" == "1" ]]; then
    ls -lh "${LLVM_BUILD_DIR}/bin/clang"* "${LLVM_BUILD_DIR}/bin/lld"*
fi
