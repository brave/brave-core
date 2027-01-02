# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Hermetic toolchains handled during a Chromium upgrade."""

from __future__ import annotations

import ast
from dataclasses import dataclass
import os
import re
import textwrap

import requests

from ci.jenkins import JenkinsCi
from exceptions import BadOutcomeException, InvalidInputException
from git_status import GitStatus
import install_extra_deps
import repository
from terminal import terminal
from toolchains import (
    build_rust_toolchain,
    build_windows_toolchain,
    build_xcode_toolchain,
)
from versioning import Version

# ---------------------------------------------------------------------------
# This is a simple schema with all the data necessary to manage the hermetic
# toolchains we may have to update during a Chromium upgrade.
#
#   source  -- the Chromium files this toolchain is pinned by, plus the
#              constants read from them: a change to any of them flags a new
#              toolchain is required, and their current values identify the
#              commit that set them (the culprit).
#   ci      -- how to trigger the job(s): the job URL(s) plus either a
#              `build_param` (the tag is sent in that build parameter) or a
#              `properties` tuple (the field names the job reads from a JSON
#              PROPERTIES payload).
#   publish -- (optional) `{revision}`-templated URL of the published artifact,
#              used to tell whether CI already built this toolchain, and so
#              whether `recover` can skip straight to repinning.
#   repin   -- (optional) the in-tree pin the `repin` command rewrites and any
#              upstream file it mirrors. Absent when there is no automated
#              repin.
#   advice  -- guidance shown in the pre-run advisory.
#
# `ToolchainSpec` is a thin typed view over one entry.
# ---------------------------------------------------------------------------

# The default starting point for rust/wasm brave subrevisions.
FIRST_BRAVE_SUBREVISION = 1

TOOLCHAINS = {
    'windows': {
        'label': 'Windows SDK',
        'source': {
            'files': ('build/vs_toolchain.py',),
            'keys': ('SDK_VERSION', 'TOOLCHAIN_HASH'),
        },
        'ci': {
            'jobs': (
                'https://ci.brave.com/view/toolchains/job/'
                'windows-hermetic-toolchain-build/',
            ),
            'properties': ('chromium_ref',),
        },
        'repin': {
            'script': 'build/commands/lib/config.ts',
        },
        'advice': (
            'Generate the new toolchain in '
            'https://ci.brave.com/view/toolchains/ (or via '
            '`brockit.py gen-windows-toolchain`), then call '
            '`brockit.py update-windows-toolchain --to=<chromium-ref>` '
            'to repin it.'
        ),
    },
    'xcode': {
        'label': 'macOS SDK',
        'source': {
            'files': ('build/config/mac/mac_sdk.gni',),
            'keys': (
                'mac_sdk_official_version',
                'mac_sdk_official_build_version',
            ),
        },
        'ci': {
            'jobs': (
                'https://ci.brave.com/view/toolchains/job/'
                'xcode-hermetic-toolchain-build/',
            ),
            'properties': ('chromium_ref',),
        },
        'repin': {
            'script': 'build/mac/download_hermetic_xcode.py',
            'upstream_min_os_file': 'build/mac_toolchain.py',
        },
        'advice': (
            'Generate the new toolchain in '
            'https://ci.brave.com/view/toolchains/ (or via '
            '`brockit.py gen-xcode-toolchain`), then call '
            '`brockit.py update-xcode-toolchain --to=<chromium-ref>` '
            'to repin it.'
        ),
    },
    'rust': {
        'label': 'Rust toolchain',
        'source': {
            'files': (
                'tools/rust/update_rust.py',
                'tools/clang/scripts/update.py',
            ),
            'keys': ('RUST_REVISION', 'RUST_SUB_REVISION', 'CLANG_REVISION'),
        },
        'ci': {
            'jobs': (
                'https://ci.brave.com/view/toolchains/job/'
                'brave-browser-rust-toolchain-aux-build-linux-x64/',
                'https://ci.brave.com/view/toolchains/job/'
                'brave-browser-rust-toolchain-aux-build-macos-arm64/',
                'https://ci.brave.com/view/toolchains/job/'
                'brave-browser-rust-toolchain-aux-build-windows-x64/',
            ),
            'properties': ('brave_subrevision', 'chromium_ref'),
        },
        'publish': {
            'url': (
                'https://brave-build-deps-public.s3.brave.com/'
                'rust-toolchain-aux/'
                'linux-x64-rust-toolchain-{revision}-1.tar.xz'
            ),
        },
        'repin': {
            'installer': 'EXTRA_DEPS',
        },
        'advice': (
            'Run the jobs in https://ci.brave.com/view/toolchains/ to '
            'generate a new Rust toolchain (or use '
            '`brockit.py gen-rust-toolchain`).'
        ),
    },
}


