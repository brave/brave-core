# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""The `brave_core_checkout` module API."""

from __future__ import annotations

from collections.abc import Iterable
import contextlib
import functools
import json
import logging
from pathlib import Path, PurePosixPath
from typing import TYPE_CHECKING

import config_types
from PB.recipe_modules.browser.brave_core_checkout.properties import (
    InputProperties,
)
from recipe_api import RecipeApi
from recipe_modules.base.git.api import RefKind

from .config import validate_config

if TYPE_CHECKING:
    from recipe_modules.browser import brave_core_checkout
    from recipe_modules.browser.brave_tests_builder_config import (
        BuilderConfig,
        BuilderId,
    )
    from recipe_modules.base.git.api import GitRef

# Default SSH remote for the brave-core repository.
REPO_URL = 'git@github.com:brave/brave-core.git'

# The brave-core ref checked out when no `brave_core_ref` property is given.
DEFAULT_BRAVE_CORE_REF = 'refs/heads/master'

# The url used by git-cache for brave-core.
CACHE_REPO_URL = 'https://github.com/brave/brave-core.git'

# The brave-core tree deployed for recipes: scripts, vpython spec and all.
CR_PATH = 'tools/cr'

# The path in brave-core for the bootstrap scripts that may be added to PATH.
BOOTSTRAP_PATH = f'{CR_PATH}/bootstrap'


# Put before the step names of the brave-core checkout, which has a sibling.
STEP_PREFIX = 'brave-core'

# Deprecated: the suites the asan CI jobs run for brave-core: unit, browser and
# interactive UI tests, plus the network audit. A builder declares its own.
DEPRECATED_TEST_SUITES = (
    'brave_all_unit_tests',
    'brave_browser_tests',
    'brave_interactive_ui_tests',
    'brave_network_tests',
)

# Deprecated: what a build without a builder compiles. A builder declares its
# own.
DEPRECATED_COMPILE_TARGET = 'brave:all'

# Fingerprint of a deployed Chromium `src/`.
CHROME_VERSION_FILE = 'chrome/VERSION'


