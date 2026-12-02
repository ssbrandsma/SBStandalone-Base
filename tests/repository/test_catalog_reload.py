#!/usr/bin/env python3
"""A real catalog merge must update the running installer's catalog in both profiles."""
import http.client
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time


def item(version):
    return dict(name="StandaloneBase", title="Base", version=version, target="baby",
                min_target_version="7.7.2", url="http://example.test/base.zip", sha="a" * 40)


def catalog():
    request = [{"channel": "/slim/request", "clientId": "reload-test", "data": {
        "request": ["", ["jiveapplets", "target:baby", "version:9.0.2.17160"]],
        "response": "/reload-test/slim/request"}}]
    connection = http.client.HTTPConnection("127.0.0.1", 9000, timeout=1)
    try:
        connection.request("POST", "/cometd", json.dumps(request), {"Content-Type": "application/json"})
        response = connection.getresponse()
        body = json.loads(response.read())
        assert response.status == 200
        return next(event["data"]["item_loop"][0]["version"] for event in body if "data" in event)
    finally:
        connection.close()


def wait_version(expected):
    last = None
    for _ in range(60):
        try:
            last = catalog()
            if last == expected:
                return
        except OSError:
            pass
        time.sleep(.025)
    raise AssertionError(f"Running installer catalog stayed at {last}; expected {expected}")


def main():
    merge, base = map(lambda value: str(Path(value).resolve()), sys.argv[1:3])
    unexpected = []
    previous = signal.signal(signal.SIGHUP, lambda *_: unexpected.append(True))
    try:
        for profile in ("sbbase", "sbbase-network", "explicit"):
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                runtime = root / "run"
                runtime.mkdir()
                executable = root / ("sbbase-network" if profile == "sbbase-network" else "sbbase")
                shutil.copy2(base, executable)
                config, upstream = root / "config.json", root / "upstream.json"
                config.write_text(json.dumps({"applets": [item("0.7.7")]}))
                env = os.environ | {"SB_RUN_DIR": str(runtime), "SB_CATALOG_CONFIG": str(config),
                                    "SBWEBSERVER_CONFIG_DIR": str(root)}
                env.pop("SBBASE_PID_FILE", None)
                with tempfile.TemporaryFile() as log:
                    backend = subprocess.Popen([str(executable), "--config", str(config)],
                                               env=env, stdout=log, stderr=log)
                    try:
                        wait_version("0.7.7")
                        # A stale PID file must not signal an unrelated process.
                        other = "sbbase.pid" if profile == "sbbase-network" else "sbbase-network.pid"
                        (runtime / other).write_text(str(os.getpid()))
                        pidfile = runtime / (executable.name + ".pid")
                        if profile == "explicit":
                            pidfile = root / "custom.pid"
                            env["SBBASE_PID_FILE"] = str(pidfile)
                        pidfile.write_text(str(backend.pid))
                        upstream.write_text(json.dumps({"applets": [item("0.7.8")]}))
                        subprocess.run([merge, str(upstream)], env=env, check=True, capture_output=True)
                        wait_version("0.7.8")
                        assert not unexpected, "Stale PID file signalled an unrelated process"
                        assert backend.poll() is None, "Catalog refresh must not restart the backend"
                        # Missing, invalid and unrelated PID files are harmless;
                        # the catalog merge must still persist successfully.
                        pidfile.unlink()
                        if profile != "explicit":
                            pidfile.write_text("1\n")
                        upstream.write_text(json.dumps({"applets": [item("0.7.9")]}))
                        subprocess.run([merge, str(upstream)], env=env, check=True, capture_output=True)
                        assert json.loads(config.read_text())["applets"][0]["version"] == "0.7.9"
                        assert not unexpected and backend.poll() is None
                    finally:
                        backend.terminate()
                        backend.wait(timeout=3)
                print(f"PASS {profile}: persisted merge reaches live installer without restart; stale PID ignored")
    finally:
        signal.signal(signal.SIGHUP, previous)


if __name__ == "__main__":
    main()