@dataclass(frozen=True)
class ToolchainSpec:
    """A typed view over one entry of the `TOOLCHAINS` literal.

    `TOOLCHAINS` (above) is the single source of truth for every toolchain
    particular; this dataclass is just syntactic sugar that flattens one nested
    entry into typed, autocomplete-friendly attributes. Construct it with
    `ToolchainSpec.from_entry`.
    """

    # Machine key (e.g. 'rust') and human label (e.g. 'Rust toolchain').
    key: str
    label: str

    # Chromium files diffed/pickaxed for this toolchain, and the constants read
    # from them: a change to any flags that a new toolchain is required, and
    # their current values identify the commit that set them (the culprit).
    files: tuple[str, ...]
    keys: tuple[str, ...]

    # The CI job URLs to trigger.
    job_urls: tuple[str, ...]

    # Guidance shown in the pre-run advisory when a new toolchain is needed.
    advice: str

    # How the job receives the Chromium tag: exactly one of these is set.
    #   build_param -- the tag is sent in this Jenkins build parameter.
    #   properties  -- the job takes no build parameter and instead reads a JSON
    #                  `PROPERTIES` payload; this is the tuple of field names it
    #                  expects (e.g. `('brave_subrevision', 'chromium_ref')`).
    build_param: str | None = None
    properties: tuple[str, ...] | None = None

    # A url template for the published toolchain.
    published_url: str | None = None

    # Repin particulars (absent for toolchains with no automated repin):
    #   installer            -- Brave file whose pin the Rust `repin` rewrites.
    #   script               -- Brave file whose pin the Xcode/Windows `repin`
    #                           rewrites.
    #   upstream_min_os_file -- Chromium file the Xcode `repin` mirrors the
    #                           `MAC_MINIMUM_OS_VERSION` block from.
    installer: str | None = None
    script: str | None = None
    upstream_min_os_file: str | None = None

    @classmethod
    def from_entry(cls, key: str, entry: dict) -> ToolchainSpec:
        """Flattens one `TOOLCHAINS` entry into a `ToolchainSpec`."""
        source = entry['source']
        job = entry['ci']
        publish = entry.get('publish') or {}
        repin = entry.get('repin') or {}
        return cls(
            key=key,
            label=entry['label'],
            files=source['files'],
            keys=source['keys'],
            job_urls=job['jobs'],
            advice=entry['advice'],
            build_param=job.get('build_param'),
            properties=job.get('properties'),
            published_url=publish.get('url'),
            installer=repin.get('installer'),
            script=repin.get('script'),
            upstream_min_os_file=repin.get('upstream_min_os_file'),
        )


@dataclass(frozen=True)
class _Assignment:
    """What a source file assigns to a key."""

    # The value, with its quotes taken off; a value wrapped in parentheses over
    # several lines has its string literals joined.
    value: str
    # The value as written, for finding the commit that set it: the first
    # string literal of a wrapped one, which is a line of its own.
    raw: str
    # Whether the value is wrapped in parentheses, so that its line doesn't
    # carry the key.
    wrapped: bool


# What a wrapped value is made of: a string, a comment, a parenthesis, or the
# rest.
_VALUE_TOKEN = re.compile(r"""'[^'\n]*'|"[^"\n]*"|#[^\n]*|[()]|[^()'"#]+""")


def _assignment(contents: str, key: str) -> _Assignment | None:
    """The first `key = <value>` of `contents`, a Python or GN source, or None.

    The value is read as a formatter may lay it out: indented, followed by a
    comment, or wrapped in parentheses over several lines.
    """
    match = re.search(
        rf'(?m)^[ \t]*{re.escape(key)}[ \t]*=(?!=)[ \t]*', contents
    )
    if not match:
        return None
    rest = contents[match.end() :]

    if not rest.startswith('('):
        line = rest.split('\n', 1)[0].split('#', 1)[0].strip()
        return _Assignment(
            value=line.replace('"', '').replace("'", ''),
            raw=line,
            wrapped=False,
        )

    literals = []
    depth = 0
    for token in _VALUE_TOKEN.finditer(rest):
        text = token.group()
        if text == '(':
            depth += 1
        elif text == ')':
            depth -= 1
            if depth == 0:
                break
        elif text[0] in '\'"':
            literals.append(text)
    if not literals:
        return None
    return _Assignment(
        value=''.join(literal[1:-1] for literal in literals),
        raw=literals[0],
        wrapped=True,
    )


