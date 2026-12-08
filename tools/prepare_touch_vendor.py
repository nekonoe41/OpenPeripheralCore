#!/usr/bin/env python3
"""Materialize pinned Microchip Touch inputs locally after explicit acceptance.

Vendor assets stay under ignored build/. This does not grant redistribution
rights, run npm/install scripts, or copy them into a source/firmware release.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import shutil
import tarfile
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
VERSION = "4.4.0"
URL = "https://registry.npmjs.org/@mchp-mcc/touch-library/-/touch-library-4.4.0.tgz"
ARCHIVE_SHA256 = "c3346ca3d101f691dc06a5b922013750b482c239d7e530f3d7a76809e3f38763"
LICENSE_SHA256 = "d2d27365b261a2f116175378507e8488b9adcfa97654d62c2405d38ceb366d7a"
INVENTORY_SHA256 = "dca56738c1c57330b8b2684e661d403757deaf31dd642cdb3f57be5d5ac2c763"
LIMIT = 128 * 1024 * 1024


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def members(data: bytes) -> dict[str, bytes]:
    """Inspect before any writes; reject aliases, links and out-of-root names."""
    files: dict[str, bytes] = {}
    total = 0
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
        for entry in archive:
            path = PurePosixPath(entry.name)
            if path.as_posix() != entry.name.rstrip("/") or path.is_absolute() or not path.parts or path.parts[0] != "package" \
                    or any(part in (".", "..") for part in entry.name.split("/")) \
                    or "\\" in entry.name:
                raise ValueError("unsafe archive path")
            if entry.isdir():
                continue
            if not entry.isfile() or entry.name in files:
                raise ValueError("archive contains a link, special file or duplicate")
            total += entry.size
            if total > LIMIT:
                raise ValueError("unpacked package exceeds size limit")
            source = archive.extractfile(entry)
            if source is None:
                raise ValueError("unreadable archive file")
            content = source.read(entry.size + 1)
            if len(content) != entry.size:
                raise ValueError("archive member size mismatch")
            files[entry.name] = content
    return files


def prepare(data: bytes, output: Path, accepted: bool) -> Path:
    if not accepted:
        raise ValueError("read the pinned package LICENSE.txt and explicitly accept before use")
    if len(data) > LIMIT or digest(data) != ARCHIVE_SHA256:
        raise ValueError("Touch 4.4.0 archive hash mismatch")
    files = members(data)
    if digest(files.get("package/LICENSE.txt", b"")) != LICENSE_SHA256:
        raise ValueError("pinned license hash mismatch")
    package = json.loads(files["package/package.json"])
    if package.get("name") != "@mchp-mcc/touch-library" or package.get("version") != VERSION:
        raise ValueError("unexpected package identity")
    proof = {"package": package["name"], "version": VERSION,
             "archive_url": URL, "archive_sha256": ARCHIVE_SHA256,
             "license_sha256": LICENSE_SHA256,
             "scope": "local generation/build for Microchip devices; redistribution not asserted",
             "files": [{"path": name, "sha256": digest(content), "size": len(content)}
                       for name, content in sorted(files.items())]}
    if output.exists():
        if output.is_symlink():
            raise ValueError("vendor output must not be a symlink")
        if any(p.is_symlink() for p in output.rglob("*")):
            raise ValueError("vendor directory contains a symlink")
        observed = {p.relative_to(output).as_posix() for p in output.rglob("*") if p.is_file()}
        expected = set(files) | {"vendor-input-evidence.json"}
        if observed != expected or any((output / name).is_symlink() or
            (output / name).read_bytes() != content for name, content in files.items()):
            raise ValueError("existing vendor directory differs; choose a fresh output directory")
        if json.loads((output / "vendor-input-evidence.json").read_text()) != proof:
            raise ValueError("existing vendor evidence differs")
        return output / "package"
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".touch-materialize-", dir=output.parent) as temp:
        stage = Path(temp) / "ready"
        stage.mkdir()
        for name, content in files.items():
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        (stage / "vendor-input-evidence.json").write_bytes((json.dumps(proof, indent=2) + "\n").encode("utf-8"))
        shutil.move(str(stage), output)
    return output / "package"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--archive", type=Path)
    source.add_argument("--download", action="store_true")
    parser.add_argument("--accept-microchip-license", action="store_true")
    parser.add_argument("--output", type=Path, default=ROOT / "build/vendor/touch-4.4.0")
    args = parser.parse_args()
    if not args.accept_microchip_license:
        parser.error("explicit --accept-microchip-license is required; no download performed")
    try:
        if args.download:
            with urllib.request.urlopen(URL, timeout=60) as response:
                data = response.read(LIMIT + 1)
        else:
            data = args.archive.read_bytes()
        print(prepare(data, args.output, args.accept_microchip_license))
    except (ValueError, OSError, KeyError, tarfile.TarError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
