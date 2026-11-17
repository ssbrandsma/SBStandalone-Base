#!/bin/sh
# Stage 4a remote runner: executes ON the device under sudo (production
# Jive runs as root; the transaction requires root-owned inodes).
# Faithful installer mechanics: loopback download + sha1 verify, flat
# extraction honoring modes, REAL InstallerTransaction verify via the
# device's own jive lua 5.1.5. No daemons, no Jive UI, /tmp only.
set -eu
remote=$1
version=$2
sha1=$3
cd "$remote"
TRAP_HTTP=""
cleanup() {
  if [ -n "$TRAP_HTTP" ]; then kill "$TRAP_HTTP" 2>/dev/null || true; fi
}
trap cleanup EXIT
zip="StandaloneBase-$version-rg35xxh.zip"
mkdir -p srv staged staged-tampered ltest/applets/StandaloneBase
cp "$remote/$zip" srv/
python3 - "$zip" "$sha1" <<'PYEOF'
import hashlib, http.server, functools, threading, urllib.request, sys
from pathlib import Path
name, want = sys.argv[1], sys.argv[2]
assert len(want) == 40 and all(c in "0123456789abcdef" for c in want), "bad sha1 shape"
root = Path(".")
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0),
    functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(root / "srv")))
threading.Thread(target=server.serve_forever, daemon=True).start()
url = f"http://127.0.0.1:{server.server_port}/{name}"
print("downloading", url)
with urllib.request.urlopen(url, timeout=30) as r:
    data = r.read()
got = hashlib.sha1(data).hexdigest()
assert got == want, f"sha1 mismatch: {got} != {want}"
(root / "downloaded.zip").write_bytes(data)
print(f"downloaded {len(data)} bytes sha1 OK")
server.shutdown()
PYEOF
python3 - <<'PYEOF'
import stat, zipfile
from pathlib import Path
with zipfile.ZipFile("downloaded.zip") as z:
    assert z.testzip() is None, "corrupt archive"
    assert z.read("build-target").decode().strip() == "rg35xxh"
    assert z.read("build-version").decode().strip() != ""
    for info in z.infolist():
        assert "/" not in info.filename, info.filename
        target = Path("staged") / info.filename
        target.write_bytes(z.read(info.filename))
        mode = (info.external_attr >> 16) & 0o777
        if mode:
            target.chmod(mode)
print("extracted flat with zip modes")
PYEOF
cp staged/*.lua ltest/applets/StandaloneBase/
cp -r staged staged-tampered-tmp 2>/dev/null || cp -R staged staged-tampered-tmp
rm -rf staged-tampered && mv staged-tampered-tmp staged-tampered
python3 - <<'PYEOF'
# Tamper exactly the ELF e_machine field (bytes 18:20) of staged sbbase.
from pathlib import Path
p = Path("staged-tampered/sbbase")
data = bytearray(p.read_bytes())
assert data[:4] == b"\x7fELF" and int.from_bytes(data[18:20], "little") == 183
data[18:20] = (40).to_bytes(2, "little")
p.write_bytes(bytes(data))
print("tampered sbbase e_machine 183 -> 40")
PYEOF
export LD_LIBRARY_PATH="/opt/squeezebox-go/lib-fbcon:/opt/squeezebox-go/jive/lib"
export JIVE_STAGED_LUA="$remote/ltest"
/opt/squeezebox-go/jive/bin/lua "$remote/stage4a-driver.lua" "$remote"
