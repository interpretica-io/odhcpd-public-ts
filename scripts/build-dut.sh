#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (C) 2026 Interpretica Unipessoal Lda
#
# Build an odhcpd device-under-test from upstream master.
#
# Usage: build-dut.sh <variant> [<prefix>]
#
# Variants:
#   master      upstream odhcpd master (ODHCPD_MASTER_REF to pin), built
#               CMake -DUBUS=1 -DDHCPV4_SUPPORT=1 with OpenWrt hardening.
#   master-asan the same with AddressSanitizer + UndefinedBehaviorSanitizer.
#
# Dependency chain (all built from pinned commits into a private prefix):
#   json-c + libubox + ubus (build_ubus), libnl-tiny, uci (libuci).
#
# Default prefix: build-dut/dut-prefix/<variant> (user-writable, no sudo/opt).

set -euo pipefail

TS_TOPDIR="${TS_TOPDIR:-$(cd "$(dirname "$0")/.." && pwd -P)}"
VARIANT="${1:?usage: $0 <master|master-asan> [prefix]}"
CACHE="${TS_TOPDIR}/build-dut"
PREFIX="${2:-${CACHE}/dut-prefix/${VARIANT}}"
JOBS="${JOBS:-2}"
DEPS="${CACHE}/deps"   # shared lib prefix for json-c/libubox/ubus/libnl-tiny/uci

# --- dependency pins -------------------------------------------------------
ODHCPD_URL="https://git.openwrt.org/project/odhcpd.git"
ODHCPD_REF="b14cf98c914d8582f18c7b263814797366fa185d"
LIBUBOX_URL="https://git.openwrt.org/project/libubox.git"
LIBUBOX_REF="49056d178f42da98048a5d4c23f83a6f6bc6dd80"
UBUS_URL="https://git.openwrt.org/project/ubus.git"
UBUS_REF="60e04048a0e2f3e33651c19e62861b41be4c290f"
LIBNLTINY_URL="https://git.openwrt.org/project/libnl-tiny.git"
LIBNLTINY_REF="c0df580adbd4d555ecc1962dbe88e91d75b67a4e"
UCI_URL="https://git.openwrt.org/project/uci.git"
UCI_REF="16ff0badbde7e17ec3bd1f827ffe45922956cf86"
JSONC_VER="0.18"
JSONC_SHA256="602cdefc1d2aab8318fc0814b7ce7d59e72514d4276ca3eff92f35f86cf1c160"

HARD_CFLAGS="-Os -pipe -fPIE -fstack-protector -D_FORTIFY_SOURCE=1"
HARD_LDFLAGS="-pie -Wl,-z,now -Wl,-z,relro"

log() { echo "build-dut[${VARIANT}]: $*"; }

git_at() {
    local url="$1" ref="$2" dir="$3"
    if [ ! -d "${dir}/.git" ]; then git clone -q "${url}" "${dir}"; fi
    git -C "${dir}" checkout -q "${ref}" 2>/dev/null || {
        git -C "${dir}" fetch -q origin "${ref}" 2>/dev/null || git -C "${dir}" fetch -q origin
        git -C "${dir}" checkout -q "${ref}"; }
}

cmake_into() {  # <srcdir> [extra cmake args...]
    local src="$1"; shift
    rm -rf "${src}/_build"
    cmake -S "${src}" -B "${src}/_build" \
        -DCMAKE_INSTALL_PREFIX="${DEPS}" -DCMAKE_INSTALL_LIBDIR=lib \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="${DEPS}" \
        -DCMAKE_C_FLAGS="-I${DEPS}/include" \
        -DCMAKE_EXE_LINKER_FLAGS="-L${DEPS}/lib -Wl,-rpath,${DEPS}/lib" \
        -DCMAKE_SHARED_LINKER_FLAGS="-L${DEPS}/lib -Wl,-rpath,${DEPS}/lib" \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 "$@" >/dev/null
    make -s -C "${src}/_build" -j"${JOBS}" install >/dev/null
}

build_deps() {
    [ -f "${DEPS}/lib/libuci.so" ] && [ -f "${DEPS}/lib/libnl-tiny.so" ] && return 0
    mkdir -p "${CACHE}"
    export PKG_CONFIG_PATH="${DEPS}/lib/pkgconfig"

    log "building json-c ${JSONC_VER}"
    local jt="${CACHE}/json-c-${JSONC_VER}-nodoc.tar.gz"
    [ -f "${jt}" ] || { curl -fsSL -o "${jt}.part" \
        "https://s3.amazonaws.com/json-c_releases/releases/json-c-${JSONC_VER}-nodoc.tar.gz"; mv "${jt}.part" "${jt}"; }
    echo "${JSONC_SHA256}  ${jt}" | sha256sum -c --quiet -
    rm -rf "${CACHE}/json-c"; mkdir -p "${CACHE}/json-c"
    tar -xzf "${jt}" -C "${CACHE}/json-c" --strip-components=1
    cmake_into "${CACHE}/json-c" -DBUILD_TESTING=OFF -DDISABLE_WERROR=ON

    log "building libubox"; git_at "${LIBUBOX_URL}" "${LIBUBOX_REF}" "${CACHE}/libubox"
    cmake_into "${CACHE}/libubox" -DBUILD_LUA=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTS=OFF
    log "building ubus";   git_at "${UBUS_URL}" "${UBUS_REF}" "${CACHE}/ubus"
    cmake_into "${CACHE}/ubus" -DBUILD_LUA=OFF -DBUILD_EXAMPLES=OFF
    log "building libnl-tiny"; git_at "${LIBNLTINY_URL}" "${LIBNLTINY_REF}" "${CACHE}/libnl-tiny"
    cmake_into "${CACHE}/libnl-tiny"
    log "building uci";    git_at "${UCI_URL}" "${UCI_REF}" "${CACHE}/uci"
    cmake_into "${CACHE}/uci" -DBUILD_LUA=OFF
}

