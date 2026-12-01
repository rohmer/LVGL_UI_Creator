"""Collect verified setup EXE/DEB installers; keep evidence outside the payload."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import struct
from pathlib import Path


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def architectures(value: str, choices: tuple[str, ...]) -> tuple[str, ...]:
    selected = tuple(value.split(","))
    if not selected or len(set(selected)) != len(selected) or any(item not in choices for item in selected):
        raise argparse.ArgumentTypeError("Choose distinct comma-separated architectures from " + ", ".join(choices))
    return selected


def validate_windows_installer(path: Path) -> None:
    """Reject renamed text/archives or malformed PE headers before publication."""
    with path.open("rb") as stream:
        header = stream.read(64)
        if len(header) != 64 or header[:2] != b"MZ":
            raise ValueError(f"Installer is not a Windows PE executable: {path}")
        offset = struct.unpack_from("<I", header, 0x3c)[0]
        if offset < 64 or offset + 26 > path.stat().st_size:
            raise ValueError(f"Installer has an invalid PE offset: {path}")
        stream.seek(offset)
        image = stream.read(26)
        machine, optional_size, magic = (struct.unpack_from("<H", image, at)[0] for at in (4, 20, 24))
        if image[:4] != b"PE\0\0" or (machine, magic) not in ((0x14c, 0x10b), (0x8664, 0x20b)) or optional_size < 2 or offset + 24 + optional_size > path.stat().st_size:
            raise ValueError(f"Installer has an invalid or unsupported PE header: {path}")


def validate_parent_producer(path: Path, record: dict, corpus: dict, version: str) -> dict:
    """A separate Workbench asset is insufficient: the parent must embed it."""
    producer = json.loads(Path(str(path) + ".manifest.json").read_text(encoding="utf-8-sig"))
    if (producer.get("release") != version or producer.get("generator") != "CPack NSIS"
            or producer.get("architecture") != record["architecture"]
            or producer.get("development", False) is not False
            or producer.get("sourceState") not in (None, "clean")):
        raise ValueError(f"Not a matching release producer manifest: {path}")
    installer = producer.get("installer", {})
    if any(installer.get(key) != record[key] for key in ("file", "bytes", "sha256")):
        raise ValueError(f"Installer does not match its producer manifest: {path}")
    child = producer.get("corpusWorkbench", {})
    if (child.get("automaticInstall") is not True or child.get("version") != version
            or any(child.get(key) != corpus[key] for key in ("file", "bytes", "sha256"))):
        raise ValueError(f"Installer must automatically install the exact selected Corpus Workbench: {path}")
    return child


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--windows-packages", type=Path)
    parser.add_argument("--windows-x86-packages", type=Path,
                        help="Optional separate directory for a rebuilt Windows x86 installer")
    parser.add_argument("--windows-architectures", type=lambda text: architectures(text, ("x64", "x86")),
                        default=("x64", "x86"), help="Comma-separated built Windows architectures (default: x64,x86)")
    parser.add_argument("--linux-packages", type=Path)
    parser.add_argument("--linux-architectures", type=lambda text: architectures(text, ("x86_64", "arm64")),
                        default=("x86_64", "arm64"), help="Comma-separated built Linux architectures (default: x86_64,arm64)")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--corpus-workbench-installer", type=Path, required=True,
                        help="Required matching CorpusWorkbench-VERSION-windows-x64-setup.exe (with adjacent .sha256)")
    parser.add_argument("--metadata-output", type=Path,
                        help="Checksum/manifest directory outside --output (default: sibling <output>-metadata)")
    parser.add_argument("--version", default="0.9.6.2")
    args = parser.parse_args(argv)
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:\.\d+)?", args.version):
        parser.error("Version must contain three or four numeric components")
    if args.windows_packages is None and args.linux_packages is None:
        parser.error("Provide --windows-packages and/or --linux-packages")
    if args.windows_x86_packages is not None and args.windows_packages is None:
        parser.error("--windows-x86-packages requires --windows-packages")
    output = args.output.resolve()
    metadata = (args.metadata_output or output.with_name(output.name + "-metadata")).resolve()
    if metadata == output or output in metadata.parents:
        parser.error("--metadata-output must be outside the installer-only output directory")
    if metadata.exists() and not metadata.is_dir():
        raise FileExistsError(f"Metadata output is not a directory: {metadata}")
    corpus_name = f"CorpusWorkbench-{args.version}-windows-x64-setup.exe"
    if args.corpus_workbench_installer.name != corpus_name:
        parser.error("--corpus-workbench-installer must name " + corpus_name)
    entries = []
    for architecture in args.windows_architectures if args.windows_packages is not None else ():
        directory = (args.windows_x86_packages or args.windows_packages) if architecture == "x86" else args.windows_packages
        entries.append((directory, "Windows", architecture, "installer",
                        f"LVGL-UI-Creator-{args.version}-windows-{architecture}-setup.exe"))
    for architecture in args.linux_architectures if args.linux_packages is not None else ():
        entries.append((args.linux_packages, "Linux", architecture, "installer",
                        f"LVGL-UI-Creator-{args.version}-Linux-{architecture}.deb"))
    entries.append((args.corpus_workbench_installer.parent, "Windows", "x64", "installer", corpus_name))
    expected = {entry[-1] for entry in entries}
    if output.exists():
        if not output.is_dir():
            raise FileExistsError(f"Installer output is not a directory: {output}")
        unexpected = sorted(item.name for item in output.iterdir() if not item.is_file() or item.name not in expected)
        if unexpected:
            raise FileExistsError("Use a new installer-only output directory; unexpected existing entries: " + ", ".join(unexpected))
    verified = []
    for directory, system, architecture, kind, filename in entries:
        source = directory / filename
        checksum = Path(str(source) + ".sha256")
        recorded = checksum.read_text(encoding="utf-8-sig").strip().split()
        digest = sha256(source)
        if not recorded or recorded[0].lower() != digest:
            raise ValueError(f"Published checksum does not match {source}")
        if system == "Windows":
            validate_windows_installer(source)
        destination = output / filename
        if destination.exists() and sha256(destination) != digest:
            raise FileExistsError(f"Use a new output directory; existing release differs: {destination}")
        verified.append((source, {"product": "CorpusWorkbench" if filename == corpus_name else "LVGL UI Creator",
                                  "os": system, "architecture": architecture,
                                  "kind": kind, "file": filename,
                                  "bytes": source.stat().st_size, "sha256": digest}))
    manifest = {"version": args.version, "packages": [record for _, record in verified]}
    corpus_record = next(record for _, record in verified if record["product"] == "CorpusWorkbench")
    producers = []
    for source, record in verified:
        if record["product"] == "LVGL UI Creator" and record["os"] == "Windows":
            record["corpusWorkbench"] = validate_parent_producer(source, record, corpus_record, args.version)
            producers.append(Path(str(source) + ".manifest.json"))
    if args.windows_packages is not None:
        manifest["defaultWindowsArchitecture"] = "x64" if "x64" in args.windows_architectures else "x86"
    # Validation of every selected installer precedes output mutation. Evidence
    # remains available for auditing without becoming a distribution asset.
    output.mkdir(parents=True, exist_ok=True)
    metadata.mkdir(parents=True, exist_ok=True)
    for source, record in verified:
        destination = output / record["file"]
        if not destination.exists():
            shutil.copy2(source, destination)
        if sha256(destination) != record["sha256"]:
            raise ValueError(f"Release copy does not match: {destination}")
        (metadata / (record["file"] + ".sha256")).write_text(
            f"{record['sha256']}  {record['file']}\n", encoding="ascii")
    for producer in producers:
        shutil.copy2(producer, metadata / producer.name)
    (metadata / "release.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Verified {len(verified)} installer(s): {output}; evidence: {metadata}")


if __name__ == "__main__":
    main()
