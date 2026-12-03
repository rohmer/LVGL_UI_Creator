#!/usr/bin/env python3
"""Consume private transfer inputs and build/test a native macOS installer."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[2]
REPOSITORY = "rohmer/PanelForge-Studio"
API = "https://api.github.com/repos/" + REPOSITORY
MAX_DOWNLOAD = 2 * 1024 * 1024 * 1024


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, request, fp, code, message, headers, url):
        return None


def api_request(url):
    if not url.startswith(API + "/"):
        raise ValueError("Transfer API URL belongs to another repository")
    token = os.environ.get("GH_TOKEN") or os.environ.get("GITHUB_TOKEN")
    if not token:
        raise ValueError("Use the workflow token to read private transfer inputs")
    return urllib.request.Request(url, headers={"Authorization": "Bearer " + token,
        "Accept": "application/vnd.github+json", "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": "PanelForge-Studio-macOS-installer"})


def api_json(url):
    with urllib.request.urlopen(api_request(url), timeout=60) as response:
        data = response.read(16 * 1024 * 1024 + 1)
    if len(data) > 16 * 1024 * 1024:
        raise ValueError("Oversized transfer API response")
    return json.loads(data)


def download(url, destination, digest, size=None):
    """Never forward the API bearer token through an asset redirect."""
    if not re.fullmatch(r"sha256:[0-9a-f]{64}", digest or ""):
        raise ValueError("Transfer asset has no GitHub SHA256 digest")
    request = api_request(url)
    request.add_header("Accept", "application/octet-stream")
    opener = urllib.request.build_opener(NoRedirect())
    try:
        response = opener.open(request, timeout=180)
    except urllib.error.HTTPError as error:
        if error.code not in (301, 302, 303, 307, 308):
            raise
        location = error.headers.get("Location", "")
        parsed = urllib.parse.urlsplit(location)
        if parsed.scheme != "https" or not parsed.hostname or parsed.username or parsed.password:
            raise ValueError("Unsafe transfer asset redirect") from error
        response = urllib.request.urlopen(urllib.request.Request(location,
            headers={"User-Agent": "PanelForge-Studio-macOS-installer"}), timeout=180)
    value, count = hashlib.sha256(), 0
    with response, destination.open("xb") as stream:
        while block := response.read(1024 * 1024):
            count += len(block)
            if count > MAX_DOWNLOAD or (size is not None and count > size):
                raise ValueError("Transfer download exceeds its size limit")
            stream.write(block)
            value.update(block)
    if digest != "sha256:" + value.hexdigest() or (size is not None and count != size):
        raise ValueError("Transfer download differs from GitHub's digest/size")


def input_names(version, architecture):
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:\.\d+)?", version) or architecture not in ("x86_64", "arm64"):
        raise ValueError("Use a numeric release and supported architecture")
    return (f"PanelForge-Studio-{version}-macOS-{architecture}.zip", f"macOS-{architecture}.manifest.json")


def validate_draft(release, source):
    if (release.get("draft") is not True
            or release.get("tag_name") != "build-installer-inputs-" + source[:12]
            or release.get("target_commitish") != source):
        raise ValueError("Expected the owned draft transfer release for this exact source")


def unpack_artifact(archive, output, expected):
    with zipfile.ZipFile(archive) as stream:
        entries = stream.infolist()
        if len(entries) != len(expected) or {item.filename for item in entries} != set(expected):
            raise ValueError("The input artifact must contain only the archive and manifest")
        total = 0
        for item in entries:
            name = PurePosixPath(item.filename)
            mode = item.external_attr >> 16
            if len(name.parts) != 1 or name.name != item.filename or "\\" in item.filename or "\0" in item.filename:
                raise ValueError("Unsafe artifact member")
            if mode and stat.S_IFMT(mode) not in (0, stat.S_IFREG):
                raise ValueError("Artifact contains a link or special file")
            total += item.file_size
            limit = 32 * 1024 * 1024 if item.filename.endswith(".json") else MAX_DOWNLOAD
            if item.file_size > limit or total > MAX_DOWNLOAD:
                raise ValueError("Artifact members exceed resource limits")
        for item in entries:
            with stream.open(item) as source, (output / item.filename).open("xb") as target:
                while block := source.read(1024 * 1024):
                    target.write(block)


def obtain_inputs(args, output):
    expected = input_names(args.version, args.architecture)
    if args.input_release_id:
        release = api_json(API + "/releases/" + str(args.input_release_id))
        if release.get("id") != args.input_release_id:
            raise ValueError("Transfer release identity changed")
        validate_draft(release, args.expected_source_commit)
        for name in expected:
            records = [item for item in release["assets"] if item["name"] == name]
            if len(records) != 1 or records[0].get("state") != "uploaded":
                raise ValueError("A unique uploaded transfer input is required: " + name)
            item = records[0]
            download(item["url"], output / name, item.get("digest"), item["size"])
        return {"kind": "draft-release", "releaseId": release["id"], "tag": release["tag_name"]}
    run = api_json(API + "/actions/runs/" + str(args.input_run_id))
    if (run.get("id") != args.input_run_id or run.get("head_sha") != args.expected_source_commit
            or run.get("status") != "completed" or run.get("conclusion") != "success"):
        raise ValueError("Input artifacts must belong to a successful exact-source run")
    listing = api_json(API + "/actions/runs/" + str(args.input_run_id) + "/artifacts?per_page=100")
    records = [item for item in listing["artifacts"] if item["name"] == "macos-installer-input-" + args.architecture]
    if len(records) != 1 or records[0].get("expired") is not False:
        raise ValueError("A unique unexpired Mac input artifact is required")
    item = records[0]
    archive = output / "actions-input.zip"
    download(item["archive_download_url"], archive, item.get("digest"))
    unpack_artifact(archive, output, expected)
    return {"kind": "actions-artifact", "runId": args.input_run_id, "artifactId": item["id"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    parser.add_argument("--architecture", choices=("x86_64", "arm64"), required=True)
    parser.add_argument("--expected-source-commit", required=True)
    parser.add_argument("--output", type=Path, required=True)
    origin = parser.add_mutually_exclusive_group(required=True)
    origin.add_argument("--input-release-id", type=int)
    origin.add_argument("--input-run-id", type=int)
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9a-f]{40}", args.expected_source_commit):
        parser.error("Use the full exact source SHA")
    checked_out = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    if checked_out != args.expected_source_commit:
        raise ValueError("The installer code/fixtures must come from the exact package source")
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    inputs = args.output / "inputs"
    inputs.mkdir()
    provenance = obtain_inputs(args, inputs)
    archive, manifest = input_names(args.version, args.architecture)
    provenance.update(sourceCommit=args.expected_source_commit)
    (args.output / "transfer-provenance.json").write_text(json.dumps(provenance, indent=2) + "\n")
    # Package execution receives neither workflow credentials nor inherited loader overrides.
    for key in ("GH_TOKEN", "GITHUB_TOKEN", "ACTIONS_RUNTIME_TOKEN"):
        os.environ.pop(key, None)
    sys.path.insert(0, str(ROOT / "Packaging"))
    import MacOSInstaller
    args.archive, args.manifest, args.source = inputs / archive, inputs / manifest, ROOT
    args.cmake, args.cpack = "cmake", "cpack"
    print(json.dumps(MacOSInstaller.build(args), indent=2))


if __name__ == "__main__":
    main()
