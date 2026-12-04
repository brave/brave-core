#!/usr/bin/env vpython3
# pylint: disable=line-too-long
"""This script runs `npm audit' and `cargo audit' on relevant paths in the
repo."""

# Copyright (c) 2020 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import argparse
import json
import os
import re
import subprocess
import shutil
import sys
import urllib.request


def get_remote_audit_config(
    url="https://raw.githubusercontent.com/brave/audit-config/main/config.json",
):
    return json.loads(urllib.request.urlopen(url).read().decode("utf-8"))


REMOTE_AUDIT_CONFIG = get_remote_audit_config()
IGNORED_CARGO_ADVISORIES = [
    e["advisory"] for e in REMOTE_AUDIT_CONFIG["ignore"]["cargo"]
]
IGNORED_NPM_ADVISORIES = [
    e["advisory"] for e in REMOTE_AUDIT_CONFIG["ignore"]["npm"]
]

# Use all (sub)paths except these for npm audit.
NPM_EXCLUDE_PATHS = [
    'build',
    os.path.join('node_modules'),
    os.path.join('tools', 'crates'),
]

# Only check Cargo.lock for these paths.
CARGO_INCLUDE_PATHS = [
    os.path.join('third_party', 'rust', 'chromium_crates_io'),
    os.path.join('tools', 'crates'),
    os.path.join('components', 'skus', 'browser', 'rs', 'wasm'),
]


def main():
    """Audit a specified path, or the whole project."""

    if len(IGNORED_NPM_ADVISORIES) > 0:
        print(
            f"Ignoring NPM advisories "
            f"{', '.join(map(str, IGNORED_NPM_ADVISORIES))}"
        )
    if len(IGNORED_CARGO_ADVISORIES) > 0:
        print(
            f"Ignoring Cargo advisories "
            f"{', '.join(map(str, IGNORED_CARGO_ADVISORIES))}"
        )

    args = parse_args()
    args.source_root = os.path.abspath(args.source_root)
    # cargo's path must be absolute for `cargo tree` to run in other workspaces
    args.cargo_exe = os.path.abspath(args.cargo_exe)
    errors = 0

    if args.input_dir:
        return audit_path(os.path.abspath(args.input_dir), args)

    for path in [
        os.path.dirname(os.path.dirname(args.source_root)),
        args.source_root,
    ]:
        errors += audit_path(path, args)

    for dir_path, dirs, _ in os.walk(args.source_root):
        for dir_name in dirs:
            full_path = os.path.join(dir_path, dir_name)
            errors += audit_path(full_path, args)

    for p in CARGO_INCLUDE_PATHS:
        print(f'Auditing (cargo) {p}')
        errors += cargo_audit_deps(os.path.join(args.source_root, p), args)

    if args.output:
        with open(args.output, 'w', encoding='utf-8') as f:
            json.dump(errors, f)

    return errors > 0


def audit_path(path, args):
    """Audit the specified path (relative, or absolute)."""
    errors = 0

    full_path = os.path.join(os.path.abspath(path), "")
    if (
        os.path.isfile(os.path.join(path, 'package.json'))
        and os.path.isfile(os.path.join(path, 'package-lock.json'))
        and not any(
            full_path.startswith(os.path.join(args.source_root, p, ""))
            for p in NPM_EXCLUDE_PATHS
        )
    ):
        print(f'Auditing (npm) {path}')
        errors += npm_audit_deps(path, args)

    if (
        os.path.isfile(os.path.join(path, 'package.json'))
        and os.path.isfile(os.path.join(path, 'pnpm-lock.yaml'))
        and not any(
            full_path.startswith(os.path.join(args.source_root, p, ""))
            for p in NPM_EXCLUDE_PATHS
        )
    ):
        print(f'Auditing (pnpm) {path}')
        errors += pnpm_audit_deps(path, args)

    return errors


def npm_audit_deps(path, args):
    """Run `npm audit' in the specified path."""

    npm_cmd = 'npm'
    if sys.platform.startswith('win'):
        npm_cmd = 'npm.cmd'

    npm_args = [npm_cmd, 'audit', '--json']
    if not args.audit_dev_deps:
        # Don't support npm audit --production until dev dependencies are
        # correctly identified in package.json
        print('npm audit --production not supported; auditing dev dependencies')
    with subprocess.Popen(
        npm_args, stdout=subprocess.PIPE, cwd=path
    ) as audit_process:
        output, _ = audit_process.communicate()

    try:
        # results from audit
        result = json.loads(output.decode('UTF-8'))
        # npm7 uses a different format from earlier versions
        assert 'vulnerabilities' in result or 'advisories' in result
    except (ValueError, AssertionError):
        # This can happen in the case of an NPM network error
        print('Audit failed to return valid json')
        return 1

    resolutions = extract_resolutions(result)

    if len(resolutions) > 0:
        print('Result: Audit failed due to vulnerabilities')
        print(json.dumps(resolutions, indent=2))
        return 1

    print('Result: Audit finished, no vulnerabilities found')
    return 0


