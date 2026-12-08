#!/usr/bin/env python3
"""Build and verify signed NEX application artifacts using configured platform tools."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile


def run(*args, cwd=None, timeout=600, capture=False):
    result = subprocess.run(args, cwd=cwd, timeout=timeout, check=True, text=True,
                            stdout=subprocess.PIPE if capture else sys.stderr)
    return result.stdout


def sha256(path):
    with path.open("rb") as stream:
        digest = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
        return digest.hexdigest()


def select_one(files, description):
    matches = sorted(files)
    if len(matches) != 1:
        raise ValueError(f"expected one {description}, found {len(matches)}")
    return matches[0]


def macos(args):
    app = args.output / args.app.name
    shutil.copytree(args.app, app, symlinks=True)
    if not (app / "Contents/Info.plist").is_file():
        raise ValueError("macOS input must be an application bundle")
    nested = [path for path in (app / "Contents").rglob("*")
              if not path.is_symlink() and path.suffix in {".dylib", ".so", ".framework", ".app", ".xpc", ".appex"}]
    for component in sorted(nested, key=lambda path: len(path.parts), reverse=True):
        run("codesign", "--force", "--sign", args.identity, "--options", "runtime", "--timestamp", component)
    entitlements = ("--entitlements", args.entitlements) if args.entitlements else ()
    run("codesign", "--force", "--sign", args.identity, "--options", "runtime", "--timestamp", *entitlements, app)
    run("codesign", "--verify", "--deep", "--strict", app)
    submission = args.output / "submission.zip"
    run("ditto", "-c", "-k", "--keepParent", app, submission)
    record = json.loads(run("xcrun", "notarytool", "submit", submission, "--keychain-profile", args.notary_profile,
                            "--wait", "--output-format", "json", timeout=1800, capture=True))
    if record.get("status") != "Accepted":
        raise ValueError("Apple notarization failed: " + json.dumps(record))
    run("xcrun", "stapler", "staple", app)
    run("xcrun", "stapler", "validate", app)
    run("codesign", "--verify", "--deep", "--strict", app)
    artifact = args.output / (app.stem + ".zip")
    run("ditto", "-c", "-k", "--keepParent", app, artifact)
    return artifact, {"signature_verified": True, "notarization_id": record["id"]}


def ios(args):
    archive = args.output / "application.xcarchive"
    export = args.output / "export"
    run("xcodebuild", "-project", args.project, "-scheme", args.scheme, "-configuration", "Release",
        "-destination", "generic/platform=iOS", "-archivePath", archive,
        "DEVELOPMENT_TEAM=" + args.team, "archive", timeout=1800)
    run("xcodebuild", "-exportArchive", "-archivePath", archive, "-exportPath", export,
        "-exportOptionsPlist", args.export_options, timeout=1200)
    artifact = select_one(export.glob("*.ipa"), "exported iOS IPA")
    verification = args.output / "verification"
    verification.mkdir()
    run("ditto", "-x", "-k", artifact, verification)
    app = select_one((verification / "Payload").glob("*.app"), "exported iOS application")
    run("codesign", "--verify", "--deep", "--strict", app)
    return artifact, {"signature_verified": True}


def android(args):
    if not all(os.environ.get(name) for name in ("NEX_ANDROID_STORE_PASSWORD", "NEX_ANDROID_KEY_PASSWORD")):
        raise ValueError("configure NEX_ANDROID_STORE_PASSWORD and NEX_ANDROID_KEY_PASSWORD in CI")
    lang = ("-J-Duser.language=en", "-J-Duser.country=US")
    module = args.project / "app"
    run(args.project / "gradlew", "--no-daemon", ":app:bundleRelease", cwd=args.project, timeout=1800)
    unsigned = select_one((module / "build/outputs/bundle/release").glob("*.aab"), "Android release bundle")
    artifact = args.output / unsigned.name
    run("jarsigner", *lang, "-keystore", args.keystore, "-storepass:env", "NEX_ANDROID_STORE_PASSWORD",
        "-keypass:env", "NEX_ANDROID_KEY_PASSWORD", "-signedjar", artifact, unsigned, args.alias)
    verified = run("jarsigner", *lang, "-verify", "-verbose", "-certs", artifact, capture=True)
    if "jar verified." not in verified or re.search(r"^\s*\?\s", verified, re.MULTILINE):
        raise ValueError("Android archive signature did not cover every signed entry")
    certificate = run("keytool", *lang, "-printcert", "-jarfile", artifact, capture=True)
    fingerprints = re.findall(r"SHA256:\s*([0-9A-Fa-f:]{95})", certificate)
    if not fingerprints or fingerprints[0].replace(":", "").lower() != args.fingerprint.lower():
        raise ValueError("Android bundle signing certificate differs from the configured upload certificate")
    with zipfile.ZipFile(artifact) as bundle:
        if "base/manifest/AndroidManifest.xml" not in bundle.namelist():
            raise ValueError("signed artifact is not an Android App Bundle")
    return artifact, {"signature_verified": True, "certificate_sha256": args.fingerprint.lower()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    platforms = parser.add_subparsers(dest="platform", required=True)
    for name, handler in (("macos", macos), ("ios", ios), ("android", android)):
        command = platforms.add_parser(name)
        command.set_defaults(handler=handler)
        command.add_argument("--output", type=Path, required=True)
        if name == "macos":
            command.add_argument("--app", type=lambda value: Path(value).resolve(strict=True), required=True)
            command.add_argument("--identity", required=True)
            command.add_argument("--entitlements", type=Path)
            command.add_argument("--notary-profile", required=True)
        else:
            command.add_argument("--project", type=lambda value: Path(value).resolve(strict=True), required=True)
            if name == "ios":
                command.add_argument("--scheme", default="App")
                command.add_argument("--team", required=True, help="Apple Developer team ID")
                command.add_argument("--export-options", type=Path, required=True)
            else:
                command.add_argument("--keystore", type=Path, required=True)
                command.add_argument("--alias", required=True)
                command.add_argument("--fingerprint", required=True, help="Upload certificate SHA-256 in hexadecimal")
    args = parser.parse_args()
    if args.platform == "android" and not re.fullmatch("[0-9a-fA-F]{64}", args.fingerprint):
        parser.error("expected the 64 hexadecimal digits of the upload certificate fingerprint")
    if args.platform == "ios" and not re.fullmatch("[A-Z0-9]{10}", args.team):
        parser.error("expected a 10-character Apple Developer team ID")
    if args.platform != "android" and sys.platform != "darwin":
        parser.error("Apple delivery requires a macOS host with Xcode")
    args.output = args.output.resolve()
    args.output.mkdir(parents=True)
    artifact, verified = args.handler(args)
    report = {"schema": "nex.signed-delivery/1", "ok": True, "platform": args.platform,
              "file": artifact.relative_to(args.output).as_posix(), "sha256": sha256(artifact), **verified}
    (args.output / "verification.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