def get_assigned_value(contents: str, lookup: str) -> str | None:
    """The value `contents`, a Python or GN source, assigns to `lookup`, with
    its quotes taken off, or None if it doesn't."""
    assignment = _assignment(contents, lookup)
    return assignment.value if assignment else None


def _literal_assignments(
    source: str,
) -> dict[str, tuple[int, int, str | int]]:
    """The module-level `NAME = <literal>` assignments of Python `source`, as
    `name -> (start, end, value)`, where the span is the literal's own bytes in
    the UTF-8 text, which leaves any parentheses around it alone."""
    data = source.encode('utf-8')
    line_starts = [0]
    for line in data.splitlines(keepends=True):
        line_starts.append(line_starts[-1] + len(line))

    assignments = {}
    for node in ast.parse(source).body:
        if (
            isinstance(node, ast.Assign)
            and len(node.targets) == 1
            and isinstance(node.targets[0], ast.Name)
            and isinstance(node.value, ast.Constant)
        ):
            value = node.value
            assignments[node.targets[0].id] = (
                line_starts[value.lineno - 1] + value.col_offset,
                line_starts[value.end_lineno - 1] + value.end_col_offset,
                value.value,
            )
    return assignments


def _pin_python_constants(
    source: str, values: dict[str, str | int], script: str
) -> str:
    """`source`, a Python script, with the literal each module-level
    `NAME = <literal>` of `values` assigns replaced by the value.

    The literal is found by parsing the script and replaced where it stands,
    so how a formatter lays the assignment out (a value wrapped in parentheses,
    on its own line) doesn't matter, and the result is read back the same way:
    a constant the script lacks as a literal, or one that doesn't come out as
    asked, fails the pin rather than leaving the old value in place.

    Raises:
        BadOutcomeException: If `script`, named in the message, doesn't assign
            one of the constants a literal, or the result doesn't hold the
            values.
    """
    found = _literal_assignments(source)
    missing = sorted(set(values) - set(found))
    if missing:
        raise BadOutcomeException(
            f'Could not find a literal assignment of {", ".join(missing)} in '
            f'{script}.'
        )

    data = source.encode('utf-8')
    for name in sorted(values, key=lambda name: found[name][0], reverse=True):
        start, end, _ = found[name]
        data = data[:start] + repr(values[name]).encode('utf-8') + data[end:]
    result = data.decode('utf-8')

    pinned = _literal_assignments(result)
    wrong = sorted(
        name
        for name in values
        if pinned.get(name, (0, 0, None))[2] != values[name]
    )
    if wrong:
        raise BadOutcomeException(
            f'Pinning {", ".join(wrong)} in {script} did not set the value.'
        )
    return result


