#!/usr/bin/env python3
"""Build a local Jive applet fixture repository for the rg35xxh target.

Reads the verified release package plus its release-verification.json proof
and emits a self-contained directory with config.json (sbbase catalog),
extensions.xml and extensions-rg35xxh.xml (Logitech installer feed).

Serve it for device or installer tests, e.g.:
  python3 -m http.server 8000 -d fixture-repo
and point the repository at http://<host>:8000/extensions-rg35xxh.xml.

Never publishes or mutates the live catalog; see docs/RG35XXH_UPGRADE.md
for the live publication procedure.
"""
import argparse
import copy
import hashlib
import json
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("source", type=Path, help="repository root")
parser.add_argument("packages", type=Path, help="directory with the verified ZIP + release-verification.json")
parser.add_argument("--base-url", required=True, help="public base URL prefixed to the package file name")
parser.add_argument("--output", type=Path, required=True, help="fixture repository directory to create")
args = parser.parse_args()

version = (args.source / "VERSION").read_text().strip()
proof = {row["target"]: row for row in json.loads((args.packages / "release-verification.json").read_text())}
assert "rg35xxh" in proof, "no verified rg35xxh package proof"
archive = args.packages / f"StandaloneBase-{version}-rg35xxh.zip"
assert proof["rg35xxh"]["version"] == version
assert proof["rg35xxh"]["sha256"] == hashlib.sha256(archive.read_bytes()).hexdigest()
digest = hashlib.sha1(archive.read_bytes()).hexdigest()
url = args.base_url.rstrip("/") + "/" + archive.name

entry = dict(name="StandaloneBase", title="Standalone Base", version=version,
             target="rg35xxh", min_target_version="9.0.0",
             url=url, sha=digest,
             desc="Local LMS-compatible infrastructure for Squeezebox RG35XX H.",
             changes="First-class RG35XX H platform support.",
             creator="Sjoerd Brandsma", email="")

args.output.mkdir(parents=True, exist_ok=True)
(args.output / "config.json").write_text(json.dumps(dict(
    catalog_version="1", standalone_base_version=version,
    server=dict(name="Standalone Base", uuid="9d989f40-499a-4b85-b92f-8dc415af2a04",
                host="127.0.0.1", advertise_ip="127.0.0.1",
                http_port=9000, slimproto_port=3483, discovery_port=3483,
                version="7.999.999"),
    applets=[entry]), indent=2) + "\n")

node = ET.parse(archive.with_suffix(".xml")).find("./applets/applet")
assert node.attrib["version"] == version and node.findtext("sha") == digest
node.find("url").text = url
extensions = ET.Element("extensions")
ET.SubElement(extensions, "applets").append(copy.deepcopy(node))
ET.ElementTree(extensions).write(args.output / "extensions.xml", encoding="utf-8", xml_declaration=True)
ET.ElementTree(extensions).write(args.output / "extensions-rg35xxh.xml", encoding="utf-8", xml_declaration=True)
(args.output / archive.name).write_bytes(archive.read_bytes())
print(json.dumps(dict(fixture=str(args.output), target="rg35xxh", version=version,
                     sha1=digest, url=url), indent=2))
