#!/bin/sh
# Link-only target verification. No binary is executed or deployed.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
sdk=${ARM_TOOLCHAIN_DIR:?Set ARM_TOOLCHAIN_DIR to the existing musl SDK}
out=${1:?Usage: ARM_TOOLCHAIN_DIR=... sh cross-check.sh OUTPUT_DIRECTORY}
mkdir -p "$out"
cc=$sdk/bin/arm-buildroot-linux-musleabi-gcc
strip=$sdk/bin/arm-buildroot-linux-musleabi-strip
readelf=$sdk/bin/arm-buildroot-linux-musleabi-readelf
nm=$sdk/bin/arm-buildroot-linux-musleabi-nm
mg=$root/../../native/sbwebserver/third_party
"$cc" --version > "$out/compiler.txt"
for target in baby fab4; do
    isa='-march=armv5te -mtune=arm926ej-s'
    if test "$target" = fab4; then isa='-march=armv6 -mtune=arm1136jf-s'; fi
    dest=$out/$target;mkdir -p "$dest"
    flags="-static -marm $isa -mfloat-abi=soft -Os -std=c99 -D_GNU_SOURCE -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wpedantic"
    defs='-DSB_TERMINAL_HOST_POC=1 -DSB_TERMINAL_POC_LINK_CHECK=1 -DMG_TLS=0 -DMG_ENABLE_EPOLL=0 -DMG_ENABLE_POLL=1 -DMG_ENABLE_LOG=0 -DMG_ENABLE_DIRLIST=0 -DMG_ENABLE_SSI=0 -DMG_MAX_RECV_SIZE=12288 -DMG_IO_SIZE=1024'
    # Word splitting of fixed compiler flags is intentional, not user commands.
    "$cc" $flags $defs -pthread -I"$mg" "$root/harness.c" "$mg/mongoose.c" -Wl,--gc-sections,-u,sb_harness_run -o "$dest/harness.unstripped" 2>"$dest/harness.warnings"
    "$cc" $flags $defs "$root/supervisor.c" -Wl,--gc-sections,-u,sb_supervisor_run -o "$dest/supervisor.unstripped" 2>"$dest/supervisor.warnings"
    "$cc" $flags $defs -I"$mg" "$root/baseline.c" "$mg/mongoose.c" -Wl,--gc-sections,-u,sb_baseline -o "$dest/baseline.unstripped" 2>"$dest/baseline.warnings"
    "$cc" $flags "$root/abi-check.c" -Wl,--gc-sections,-u,sb_api_check -o "$dest/abi-check.unstripped" 2>"$dest/abi-check.warnings"
    for name in harness supervisor baseline abi-check; do
        cp "$dest/$name.unstripped" "$dest/$name"
        "$strip" --strip-all "$dest/$name"
        "$readelf" -h -A -l -d "$dest/$name" > "$dest/$name.elf.txt"
        "$nm" -g --defined-only "$dest/$name.unstripped" > "$dest/$name.symbols.txt"
        test ! -s "$dest/$name.warnings"
    done
done
python3 - "$out" <<'PY'
import hashlib,json,sys
from pathlib import Path
out=Path(sys.argv[1]);data={}
for target in ['baby','fab4']:
    p=out/target
    sizes={n:(p/n).stat().st_size for n in ['harness','supervisor','baseline','abi-check']}
    sizes['increment_over_baseline']=sizes['harness']+sizes['supervisor']-sizes['baseline']
    for n in ['harness','supervisor','abi-check']:
        elf=(p/(n+'.elf.txt')).read_text()
        assert 'NEEDED' not in elf and 'INTERP' not in elf
    symbols=(p/'abi-check.symbols.txt').read_text()
    for api in ['openpty','forkpty','posix_openpt','grantpt','unlockpt','ptsname','setsid','ioctl','fork','execve','waitpid','poll','select']:
        assert any(line.endswith(' '+api) for line in symbols.splitlines()),api
    sizes['sha256']={n:hashlib.sha256((p/n).read_bytes()).hexdigest() for n in ['harness','supervisor','abi-check']}
    data[target]=sizes
(out/'results.json').write_text(json.dumps(data,indent=2)+'\n')
print(json.dumps(data,indent=2))
PY