class Toolchain:
    """Base class for a hermetic toolchain, driven by its `ToolchainSpec`."""

    def __init__(self, spec: ToolchainSpec) -> None:
        self.spec = spec

    # -- detection ----------------------------------------------------------

    def _values(self, ref: Version | str) -> tuple[str | None, ...]:
        """The detection constants' values at `ref`, None for one missing,
        including from a file `ref` lacks."""
        present = set(
            repository.chromium.run_git(
                'ls-tree', '--name-only', str(ref), '--', *self.spec.files
            ).splitlines()
        )
        files = [file for file in self.spec.files if file in present]
        text = (
            repository.chromium.read_file(*files, commit=str(ref))
            if files
            else ''
        )
        return tuple(get_assigned_value(text, key) for key in self.spec.keys)

    def was_updated(
        self, working: Version | str, target: Version | str
    ) -> bool:
        """Whether any detection constant has another value at `target` than
        at `working`."""
        return self._values(working) != self._values(target)

    def is_published(self, target: Version | str) -> bool:
        """Whether a built toolchain is already available for `target`.

        This function can be overridden for custom checks.
        """
        del target
        return False

    def _revision(self, ref: Version | str) -> str:
        """A human-readable identifier of the toolchain pinned at `ref`.

        Joins the detection constants' values, e.g. the Rust triple
        `RUST_REVISION-RUST_SUB_REVISION-CLANG_REVISION` or the Windows
        `SDK_VERSION-TOOLCHAIN_HASH`.
        """
        return '-'.join(value or '?' for value in self._values(ref))

    # -- culprit attribution (shared by all toolchain types) ----------------

    def _culprit_regex(self, ref: Version | str) -> str | None:
        """Builds the `git log -G` alternation identifying the culprit commit.

        Reads the culprit constants' values as written at `ref` (quotes kept,
        so that they can be pickaxed against the file) and joins them as
        `key = <escaped value>` alternatives; for a value wrapped in
        parentheses, whose line doesn't carry the key, as its first literal.
        Returns None when none of the constants can be read.
        """
        text = repository.chromium.read_file(*self.spec.files, commit=str(ref))
        parts = []
        for key in self.spec.keys:
            assignment = _assignment(text, key)
            if assignment is None:
                continue
            raw = re.escape(assignment.raw)
            parts.append(raw if assignment.wrapped else f'{key} = {raw}')
        return '|'.join(parts) if parts else None

    def _pickaxe(
        self, ref: Version | str, since: Version | str | None = None
    ) -> tuple[str, str]:
        """Returns the `(hash, subject)` of the culprit commit, best-effort.

        Pickaxes the culprit files for the commit that set their current values
        at `ref`, optionally restricted to the `since..ref` range. Returns
        empty strings when nothing matches.
        """
        regex = self._culprit_regex(ref)
        if not regex:
            return '', ''
        range_arg = f'{since}..{ref}' if since is not None else str(ref)
        out = repository.chromium.run_git(
            'log',
            '--extended-regexp',
            '-G',
            regex,
            '--pretty=%H%x00%s',
            '-1',
            range_arg,
            '--',
            *self.spec.files,
        )
        commit_hash, _, subject = out.partition('\x00')
        return commit_hash, subject

    def find_culprit(
        self, ref: Version | str, culprit: str | None = None
    ) -> str:
        """The single culprit-resolution method used by every toolchain.

        Returns `culprit` verbatim when provided; otherwise pickaxes the
        culprit files for the Chromium commit that set their current values at
        `ref`.
        """
        if culprit:
            return culprit
        commit_hash, _ = self._pickaxe(ref)
        if not commit_hash:
            raise InvalidInputException(
                f'Could not find the Chromium commit pinning the '
                f'{self.spec.label} toolchain at {ref}. Pass '
                '[bold cyan]--culprit[/] to point at it explicitly.'
            )
        return commit_hash

    # -- advisory (consumed by brockit's pre-run checks) --------------------

    def check(
        self, working: Version | str, target: Version | str
    ) -> ToolchainAdvisory | None:
        """Returns an advisory when a new toolchain is needed, else None.

        The advisory is only produced if a change is detected for the current
        version upgrade range.
        """
        if not self.was_updated(working, target):
            return None

        commit_hash, subject = self._pickaxe(target, since=working)
        return ToolchainAdvisory(
            description=(
                f'{self.spec.label} has been updated. '
                f'{self._revision(working)} ➜ '
                f'{self._revision(target)}'
            ),
            advice=self.spec.advice,
            commit_hash=commit_hash,
            commit_message=subject,
        )

    # -- CI launch (shared by all toolchain types) --------------------------

    def trigger(
        self, version: Version | str, *, watch: bool = False, **properties
    ) -> bool:
        """Triggers this toolchain's CI job(s) for `version`.

        Toolchains with a `build_param` carry the tag there and take no
        `properties`. Toolchains that declare `spec.properties` instead receive
        a JSON `PROPERTIES` payload, which `_properties_payload` builds:
        declared fields it can default are filled in, and any it cannot must be
        supplied here as a keyword argument.

        Returns whether the pipelines finished successfully (see
        `ci.jenkins.JenkinsCi.trigger`): always True when not watching.
        """
        # Toolchains with a build parameter carry the tag there; the ones that
        # take a PROPERTIES payload (see `spec.properties`) send no build param.
        params = (
            {self.spec.build_param: str(version)}
            if self.spec.build_param
            else {}
        )
        return JenkinsCi.from_config().trigger(
            self.spec.job_urls,
            params=params,
            properties=self._properties_payload(version, properties),
            watch=watch,
            title=f'{self.spec.label} · Chromium {version}',
        )

    def _properties_payload(
        self, version: Version | str, provided: dict
    ) -> dict | None:
        """Builds the `PROPERTIES` payload, checking every field is provided."""
        if self.spec.properties is None:
            if provided:
                raise InvalidInputException(
                    f'The {self.spec.label} toolchain takes no properties.'
                )
            return None

        payload = dict(provided)
        if 'chromium_ref' in self.spec.properties:
            # Recipes take fully-qualified refs, never a bare tag.
            payload.setdefault('chromium_ref', f'refs/tags/{version}')
        if 'brave_subrevision' in self.spec.properties:
            payload.setdefault('brave_subrevision', FIRST_BRAVE_SUBREVISION)
        if set(payload) != set(self.spec.properties):
            raise InvalidInputException(
                f'The {self.spec.label} toolchain requires the properties '
                f'{sorted(self.spec.properties)}; got {sorted(payload)}.'
            )
        return payload

    # -- recovery (auto-resolve a needed toolchain during a lift) -----------

    def ensure_published(self, target: Version) -> bool:
        """Best-effort auto-resolution of a needed toolchain during a lift.

        This method builds the toolchain if nobody has. A toolchain that is
        already published is just used with no need for a CI job. The repin
        itself is left to the caller, as a lift commits it only after its
        version commit.

        Returns True when the toolchain is available to be repinned, so the
        caller can drop the advisory.
        """
        try:
            return self.is_published(target) or self.trigger(target, watch=True)
        except (InvalidInputException, BadOutcomeException):
            return False

    # -- repin (in-tree pin + commit), overridden where applicable ----------

    def repin(
        self, version: Version, culprit: str | None = None, **kwargs
    ) -> None:
        """Repins the in-tree pin to the published toolchain and commits it.

        `**kwargs` absorbs toolchain-specific repin arguments (e.g. Rust's
        `brave_subrevision`) so callers that dispatch generically across
        toolchains (see `_RepinToolchainTask` in brockit.py) can forward them
        uniformly.
        """
        del version, culprit, kwargs
        raise InvalidInputException(
            f'The {self.spec.label} toolchain has no automated repin.'
        )

    @staticmethod
    def _require_no_staged_files() -> None:
        """Guards repin against clobbering an in-progress staged change."""
        status = GitStatus()
        if status.has_staged_files():
            raise InvalidInputException(
                'Staged files detected. Please commit or unstage changes '
                'before generating a toolchain update:\n%s'
                % '\n'.join(status.get_all_staged_entries())
            )