class BraveCoreCheckoutApi(RecipeApi):
    """Checks out brave-core, either in full (`checkout`) or as a shallow,
    sparse deployment of a few subpaths (`deploy`).

    Instead of cloning the whole (large) repository, this fetches just enough
    history and only the requested subtrees, so a recipe can use a handful of
    paths (scripts, configs, ...) without paying for a full checkout. The flow
    matches a manual:

        git clone --depth 2 --filter=blob:none --sparse <url> <dest>
        git -C <dest> sparse-checkout set <path>...

    `--filter=blob:none` defers blob downloads until checkout, `--sparse` starts
    the working tree with only top-level files (cone mode), and
    `sparse-checkout set` then materialises exactly the requested directories.
    """

    m: brave_core_checkout.DEPS

    @contextlib.contextmanager
    def _bootstrap_layout(self):
        """Put brave-core's `bootstrap` dir first on `PATH` within the block."""
        with self.m.context(
            env_prefixes={'PATH': [self._root / BOOTSTRAP_PATH]}
        ):
            yield

    def __init__(self, properties: InputProperties) -> None:
        super().__init__()
        # The brave-core ref to check out, `master` when none was provided.
        self._brave_core_ref: str = (
            properties.brave_core_ref or DEFAULT_BRAVE_CORE_REF
        )
        self._properties = properties
        self._root: Path | None = None

    def initialise(self) -> None:
        # The brave-core root of the standard job layout, resolved once.
        self._root = self.m.path.abs(self.m.path.brave_core)

    def set_brave_core_ref(self, ref: str) -> None:
        """Check out *ref* instead of the `brave_core_ref` property, e.g. a ref
        the recipe only resolves at run time.

        Args:
            ref: A fully-qualified ref, such as `refs/heads/cr159`.
        """
        self._brave_core_ref = ref

    @property
    def _git_ref(self) -> GitRef:
        """The `brave_core_ref`, checked to be safe to pass to git."""
        return self.m.git.parse_ref(self._brave_core_ref)

    def get_config_defaults(self) -> dict:
        # The platform's, as upstream's `chromium` module defaults them, then
        # the module's properties, for the `.env`.
        return {
            'HOST_PLATFORM': None,
            'DEFAULT_HOST_PLATFORM': self.m.platform.name,
            'HOST_ARCH': self.m.platform.arch,
            'HOST_BITS': self.m.platform.bits,
            'TARGET_PLATFORM': self.m.platform.name,
            'TARGET_ARCH': self.m.platform.arch,
            'TARGET_BITS': self.m.platform.bits,
            'BUILD_CONFIG': 'Release',
            'BUILDER': '',
            'USE_REMOTEEXEC': self._properties.use_remoteexec,
            'SISO_CACHE_DIR': self._properties.siso_cache_dir,
            'DISABLE_DEPRECATED_DOTENV': (
                self._properties.disable_deprecated_dotenv
            ),
        }

    def make_config_params(self, *args, **kwargs):
        config_object, params = super().make_config_params(*args, **kwargs)
        if config_object is not None:
            validate_config(config_object, self.m.platform.name)
        return config_object, params

    def apply_config(self, config_name, config_object=None, optional=False):
        super().apply_config(config_name, config_object, optional)
        validate_config(config_object or self.c, self.m.platform.name)

    def configure_build(
        self, builder_id: BuilderId, builder_config: BuilderConfig
    ) -> None:
        """Configure the module to build as *builder_id*.

        As upstream's `chromium_tests.configure_build()` sets the `chromium`
        config, with the keyword arguments of the builder's spec: here the
        `brave` one, which also names the builder for `pnpm` to run as.

        Args:
            builder_id: The builder the build runs as.
            builder_config: Its config, as `brave_tests_builder_config`'s
                `lookup_builder()` returns it.
        """
        self.set_config(
            'brave',
            BUILDER=builder_id.builder,
            **builder_config.chromium_config_kwargs,
        )

    @property
    def build_dir(self) -> str | Path | config_types.Path:
        """Where `pnpm run build` builds the configured builder:
        `<chromium_src>/out/<builder>`."""
        assert self.c is not None and self.c.BUILDER, 'see configure_build()'
        return self.m.path.chromium_src / 'out' / self.c.BUILDER

    @property
    def _builder_args(self) -> list[str]:
        """The `pnpm` arguments that make it run as the configured builder,
        none for the deprecated mode."""
        if self.c is None or not self.c.BUILDER:
            return []
        return ['--builder', self.c.BUILDER]

    def _write_dotenv(self) -> None:
        """Write the `.env` config, if one was set, to the checkout."""
        if self.c is None:
            return
        dotenv = dict(self.c.dotenv)
        if not self.c.BUILDER:
            logging.warning(
                'Deprecated: composing the whole .env without a builder.'
            )
        if self.c.deprecated_target_os:
            # Overrides the list a `--target_os` gives `.gclient`, so that every
            # sync, the run's own included, checks the same OSes out.
            dotenv['gclient_global_vars_target_os'] = json.dumps(
                self.c.deprecated_target_os.as_jsonish()
            )
        entries = {k: v for k, v in sorted(dotenv.items()) if v is not None}
        # A line break would start another entry.
        for k, v in entries.items():
            if any(c in f'{k}{v}' for c in '\r\n'):
                raise ValueError(f'line break in .env entry {k!r}')
        lines = [f'{k}={v}' for k, v in entries.items()]
        text = '\n'.join(lines) + '\n'
        logging.info('Writing %s:\n%s', self._root / '.env', text)
        self.m.file.write_text('write .env', self._root / '.env', text)

    @contextlib.contextmanager
    def brave_core_layout(self):
        """Run the steps in the block in the brave-core layout: from its root,
        with its `bootstrap` dir on $PATH, and the Chromium environment.
        """
        with (
            self.m.context(cwd=self._root),
            self._bootstrap_layout(),
            self.m.chromium_checkout.chromium_layout(),
        ):
            yield

    def _with_brave_core_layout(fn):
        """A decorator for functions that run in the `brave_core_layout`."""

        @functools.wraps(fn)
        def inner(self, *args, **kwargs):
            with self.brave_core_layout():
                return fn(self, *args, **kwargs)

        return inner

    def checkout(self) -> Path:
        """Ensure a full brave-core checkout on the `brave_core_ref`, via git
        cache.

        The `brave_core_ref` module property is a fully-qualified ref, such as
        `refs/heads/1.80.x` or `refs/tags/v1.80.100`; `refs/heads/master` if
        unset.

        Returns:
            The absolute `Path` to the brave-core checkout root.
        """
        ref = self._git_ref
        mirror_dir = self._populate_mirror(ref)
        self._checkout_from_mirror(ref, mirror_dir)
        return self._root

    def _populate_mirror(self, ref: GitRef) -> str:
        """Populate the brave-core git cache mirror with *ref*.

        Returns:
            The mirror's directory.
        """
        # `git cache` comes from depot_tools.
        self.m.depot_tools.ensure_on_path()
        return self.m.git_cache.populate(
            CACHE_REPO_URL, ref=ref.populate_ref, commit=ref.populate_commit
        )

    def _checkout_from_mirror(self, ref: GitRef, mirror_dir: str) -> None:
        """Clone or update the brave-core checkout from the populated mirror."""
        dest = self._root
        if self.m.path.is_dir(dest / '.git'):
            self.m.git_cache.update_checkout(
                CACHE_REPO_URL, dest, mirror_dir, ref, step_prefix=STEP_PREFIX
            )
        else:
            self.m.path.mkdir(dest.parent)
            self.m.git_cache.clone_checkout(
                CACHE_REPO_URL, dest, mirror_dir, ref, step_prefix=STEP_PREFIX
            )
        if ref.kind == RefKind.HEAD:
            self._attach_branch(ref.branch)

    def _attach_branch(self, branch: str) -> None:
        """Put the checkout on its local *branch*, at the commit checked out.

        Whatever an earlier job left on that branch, or a rebase it left
        stopped, is dropped, so the branch is always at its latest.
        """
        git_dir = self._root / '.git'
        if self.m.path.exists(git_dir / 'rebase-merge') or self.m.path.exists(
            git_dir / 'rebase-apply'
        ):
            # `--quit` keeps HEAD and the tree, which the checkout replaces.
            self.m.git(
                'rebase',
                '--quit',
                name=f'{STEP_PREFIX} drop stopped rebase',
                cwd=self._root,
            )
        self.m.git(
            'checkout',
            '--force',
            '-B',
            branch,
            name=f'{STEP_PREFIX} checkout branch',
            cwd=self._root,
        )

    def ensure_checkout(
        self, *, chromium_src: str | Path | None = None, sync: bool = True
    ) -> Path:
        """Check out brave-core on `brave_core_ref` and Chromium, then sync.

        Chromium is deployed first: brave-core lives inside Chromium's `src/`,
        and a Chromium clone cannot go into a directory that already holds
        brave-core. `pnpm run sync` then brings Chromium to the version
        brave-core pins, whether it was just deployed (without a sync of its
        own) or left by an earlier job on another version.

        Args:
            chromium_src: Chromium `src/` directory. Defaults to the `path`
                module's `chromium_src`.
            sync: Whether to run `pnpm run sync`, which a recipe that moves
                Chromium to another version itself can skip.

        Returns:
            The absolute `Path` to the brave-core checkout root.
        """
        ref = self._git_ref
        mirror_dir = self._populate_mirror(ref)
        # The Chromium tag is read straight from the mirror, as brave-core
        # cannot be checked out ahead of Chromium.
        self._deploy_chromium(chromium_src, mirror_dir, ref.name)
        self._checkout_from_mirror(ref, mirror_dir)
        # Before `pnpm run sync`, which already needs the RBE settings.
        self._write_dotenv()
        self._install_secrets()
        if sync:
            self._pnpm_sync()
        return self._root

    def _install_secrets(self) -> None:
        """Copy the `secrets_dotenv` file, if any, to the checkout's
        `.internal/.env`, where `bots gen` reads the builder's secrets."""
        if not self._properties.secrets_dotenv:
            return
        internal = self._root / '.internal'
        self.m.file.ensure_directory('ensure .internal', internal, mode=0o700)
        secrets = internal / '.env'
        self.m.file.copy(
            'install secrets', self._properties.secrets_dotenv, secrets
        )
        self.m.file.chmod('restrict secrets', secrets, 0o600)

    def _deploy_chromium(
        self, chromium_src: str | Path | None, mirror_dir: str, rev: str
    ) -> None:
        """Deploy Chromium through `chromium_checkout`, unless present.

        Cloned from git cache at the tag brave-core pins, without `gclient
        sync`.

        Args:
            chromium_src: Chromium `src/` directory, or the default.
            mirror_dir: The brave-core git cache mirror to read the pinned tag
                from.
            rev: The brave-core revision, in the mirror, to read it at.
        """
        chromium_src = self.m.path.abs(
            chromium_src
            if chromium_src is not None
            else self.m.path.chromium_src
        )
        if self.m.path.exists(chromium_src / CHROME_VERSION_FILE):
            return
        tag = self._chromium_tag(mirror_dir, rev)
        self.m.chromium_checkout.ensure_checkout(
            chromium_src=chromium_src, ref=f'refs/tags/{tag}', run_sync=False
        )

    def _chromium_tag(self, mirror_dir: str, rev: str) -> str:
        """The Chromium tag `package.json` pins at *rev*, read with `git show`."""
        result = self.m.git(
            '--git-dir',
            mirror_dir,
            'show',
            f'{rev}:package.json',
            name='read chromium tag',
            stdout=self.m.raw_io.output_text(),
            step_test_data=lambda: self.m.raw_io.test_api.stream_output_text(
                self.test_api.package_json()
            ),
        )
        return json.loads(result.stdout)['config']['projects']['chrome']['tag']

    @_with_brave_core_layout
    def _pnpm_sync(self) -> None:
        """Bring Chromium to the version brave-core pins, with `pnpm run sync`."""
        self.m.step(
            'pnpm run sync', ['pnpm', 'run', 'sync', *self._builder_args]
        )

    @_with_brave_core_layout
    def install_commit_hook(self) -> None:
        """Install `git cr`'s commit-msg hook in an existing checkout.

        Only for recipes that commit to brave-core: `git cr commit` refuses to
        run without the hook, which writes the `[cr<N>]` prefix and culprit
        links. `git cr` is the `bootstrap` shim the layout puts on $PATH.
        """
        self.m.git('cr', 'install-hook', name='install commit-msg hook')

    @_with_brave_core_layout
    def compile(self, *, deprecated_target: str | None = None) -> None:
        """Build with `pnpm run build`, in an existing checkout.

        A build running as a builder compiles the builder's own targets.

        Args:
            deprecated_target: The build target without a builder;
                `brave:all` by default.

        Raises:
            ValueError: A *deprecated_target* for a build running as a
                builder.
        """
        if self._builder_args:
            if deprecated_target is not None:
                raise ValueError('a builder compiles its own targets')
            self.m.step('build', ['pnpm', 'run', 'build', *self._builder_args])
            return
        target = deprecated_target or DEPRECATED_COMPILE_TARGET
        self.m.step('build', ['pnpm', 'run', 'build', f'--target={target}'])

    @_with_brave_core_layout
    def run_tests(self, suites: Iterable[str] = DEPRECATED_TEST_SUITES) -> None:
        """Run each of *suites* with `pnpm run test`, in an existing checkout.

        Every suite runs even if an earlier one fails; the failures are raised
        together at the end. On Linux the tests run under Xvfb.

        Deprecated: a build running as a builder runs the builder's own tests,
        which `pnpm run test` cannot do yet.

        Args:
            suites: The test suites to run; by default those of the asan CI
                jobs.

        Raises:
            NotImplementedError: For a build running as a builder.
            RuntimeError: If any suite failed.
        """
        if self._builder_args:
            raise NotImplementedError(
                'the tests of a builder do not run through pnpm run test'
            )
        xvfb = []
        if self.m.platform.is_linux:
            xvfb = [
                self.m.depot_tools.vpython3(),
                self.m.path.chromium_src / 'testing' / 'xvfb.py',
            ]
        failed = []
        for suite in suites:
            cmd = [
                *xvfb,
                'pnpm',
                'run',
                'test',
                suite,
                '--output_xml',
                '--test-launcher-bot-mode',
                f'--test-launcher-jobs={self.m.platform.cpu_count}',
            ]
            result = self.m.step(f'test {suite}', cmd, check=False)
            if result.retcode != 0:
                failed.append(suite)
        if failed:
            raise RuntimeError(f'test suites failed: {", ".join(failed)}')

    def deploy(
        self,
        paths: str | Path | Iterable[str | Path],
        *,
        url: str = REPO_URL,
        depth: int = 2,
    ) -> Path:
        """Ensure *paths* from brave-core are checked out, sparsely.

        Clones brave-core (shallow + sparse) if needed, fetches the
        `brave_core_ref`, and adds *paths* to the sparse set. Paths accumulate
        across calls and keep their repo-relative layout under the returned
        root.

        Args:
            paths: A repo-relative path, or an iterable of them (e.g.
                `'tools/cr'`).
            url: Git remote to clone from; defaults to brave-core over SSH.
            depth: History depth for the shallow clone/fetch.

        Returns:
            The absolute `Path` to the brave-core checkout root.

        Raises:
            ValueError: If *paths* is empty.
            RuntimeError: If a requested path is absent after the checkout.
        """
        single = isinstance(paths, (str, Path, config_types.Path))
        rel_paths = [str(paths)] if single else [str(p) for p in paths]
        if not rel_paths:
            raise ValueError('deploy() requires at least one path')

        git_ref = self._git_ref
        ref = git_ref.name

        dest = self._root

        if self.m.path.is_dir(dest / '.git'):
            # Reuse the existing checkout, but bring it to *ref* -- it may have
            # been cloned (here or by a prior run) at a different ref that lacks
            # the requested paths, so fetch and hard-checkout rather than trust
            # its current state.
            logging.info(
                'brave-core checkout present at %s; updating to %s', dest, ref
            )
            self.m.git(
                'fetch',
                '--depth',
                str(depth),
                'origin',
                ref,
                name='fetch brave-core ref',
                cwd=dest,
            )
            self.m.git(
                'checkout',
                '--force',
                'FETCH_HEAD',
                name='checkout brave-core ref',
                cwd=dest,
            )
        else:
            self.m.path.mkdir(dest.parent)
            self.m.git(
                'clone',
                '--depth',
                str(depth),
                '--filter=blob:none',
                '--sparse',
                '--branch',
                git_ref.short_name,
                url,
                dest,
                name='clone brave-core (shallow, sparse)',
            )

        # Ask the checkout which subtrees are already present and drop any
        # request it (or an ancestor) already covers, so a path is never
        # deployed twice.
        deployed = {PurePosixPath(d) for d in self._sparse_checkout_list(dest)}
        new_paths = []
        for p in rel_paths:
            lineage = PurePosixPath(p)
            # Covered when the path itself, or a deployed ancestor, is in the
            # sparse set: a cone entry brings its whole subtree.
            if deployed.isdisjoint((lineage, *lineage.parents)):
                new_paths.append(p)

        if new_paths:
            # Extend the sparse working tree with the not-yet-present subtrees.
            # `add` (rather than `set`) accumulates, so subtrees checked out by
            # a prior call or an external bootstrap into this checkout survive.
            self.m.git(
                'sparse-checkout',
                'add',
                *new_paths,
                name='sparse-checkout add',
                cwd=dest,
            )

        for rel in rel_paths:
            if not self.m.path.exists(dest / rel):
                raise RuntimeError(
                    f'brave-core path not found after sparse checkout: {rel!r} '
                    f'(looked under {dest})'
                )

        return dest

    def _sparse_checkout_list(self, dest: Path) -> set[str]:
        """Return the checkout's current cone-mode sparse directories.

        Empty when the sparse set lists nothing (e.g. a just-cloned tree whose
        cone is still empty) or is uninitialised. Non-zero is treated as
        "nothing deployed yet" rather than an error.
        """
        result = self.m.git(
            'sparse-checkout',
            'list',
            name='sparse-checkout list',
            cwd=dest,
            check=False,
            stdout=self.m.raw_io.output_text(),
        )
        if result.retcode != 0 or not result.stdout:
            return set()
        return {
            line.strip() for line in result.stdout.splitlines() if line.strip()
        }

    @contextlib.contextmanager
    def bootstrap_on_path(self, *, url: str = REPO_URL, depth: int = 2):
        """Deploy `tools/cr`, putting its `bootstrap` dir first on PATH in the block.

        Args:
            url, depth: Forwarded to `deploy` (see its docs).

        Yields:
            The absolute `Path` to the brave-core checkout root.
        """
        root = self.deploy(CR_PATH, url=url, depth=depth)
        with self.m.context(env_prefixes={'PATH': [root / BOOTSTRAP_PATH]}):
            yield root
