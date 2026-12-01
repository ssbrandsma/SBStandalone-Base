#!/bin/bash
# Source this file; all outputs remain in the dedicated build workspace.
export SQUEEZE_CONTROL=/mnt/c/Projects/squeeze_userbuild
export SQUEEZE_BUILD_ROOT=/home/sjoerd/squeeze_userbuild
export SQUEEZE_SOURCE_REV=031ea8c9d75d2230355df5c3317088ea85874611
export SQUEEZE_TARGET=arm-none-linux-gnueabi
export SQUEEZE_TC="$SQUEEZE_BUILD_ROOT/toolchain/arm-2010q1"
export SQUEEZE_SYSROOT="$SQUEEZE_BUILD_ROOT/sysroot"
export SQUEEZE_HOSTTOOLS=/home/sjoerd/buildroot/output/host
export PATH="$SQUEEZE_TC/bin:$SQUEEZE_BUILD_ROOT/host/bin:$SQUEEZE_HOSTTOOLS/bin:/usr/bin:/bin"
export LD_LIBRARY_PATH="$SQUEEZE_BUILD_ROOT/runtime/root/usr/lib32:$SQUEEZE_BUILD_ROOT/runtime/root/lib32"
export CC="$SQUEEZE_TARGET-gcc --sysroot=$SQUEEZE_SYSROOT"
export CXX="$SQUEEZE_TARGET-g++ --sysroot=$SQUEEZE_SYSROOT"
export AR="$SQUEEZE_TARGET-ar"
export RANLIB="$SQUEEZE_TARGET-ranlib"
export STRIP="$SQUEEZE_TARGET-strip"
export CFLAGS="-O2 -g -march=armv5te -mtune=arm926ej-s -mfloat-abi=soft -fno-strict-aliasing"
export CXXFLAGS="$CFLAGS"
export CPPFLAGS="-I$SQUEEZE_SYSROOT/usr/include"
export LDFLAGS="-L$SQUEEZE_SYSROOT/usr/lib -Wl,-rpath-link,$SQUEEZE_SYSROOT/usr/lib -Wl,-rpath-link,$SQUEEZE_SYSROOT/lib"
export PKG_CONFIG_SYSROOT_DIR="$SQUEEZE_SYSROOT"
export PKG_CONFIG_LIBDIR="$SQUEEZE_SYSROOT/usr/lib/pkgconfig"
export JOBS=4
export CONFIG_SHELL=/bin/bash
export SHELL=/bin/bash