@dataclass(frozen=True)
class ToolchainAdvisory:
    """A pre-run advisory that a new toolchain is required."""

    # One-line summary of what changed (e.g. "Rust toolchain has been updated.
    # <old> ➜ <new>").
    description: str

    # Guidance on how to resolve it by hand (the toolchain's `spec.advice`).
    advice: str

    # The Chromium commit that introduced the change, and its subject line --
    # rendered as the attributed culprit in the advisory.
    commit_hash: str
    commit_message: str


class RustToolchain(Toolchain):
    """The Rust/WASM toolchain, pinned in `EXTRA_DEPS`."""

    def __init__(self) -> None:
        super().__init__(ToolchainSpec.from_entry('rust', TOOLCHAINS['rust']))

    def is_published(self, target: Version | str) -> bool:
        """Whether the published Rust archive already exists for `target`.

        Suppresses the advisory once CI has built and uploaded the toolchain.
        """
        url = self.spec.published_url.format(revision=self._revision(target))
        try:
            response = requests.head(url, allow_redirects=True, timeout=5)
            return response.status_code == 200
        except requests.RequestException:
            # Assume the toolchain is not available if the request fails.
            return False

    @staticmethod
    def _upstream_stem(text: str) -> str:
        """Build the upstream toolchain package stem from the revision scripts.

        Matches `package_rust.RUST_TOOLCHAIN_PACKAGE_NAME` minus the `.tar.xz`
        suffix --
        `rust-toolchain-<RUST_REVISION>-<RUST_SUB_REVISION>-<CLANG_REVISION>` --
        built from the scripts' source so brockit needn't import `package_rust`
        (which pulls in gclient). Value patterns mirror
        `tools/clang/scripts/upload_revision.py`: quoted strings, bare-integer
        sub-revision.
        """

        def read(key: str, value: str) -> str:
            match = re.search(rf'{key} = {value}', text)
            if not match:
                raise InvalidInputException(
                    f'{key} not found in the Rust revision scripts.'
                )
            return match.group(1)

        quoted, integer = r"'([0-9a-z-]+)'", r'([0-9]+)'
        return (
            'rust-toolchain-'
            f'{read("RUST_REVISION", quoted)}-'
            f'{read("RUST_SUB_REVISION", integer)}-'
            f'{read("CLANG_REVISION", quoted)}'
        )

    @staticmethod
    def _commit_title(objects: list[dict]) -> str:
        """Build a commit subject naming the exact toolchain build being pinned.

        We build the title to show the new toolchain's relevant details, being
        the rust version, and the clang revision it was built with. The
        trailing `sub` is the upstream rust sub revision (RUST_SUB_REVISION),
        not Brave's respin counter. The result is something like this:

          Rust/WASM toolchain (4c4205163abc-5, llvmorg-23-init-10931-g20b6ec77,
          sub 5)

        The values in the title are extracted from the first object's tarball
        name.
        """
        name = objects[0]['object_name'].removesuffix('.tar.xz')
        match = re.search(
            r'rust-toolchain-(?P<rust>[0-9a-f]+)-(?P<sub>\d+)-'
            r'(?P<clang>llvmorg-.+)-(?P<brave>\d+)$',
            name,
        )
        if not match:
            return f'Rust/WASM toolchain {name}'
        return (
            f'Rust/WASM toolchain ({match["rust"][:12]}-{match["sub"]}, '
            f'{match["clang"]}, sub {match["sub"]})'
        )

    # pylint: disable=arguments-differ
    def repin(
        self,
        version: Version,
        culprit: str | None = None,
        *,
        brave_subrevision: int = FIRST_BRAVE_SUBREVISION,
    ) -> None:
        """Repins the Rust/WASM `EXTRA_DEPS` entry and commits it."""
        self._require_no_staged_files()

        ref = str(version)
        revision_text = repository.chromium.read_file(
            *self.spec.files, commit=ref
        )
        upstream_stem = self._upstream_stem(revision_text)

        try:
            extra_dep = build_rust_toolchain.rust_toolchain_extra_dep(
                upstream_stem, brave_subrevision
            )
        except RuntimeError as e:
            raise BadOutcomeException(str(e)) from e
        objects = extra_dep[build_rust_toolchain.RUST_TOOLCHAIN_DEP_PATH][
            'objects'
        ]

        installer = self.spec.installer
        path = repository.brave.root / installer
        revision = install_extra_deps.format_setdep_revision(
            build_rust_toolchain.RUST_TOOLCHAIN_DEP_PATH, objects
        )

        before = path.read_bytes()
        try:
            install_extra_deps.setdep([revision], extra_deps_file=path)
        except ValueError as e:
            raise InvalidInputException(str(e)) from e

        if path.read_bytes() == before:
            terminal.log_task(
                f'{installer} is already up to date; nothing to commit.'
            )
            return

        commit_hash = self.find_culprit(ref, culprit)
        repository.brave.run_git('add', installer)
        repository.brave.git_commit(
            self._commit_title(objects),
            env={
                **os.environ,
                'tags': 'toolchain',
                'culprit': commit_hash,
            },
        )