def pnpm_audit_deps(path, args):
    """Run `pnpm audit' in the specified path."""

    pnpm_path = shutil.which('pnpm')
    if not pnpm_path:
        print('pnpm not found')
        return 1

    pnpm_args = [pnpm_path, 'audit', '--json']
    if not args.audit_dev_deps:
        # Don't support pnpm audit --prod until dev dependencies are
        # correctly identified in package.json
        print('pnpm audit --prod not supported; auditing dev dependencies')
    with subprocess.Popen(
        pnpm_args, stdout=subprocess.PIPE, cwd=path
    ) as audit_process:
        output, _ = audit_process.communicate()

    try:
        # results from audit
        result = json.loads(output.decode('UTF-8'))
        assert 'vulnerabilities' in result or 'advisories' in result
    except (ValueError, AssertionError):
        # This can happen in the case of a network error
        print('Audit failed to return valid json')
        return 1

    resolutions = extract_resolutions(result)

    if len(resolutions) > 0:
        print('Result: Audit failed due to vulnerabilities')
        print(json.dumps(resolutions, indent=2))
        return 1

    print('Result: Audit finished, no vulnerabilities found')
    return 0


def parse_cargo_audit_findings(output):
    """Extract (crate, version) -> [urls] from `cargo audit' output."""
    findings = {}
    crate = None
    version = None
    for line in output.splitlines():
        match = re.match(r'^Crate:\s+(.+)$', line)
        if match:
            crate = match.group(1).strip()
            version = None
            continue
        match = re.match(r'^Version:\s+(.+)$', line)
        if match and crate:
            # Register findings without URLs too (e.g. yanked warnings);
            # the tree delimiter just omits the URL.
            version = match.group(1).strip()
            findings.setdefault((crate, version), [])
            continue
        match = re.match(r'^URL:\s+(\S+)\s*$', line)
        if match and crate and version:
            urls = findings.setdefault((crate, version), [])
            if match.group(1) not in urls:
                urls.append(match.group(1))
    return findings


def run_cargo_tree_inverse(args, path, spec):
    """Run `cargo tree -i <spec>' for the workspace at path."""
    try:
        result = subprocess.run(
            [
                args.cargo_exe,
                'tree',
                '-i',
                spec,
                '--target',
                'all',
                '--locked',
                '--offline',
            ],
            cwd=path,
            env={
                **os.environ,
                'RUSTC': os.path.join(
                    os.path.dirname(args.cargo_exe),
                    'rustc.exe' if sys.platform.startswith('win') else 'rustc',
                ),
            },
            capture_output=True,
            encoding='utf-8',
            errors='replace',
            check=False,
        )
    except OSError as error:
        print(f'cargo tree -i {spec} failed to run: {error}')
        return
    if result.stdout:
        print(result.stdout, end='' if result.stdout.endswith('\n') else '\n')
    if result.returncode != 0:
        print(f'cargo tree -i {spec} failed (exit {result.returncode}):')
        if result.stderr:
            print(
                result.stderr, end='' if result.stderr.endswith('\n') else '\n'
            )


def print_cargo_tree_inverses(path, findings, args):
    """Print inverse dependency trees for findings found in path's lockfile."""
    if not findings:
        return
    rel_path = os.path.relpath(path, args.source_root).replace(os.sep, '/')
    workspace_marker = f'[workspace: {rel_path}/]'
    for (crate, version), urls in findings.items():
        spec = f'{crate}@{version}'
        if urls:
            for url in urls:
                print(f'=== cargo-tree-i {spec} {url} ===')
        else:
            # No URL in the audit output (e.g. yanked warnings).
            print(f'=== cargo-tree-i {spec} ===')
        print(workspace_marker)
        run_cargo_tree_inverse(args, path, spec)


def cargo_audit_deps(path, args):
    """Run `cargo audit' in the specified path."""
    cargo_args = []
    cargo_args.append(args.cargo_audit_exe)
    cargo_args.append("audit")
    cargo_args.append("--file")
    cargo_args.append(os.path.join(path, "Cargo.lock"))
    for advisory in IGNORED_CARGO_ADVISORIES:
        cargo_args.append("--ignore")
        cargo_args.append(advisory)

    with subprocess.Popen(cargo_args, stdout=subprocess.PIPE) as audit_process:
        output, _ = audit_process.communicate()

    # Print cargo-audit's output verbatim followed by dep tree analysis
    output = output.decode('utf-8', errors='replace')
    print(output, end='' if output.endswith('\n') else '\n')

    findings = parse_cargo_audit_findings(output)
    print_cargo_tree_inverses(path, findings, args)

    return audit_process.returncode


def extract_resolutions(result):
    """Extract resolutions from advisories present in the result."""

    resolutions = []
    # npm 7+
    if 'vulnerabilities' in result:
        advisories = result['vulnerabilities']
        if len(advisories) == 0:
            return resolutions
        for _, v in advisories.items():
            via = v['via']
            for item in via:
                if (
                    isinstance(item, dict)
                    and item['url'] not in IGNORED_NPM_ADVISORIES
                ):
                    resolutions.append(item['url'])
    # npm 6 and earlier
    if 'advisories' in result:
        advisories = result['advisories']
        if len(advisories) == 0:
            return resolutions
        for _, v in advisories.items():
            url = v['url']
            if url not in IGNORED_NPM_ADVISORIES:
                resolutions.append(url)
    return resolutions


def parse_args():
    """Parse command line arguments."""

    parser = argparse.ArgumentParser(description='Audit brave-core npm deps')
    parser.add_argument('input_dir', nargs='?', help='Directory to check')
    parser.add_argument(
        '--source_root',
        required=True,
        help='Full path of the src/brave directory',
    )
    parser.add_argument('--cargo_audit_exe', required=True)
    parser.add_argument(
        '--cargo_exe',
        required=True,
        help='Path to the cargo executable, used for `cargo tree`',
    )
    parser.add_argument(
        '--audit_dev_deps', action='store_true', help='Audit dev dependencies'
    )
    parser.add_argument('--output', help='Output file')
    return parser.parse_args()


if __name__ == '__main__':
    sys.exit(main())