SAN_CFLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined"
case "${VARIANT}" in
    master|master-asan)
        PATCHES=()
        ODHCPD_REF="${ODHCPD_MASTER_REF:-master}"
        if [ "${VARIANT}" = master-asan ]; then
            HARD_CFLAGS="${SAN_CFLAGS} -fPIE"
            HARD_LDFLAGS="-fsanitize=address,undefined -pie"
        fi ;;
    *) echo "build-dut: unknown variant '${VARIANT}'" >&2; exit 2 ;;
esac

if [ -x "${PREFIX}/sbin/odhcpd" ]; then log "already installed at ${PREFIX}"; exit 0; fi

build_deps
git_at "${ODHCPD_URL}" "${ODHCPD_REF}" "${CACHE}/odhcpd"
if [ "${ODHCPD_REF}" = master ]; then
    git -C "${CACHE}/odhcpd" fetch -q origin master
    ODHCPD_REF="$(git -C "${CACHE}/odhcpd" rev-parse origin/master)"
fi

SRC="${CACHE}/src-${VARIANT}"
rm -rf "${SRC}"; mkdir -p "${SRC}"
git -C "${CACHE}/odhcpd" archive "${ODHCPD_REF}" | tar -x -C "${SRC}"
for p in "${PATCHES[@]+"${PATCHES[@]}"}"; do log "applying $(basename "${p}")"; patch -s -d "${SRC}" -p1 < "${p}"; done

log "building odhcpd ${ODHCPD_REF:0:12} (UBUS + DHCPV4)"
rm -rf "${SRC}/_build"
cmake -S "${SRC}" -B "${SRC}/_build" \
    -DCMAKE_BUILD_TYPE=None -DCMAKE_PREFIX_PATH="${DEPS}" \
    -DCMAKE_LIBRARY_PATH="${DEPS}/lib" -DCMAKE_INCLUDE_PATH="${DEPS}/include" \
    -DCMAKE_C_FLAGS="${HARD_CFLAGS} -I${DEPS}/include -I${DEPS}/include/libnl-tiny" \
    -DCMAKE_EXE_LINKER_FLAGS="${HARD_LDFLAGS} -L${DEPS}/lib -Wl,-rpath,${DEPS}/lib" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DUBUS=1 -DDHCPV4_SUPPORT=1 >/dev/null
make -s -C "${SRC}/_build" -j"${JOBS}" >/dev/null

mkdir -p "${PREFIX}/sbin"
install -m755 "${SRC}/_build/odhcpd" "${PREFIX}/sbin/odhcpd"

{
    echo "variant=${VARIANT}"
    echo "odhcpd=${ODHCPD_REF}"
    echo "cflags=${HARD_CFLAGS}"
    for p in "${PATCHES[@]+"${PATCHES[@]}"}"; do echo "patch=$(basename "${p}") sha256=$(sha256sum "${p}" | cut -d' ' -f1)"; done
    echo "deps: json-c=${JSONC_VER} libubox=${LIBUBOX_REF} ubus=${UBUS_REF} libnl-tiny=${LIBNLTINY_REF} uci=${UCI_REF}"
    echo "built=$(date -u +%Y-%m-%dT%H:%M:%SZ) host=$(uname -srm)"
} > "${PREFIX}/PROVENANCE"

file "${PREFIX}/sbin/odhcpd" | cut -d, -f1-2

# fake-netifd: a tiny ubus provider that publishes network.interface state,
# which odhcpd reads to learn the servable IPv6 prefix. Built once.
FAKE="${CACHE}/fake-netifd"
if [ ! -x "${FAKE}" ] || [ "${TS_TOPDIR}/serve-live/fake_netifd.c" -nt "${FAKE}" ]; then
    log "building fake-netifd"
    cc -O2 -I"${DEPS}/include" -o "${FAKE}" "${TS_TOPDIR}/serve-live/fake_netifd.c" \
       -L"${DEPS}/lib" -lubus -lubox -lblobmsg_json -Wl,-rpath,"${DEPS}/lib"
fi
log "installed at ${PREFIX}"