class XcodeToolchain(Toolchain):
    """The hermetic Xcode toolchain, pinned in `download_hermetic_xcode.py`."""

    # Matches the provenance comment above the pinned constants in the hermetic
    # Xcode script so it can be regenerated from the freshly resolved toolchain.
    # Spans the opening line and any contiguous comment lines that follow,
    # stopping at the first non-comment line (the constants).
    _PROVENANCE_COMMENT_RE = re.compile(
        r'^# This contains binaries from Xcode\b.*\n(?:#.*\n)*', re.MULTILINE
    )

    # Matches the `MAC_MINIMUM_OS_VERSION` block, with its leading comment lines
    # plus the assignment, in both Chromium's `build/mac_toolchain.py` and the
    # hermetic downloader. The Xcode `repin` lifts this block from upstream and
    # drops it into the downloader verbatim. Each block is preceded by a blank
    # line, so the contiguous comment run never reaches further up.
    _MIN_OS_VERSION_BLOCK_RE = re.compile(
        r'(?:^#.*\n)*^MAC_MINIMUM_OS_VERSION = \[[^\]]*\]\n', re.MULTILINE
    )

    def __init__(self) -> None:
        super().__init__(ToolchainSpec.from_entry('xcode', TOOLCHAINS['xcode']))

    def is_published(self, target: Version | str) -> bool:
        """Whether a published Xcode toolchain index exists for `target`."""
        try:
            mac_sdk_gni = repository.chromium.read_file(
                self.spec.files[0], commit=str(target)
            )
            sdk_info = build_xcode_toolchain.MacSdkInfo.from_gni(mac_sdk_gni)
            build_xcode_toolchain.fetch_published_index(sdk_info)
        except (RuntimeError, OSError):
            return False
        return True

    @staticmethod
    def _provenance_comment(
        sdk_info: build_xcode_toolchain.MacSdkInfo, index: dict
    ) -> str:
        """Render the wrapped provenance comment for the resolved toolchain.

        Records, the Xcode version/build and Metal build the index reports
        alongside the macOS SDK version/build, so the in-tree downloader keeps
        documenting exactly what its archive contains now that it no longer
        carries an `XCODE_VERSION` constant.
        """
        metal_build = index.get('metal_build') or 'unknown'
        sentence = (
            f"This contains binaries from Xcode {index['xcode_version']} "
            f"({index['xcode_build']}) along with the macOS "
            f"{sdk_info.sdk_version} SDK ({sdk_info.product_build_version}) "
            f"and the Metal toolchain ({metal_build})."
        )
        return (
            textwrap.fill(
                sentence, width=79, initial_indent='# ', subsequent_indent='# '
            )
            + '\n'
        )

    @staticmethod
    def _archive_size(url: str) -> int:
        """The size in bytes of the published archive at `url`."""
        try:
            response = requests.head(url, allow_redirects=True, timeout=30)
            response.raise_for_status()
            return int(response.headers['Content-Length'])
        except (requests.RequestException, KeyError, ValueError) as e:
            raise BadOutcomeException(
                f'Could not determine the size of {url}: {e}'
            ) from e

    def _rewrite_hermetic_xcode_script(
        self,
        sdk_info: build_xcode_toolchain.MacSdkInfo,
        index: dict,
        mac_toolchain_py: str,
    ) -> bool:
        """Pins the archive hash, size, and SDK constants, refreshes the
        provenance comment, and mirrors Chromium's `MAC_MINIMUM_OS_VERSION`
        block.

        `mac_toolchain_py` is the upstream `build/mac_toolchain.py` source the
        minimum-OS block is lifted from.

        Returns True if the on-disk file actually changed, False when it was
        already pinned to these exact values (so the caller can skip
        committing).
        """
        script_path = repository.brave.root / self.spec.script
        original = script_path.read_bytes().decode('utf-8')
        sdk_version = sdk_info.sdk_version
        build_version = sdk_info.product_build_version

        content = _pin_python_constants(
            original,
            {
                'MAC_BINARIES_HASH': index['sha256sum'],
                'MAC_BINARIES_SIZE': int(index['size_bytes']),
                'MAC_SDK_OFFICIAL_VERSION': sdk_version,
                'MAC_SDK_OFFICIAL_BUILD_VERSION': build_version,
            },
            self.spec.script,
        )
        content, provenance = self._PROVENANCE_COMMENT_RE.subn(
            lambda _: self._provenance_comment(sdk_info, index),
            content,
            count=1,
        )
        if not provenance:
            raise BadOutcomeException(
                f'Could not find the provenance comment in {self.spec.script}.'
            )

        # Lift the minimum-OS gate (and its comment) verbatim from upstream.
        upstream_min_os = self._MIN_OS_VERSION_BLOCK_RE.search(mac_toolchain_py)
        if upstream_min_os is None:
            raise InvalidInputException(
                'Could not find the MAC_MINIMUM_OS_VERSION block in '
                f'{self.spec.upstream_min_os_file}.'
            )
        content, min_os = self._MIN_OS_VERSION_BLOCK_RE.subn(
            lambda _: upstream_min_os.group(0), content, count=1
        )
        if not min_os:
            raise BadOutcomeException(
                f'Could not find the MAC_MINIMUM_OS_VERSION block in '
                f'{self.spec.script}.'
            )

        if content == original:
            return False

        script_path.write_text(content, encoding='utf-8', newline='')
        return True

    # This toolchain takes no extra repin arguments, unlike the base's
    # `**kwargs` catch-all; see the base `repin`'s docstring.
    # pylint: disable=arguments-differ
    def repin(self, version: Version, culprit: str | None = None) -> None:
        """Repins `download_hermetic_xcode.py` and commits it."""
        self._require_no_staged_files()

        ref = str(version)
        mac_sdk_gni = repository.chromium.read_file(
            self.spec.files[0], commit=ref
        )
        mac_toolchain_py = repository.chromium.read_file(
            self.spec.upstream_min_os_file, commit=ref
        )
        try:
            sdk_info = build_xcode_toolchain.MacSdkInfo.from_gni(mac_sdk_gni)
        except RuntimeError as e:
            raise BadOutcomeException(str(e)) from e

        try:
            index = build_xcode_toolchain.fetch_published_index(sdk_info)
        except RuntimeError as e:
            raise BadOutcomeException(str(e)) from e

        # Indices published before `size_bytes` was introduced lack it, so the
        # archive size is taken from the bucket instead.
        if 'size_bytes' not in index:
            index['size_bytes'] = self._archive_size(index['url'])

        if not self._rewrite_hermetic_xcode_script(
            sdk_info, index, mac_toolchain_py
        ):
            terminal.log_task(
                f'{self.spec.script} is already pinned to these '
                'values; nothing to commit.'
            )
            return

        commit_hash = self.find_culprit(ref, culprit)
        title = (
            f'Switch to Xcode {index["xcode_version"]} {index["xcode_build"]}'
        )
        repository.brave.run_git('add', self.spec.script)
        repository.brave.git_commit(
            title,
            env={
                **os.environ,
                'tags': 'toolchain',
                'culprit': commit_hash,
            },
        )


