#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Self-contained launcher for the Brave recipes engine.

Lets a pipeline run a recipe straight from GitHub without a brave-core checkout:

    curl -sL https://raw.githubusercontent.com/brave/brave-core/refs/heads/\\
master/tools/recipes/engine_bootstrap.py \\
        | python3 - toolchains/rust/package_rust \\
            --properties '{"chromium_src": "~/dev/brave-next/src/",
                           "brave_subrevision": 1,
                           "chromium_ref": "refs/tags/151.0.7917.1"}'

That is the bootstrapping equivalent to running, from a checkout:

    python3 tools/recipes/engine.py \\
        toolchains/rust/package_rust --properties ...

The bootstrap has to deploy a sparse checkout of brave-core's `tools/recipes/`
to get the engine, and it has to deploy depot_tools if `vpython3` is not already
on PATH, so it can run the engine. Both are reused when already deployed, so a
pipeline running several recipes pins one brave-core commit and passes it to
each bootstrap:

    ... | python3 - gerrit/refresh_mirrors --revision "${REVISION}"
    python3 recipes_engine_bootstrap/tools/recipes/engine_bootstrap.py \\
        github/mirror_chromium --revision "${REVISION}"
"""

from __future__ import annotations

import argparse
import logging
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys

# brave-core remote + branch the engine code is fetched from. SSH, matching the
# `brave_core_checkout` recipe module.
REPO_URL = 'git@github.com:brave/brave-core.git'
BRAVE_CORE_REF = 'master'

# The relative path to the recipes engine in the bootstrapped checkout for it.
RECIPES_PATH = 'tools/recipes'

# The path relative to workspace where the shallow `brave-core` clone for the
# bootstrap is deployed. This checkout is used exclusively for the engine.
RECIPES_ENGINE_DEST = 'recipes_engine_bootstrap'

# the vpython3 runtime.
IS_WIN = sys.platform.startswith(('win', 'cygwin'))
VPYTHON3 = 'vpython3' + ('.bat' if IS_WIN else '')
VPYTHON_SPEC = 'vpython.toml'

# The URL to clone depot_tools from if vpython3 is not found.
DEPOT_TOOLS_URL = 'https://chromium.googlesource.com/chromium/tools/depot_tools'
DEPOT_TOOLS_DEST = 'depot_tools_bootstrap'

# The hard-coded path for depot_tools in git cache.
DEPOT_TOOLS_MIRROR_DIR = 'chromium.googlesource.com-chromium-tools-depot_tools'


def _run(
    *cmd: str | Path, cwd: str | Path | None = None, check: bool = True
) -> bool:
    """Run *cmd*, logging the invocation.

    Returns whether it exited zero; with *check*, a non-zero exit raises
    instead.
    """
    logging.info(' >>>> %s', ' '.join(str(arg) for arg in cmd))
    return (
        subprocess.run(
            [str(arg) for arg in cmd], cwd=cwd, check=check
        ).returncode
        == 0
    )


def _rmtree(path: str | Path) -> None:
    """Remove *path* recursively, clearing the read-only bit first.

    Plain `shutil.rmtree` fails on Windows for a git checkout's packed objects
    (`.git/objects/pack/*.idx`/`*.pack`), which git writes read-only. A missing
    *path* is a no-op.
    """
    path = Path(path)
    if not path.exists():
        return

    def _make_writable_and_retry(func, target, _exc_info):
        os.chmod(target, stat.S_IWRITE)
        func(target)

    shutil.rmtree(path, onerror=_make_writable_and_retry)


def _is_commit_hash(revision: str) -> bool:
    return len(revision) == 40 and all(
        c in '0123456789abcdef' for c in revision
    )


def _deploy_recipes(dest: str | Path, revision: str) -> Path:
    """Check out brave-core's `tools/recipes/` at *revision* into *dest*.

    a checkout already at *revision* (a commit hash) is reused as is, so a
    pipeline can bootstrap several times at one pinned revision for the cost of
    one fetch. Otherwise *revision* is shallow-fetched into the existing sparse
    checkout, which is first cloned if missing.

    Returns the path to the checked-out `engine.py`.
    """
    dest = Path(dest).expanduser().resolve()
    has_checkout = (dest / '.git').is_dir()

    # As in `recipes.py`, both quiet: the first fails silently on a revision
    # not fetched yet, which the second would report as an error.
    if (
        has_checkout
        and _is_commit_hash(revision)
        and _run(
            'git',
            '-C',
            dest,
            'rev-parse',
            '--verify',
            '--quiet',
            f'{revision}^{{commit}}',
            check=False,
        )
        and _run(
            'git', '-C', dest, 'diff', '--quiet', revision, '--', check=False
        )
    ):
        logging.info('Reusing checkout at %s (%s)', dest, revision)
        return _deployed_engine(dest)

    if not has_checkout:
        # Clear anything left by a failed prior run.
        _rmtree(dest)
        dest.parent.mkdir(parents=True, exist_ok=True)
        _run(
            'git',
            'clone',
            '--depth',
            '1',
            '--filter=blob:none',
            '--sparse',
            '--no-checkout',
            REPO_URL,
            dest,
        )
        _run('git', '-C', dest, 'sparse-checkout', 'add', RECIPES_PATH)

    _run(
        'git',
        '-C',
        dest,
        'fetch',
        '--depth',
        '2',
        '--filter=blob:none',
        'origin',
        revision,
    )
    _run('git', '-C', dest, 'checkout', '--force', '--detach', 'FETCH_HEAD')
    return _deployed_engine(dest)


def _deployed_engine(dest: Path) -> Path:
    """Return the `engine.py` of the recipes checkout at *dest*."""
    engine = dest / RECIPES_PATH / 'engine.py'
    if not engine.is_file():
        raise RuntimeError(f'engine not found in checkout: {engine}')
    spec = engine.parent / VPYTHON_SPEC
    if not spec.is_file():
        raise RuntimeError(f'vpython spec not found in checkout: {spec}')
    return engine


def _depot_tools_mirror() -> Path | None:
    """The depot_tools mirror in `$GIT_CACHE_PATH`, or None if there is none."""
    cache_path = os.environ.get('GIT_CACHE_PATH')
    if not cache_path:
        return None
    mirror = Path(cache_path).expanduser() / DEPOT_TOOLS_MIRROR_DIR
    return mirror if (mirror / 'config').is_file() else None


def _deploy_depot_tools(dest: str | Path) -> Path:
    """Clone depot_tools into *dest* and return its directory.

    An existing checkout that already has a `vpython3` is reused if found.
    Otherwise depot_tools is shared-cloned from its git cache mirror when one
    exists, falling back to a shallow clone from `DEPOT_TOOLS_URL`.
    """
    dest = Path(dest).expanduser().resolve()
    vpython3 = dest / VPYTHON3

    if vpython3.is_file():
        logging.info('Reusing existing depot_tools at %s', dest)
        return dest

    if dest.exists():
        logging.info('Removing incomplete depot_tools at %s', dest)
        _rmtree(dest)

    dest.parent.mkdir(parents=True, exist_ok=True)
    mirror = _depot_tools_mirror()
    if mirror:
        logging.info('Cloning depot_tools from git cache at %s', mirror)
        _run('git', 'clone', '--shared', mirror, dest)
        # Point at the real remote, so depot_tools self-updates from it.
        _run('git', '-C', dest, 'remote', 'set-url', 'origin', DEPOT_TOOLS_URL)
    else:
        _run('git', 'clone', '--depth', '1', DEPOT_TOOLS_URL, dest)
    if not vpython3.is_file():
        raise RuntimeError(
            f'vpython3 not found after depot_tools clone: {vpython3}'
        )
    return dest


def _ensure_vpython3(depot_tools_dest: str | Path) -> str:
    """Return a runnable `vpython3`, deploying depot_tools if none is found.

    If no `vpython3` is found on PATH, depot_tools is cloned (see
    `_deploy_depot_tools`) and that clone is added to PATH.
    """
    if shutil.which(VPYTHON3):
        return VPYTHON3

    logging.info('%s not on PATH; deploying depot_tools', VPYTHON3)
    depot_tools = _deploy_depot_tools(depot_tools_dest)
    os.environ['PATH'] = os.pathsep.join(
        [str(depot_tools), os.environ.get('PATH', '')]
    )
    return str(depot_tools / VPYTHON3)


def _absolute_repo_roots(argv: list[str]) -> list[str]:
    """Makes the `--recipes-repo` paths absolute.

    A relative path is the caller's, which the engine, running in another
    directory, would read wrongly.
    """
    resolved: list[str] = []
    previous = ''
    for arg in argv:
        if previous == '--recipes-repo':
            arg = str(Path(arg).expanduser().resolve())
        elif arg.startswith('--recipes-repo='):
            root = arg.split('=', 1)[1]
            arg = f'--recipes-repo={Path(root).expanduser().resolve()}'
        resolved.append(arg)
        previous = arg
    return resolved


def main(argv: list[str] | None = None) -> int:
    argv = list(sys.argv[1:] if argv is None else argv)

    # Bootstrap-only options, consumed here rather than forwarded to engine.py.
    bootstrap_parser = argparse.ArgumentParser(
        add_help=False, allow_abbrev=False
    )
    bootstrap_parser.add_argument(
        '--revision',
        default=BRAVE_CORE_REF,
        help='brave-core revision to run the engine from; pass a commit hash '
        'to run several bootstraps in one pipeline from the same revision',
    )
    bootstrap_args, argv = bootstrap_parser.parse_known_args(argv)

    parser = argparse.ArgumentParser(
        description='Bootstrap and run a Brave recipe from a shallow '
        'brave-core checkout.'
    )
    parser.add_argument(
        'recipe', help='Recipe name (e.g. toolchains/rust/package_rust)'
    )
    parser.add_argument(
        '--workspace',
        default=None,
        help='Root directory the job runs in (forwarded to '
        'engine.py); the bootstrap checkouts are deployed here',
    )
    # Forwarded, but declared here so the path after `--recipes-repo` is not
    # taken for the recipe.
    parser.add_argument('--recipes-repo', action='append', default=[])
    parser.add_argument('--main-repo')
    parser.add_argument('--verbose', action='store_true')
    args, _ = parser.parse_known_args(argv)
    argv = _absolute_repo_roots(argv)

    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO)

    # All boostrap checkouts are placed under workspace.
    workspace = (
        Path(args.workspace).expanduser() if args.workspace else Path.cwd()
    )
    vpython3 = _ensure_vpython3(workspace / DEPOT_TOOLS_DEST)
    engine = _deploy_recipes(
        workspace / RECIPES_ENGINE_DEST, bootstrap_args.revision
    )

    spec = engine.parent / VPYTHON_SPEC
    forwarded = [vpython3, '-vpython-spec', str(spec), '-u', str(engine), *argv]
    logging.info('Launching engine: %s', ' '.join(forwarded))
    return subprocess.run(forwarded, check=False).returncode


if __name__ == '__main__':
    sys.exit(main())
