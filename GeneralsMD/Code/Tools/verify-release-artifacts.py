#!/usr/bin/env python3
"""Gate a release on the APK validation report produced by the same workflow run.

The release job downloads an APK and its report as separate artifacts.  This check proves they
belong together: the report must pass, name the same backend, commit and version, and record the
SHA-256 of the APK that is about to be published.

Usage:
  verify-release-artifacts.py --report report.json --apk app.apk --backend VULKAN \
      --commit <40-char-sha> --version-name 1.0 --version-code 1
"""

import argparse
import hashlib
import json
import sys


def fail(message):
    print(f"::error::{message}", file=sys.stderr)
    raise SystemExit(1)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", required=True)
    parser.add_argument("--apk", required=True)
    parser.add_argument("--backend", required=True, choices=("VULKAN", "GLES"))
    parser.add_argument("--commit", required=True)
    parser.add_argument("--version-name", required=True)
    parser.add_argument("--version-code", required=True)
    args = parser.parse_args()

    try:
        with open(args.report, encoding="utf-8") as handle:
            report = json.load(handle)
    except (OSError, ValueError) as error:
        fail(f"cannot read the validation report {args.report}: {error}")

    if report.get("status") != "pass":
        fail(f"{args.report}: validation status is {report.get('status')!r}, not 'pass'")
    if report.get("backend") != args.backend:
        fail(f"{args.report}: backend is {report.get('backend')!r}, expected {args.backend}")
    if report.get("commit") != args.commit:
        fail(f"{args.report}: commit is {report.get('commit')!r}, expected {args.commit}")
    if report.get("version_name") != args.version_name:
        fail(f"{args.report}: version_name is {report.get('version_name')!r}, expected {args.version_name}")
    if report.get("version_code") != args.version_code:
        fail(f"{args.report}: version_code is {report.get('version_code')!r}, expected {args.version_code}")

    scope = report.get("validation_scope") or {}
    if scope.get("static_apk_validation") is not True:
        fail(f"{args.report}: static APK validation is not recorded as passed")
    if scope.get("physical_device_tested") is not False:
        fail(f"{args.report}: the report does not clearly state that no physical device was tested")

    try:
        with open(args.apk, "rb") as handle:
            digest = hashlib.sha256(handle.read()).hexdigest()
    except OSError as error:
        fail(f"cannot read the APK {args.apk}: {error}")

    if report.get("apk_sha256") != digest:
        fail(f"{args.apk}: SHA-256 {digest} does not match the validation report")

    print(f"release artifact verified: {args.apk} backend={args.backend} sha256={digest} commit={args.commit}")


if __name__ == "__main__":
    main()