class WindowsToolchain(Toolchain):
    """The hermetic Windows SDK / VS toolchain.

    We rely on gclient's toolchain override with a
    `env.GYP_MSVS_HASH_<TOOLCHAIN_HASH> = '<hash>'` entry in
    `build/commands/lib/config.ts`.
    """

    _GYP_MSVS_HASH_RE = re.compile(r"env\.GYP_MSVS_HASH_\w+ = '[^']*'")

    def __init__(self) -> None:
        super().__init__(
            ToolchainSpec.from_entry('windows', TOOLCHAINS['windows'])
        )

    def is_published(self, target: Version | str) -> bool:
        """Whether a published Windows toolchain index exists for `target`."""
        try:
            vs_toolchain_py = repository.chromium.read_file(
                self.spec.files[0], commit=str(target)
            )
            sdk_info = build_windows_toolchain.WinSdkInfo.from_vs_toolchain_py(
                vs_toolchain_py
            )
            build_windows_toolchain.fetch_published_index(sdk_info)
        except (RuntimeError, OSError):
            return False
        return True

    def _rewrite_config_ts(
        self, sdk_info: build_windows_toolchain.WinSdkInfo, index: dict
    ) -> bool:
        """Pins the `GYP_MSVS_HASH_<hash>` override in `config.ts`.

        Returns True if the on-disk file actually changed, False when it was
        already pinned to these exact values (so the caller can skip
        committing).
        """
        script_path = repository.brave.root / self.spec.script
        original = script_path.read_bytes().decode('utf-8')
        replacement = (
            f"env.GYP_MSVS_HASH_{sdk_info.toolchain_hash} = '{index['hash']}'"
        )
        content, count = self._GYP_MSVS_HASH_RE.subn(
            replacement, original, count=1
        )
        if count == 0:
            raise InvalidInputException(
                'Could not find a `env.GYP_MSVS_HASH_<hash> = \'<hash>\'` '
                f'override to rewrite in {self.spec.script}.'
            )
        if content == original:
            return False

        script_path.write_text(content, encoding='utf-8', newline='')
        return True

    # This toolchain takes no extra repin arguments, unlike the base's
    # `**kwargs` catch-all; see the base `repin`'s docstring.
    # pylint: disable=arguments-differ
    def repin(self, version: Version, culprit: str | None = None) -> None:
        """Repins `build/commands/lib/config.ts`'s `GYP_MSVS_HASH_*` override.

        Reads the `SDK_VERSION`/`TOOLCHAIN_HASH`/packaged-VS pins from
        Chromium's `build/vs_toolchain.py` at `version`, downloads the
        matching published toolchain index, and rewrites the `GYP_MSVS_HASH_*`
        override.
        """
        self._require_no_staged_files()

        ref = str(version)
        vs_toolchain_py = repository.chromium.read_file(
            self.spec.files[0], commit=ref
        )
        try:
            sdk_info = build_windows_toolchain.WinSdkInfo.from_vs_toolchain_py(
                vs_toolchain_py
            )
        except RuntimeError as e:
            raise BadOutcomeException(str(e)) from e

        try:
            index = build_windows_toolchain.fetch_published_index(sdk_info)
        except RuntimeError as e:
            raise BadOutcomeException(str(e)) from e

        if not self._rewrite_config_ts(sdk_info, index):
            terminal.log_task(
                f'{self.spec.script} is already pinned to these '
                'values; nothing to commit.'
            )
            return

        commit_hash = self.find_culprit(ref, culprit)
        title = f'Switch to Windows SDK {sdk_info.sdk_version_in_comment}'
        repository.brave.run_git('add', self.spec.script)
        repository.brave.git_commit(
            title,
            env={
                **os.environ,
                'tags': 'toolchain',
                'culprit': commit_hash,
            },
        )
