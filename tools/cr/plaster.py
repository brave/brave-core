#!/usr/bin/env vpython3
# Copyright (c) 2025 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

from __future__ import annotations

import abc
import argparse
import ast
from collections.abc import Iterator, KeysView, Mapping
from dataclasses import dataclass, field
import difflib
import hashlib
import itertools
import logging
import mmap
from pathlib import Path, PurePath
import json
import os
import platform
import re
import string
import subprocess
import sys
import tempfile
import textwrap
from types import MappingProxyType
from typing import Callable, ClassVar, Final

from rich.markdown import Markdown
import yaml

from terminal import IncendiaryErrorHandler, console, is_verbose, terminal
from repository import Repository
import repository

# A round-about import for https://github.com/keleshev/schema, vendored under
# depot_tools. It could be helpful to deploy this under our own third_party in
# the future.
sys.path.insert(
    0,
    str(
        Path(__file__).resolve().parents[3]
        / 'third_party'
        / 'depot_tools'
        / 'third_party'
    ),
)
import schema  # pylint: disable=wrong-import-position,import-error

# The path to the directory containing plaster files in brave-core.
PLASTER_FILES_PATH = repository.brave.root / 'rewrite'

# The path to the directory where patch files are stored in brave-core.
PATCHES_PATH = repository.brave.root / 'patches'

# The plaster file extension.
PLASTER_EXTENSION = '.yaml'

# The file listing every repository brave-core patches.
REPOSITORIES_FILE = PATCHES_PATH / '.repositories.cfg'

# The chromium paths `update_patches` writes no patch for.
UPDATE_PATCHES_EXCLUSIONS_FILE = (
    repository.brave.root / 'build' / 'update_patches_exclusions.cfg'
)

# A particular gitattributes file that is used to ensure we get deterministic
# patch output across platforms and git versions.
PLASTER_GITATTRIBUTES_PATH = Path(__file__).parent / 'plaster_gitattributes'

# The declarative ast-grep rewriters spec, loaded and validated by
# `RewritersEval`.
REWRITERS_FILE = Path(__file__).parent / 'rewriters.pyl'


class PlasterError(Exception):
    """Base class for errors reported by the plaster tool."""


class PlasterFileNeedsRegen(PlasterError):
    pass


class OrphanedPlasterError(PlasterError):
    """Raised when a plaster's target source cannot be read from git.

    Typically this means the upstream file was moved or deleted, so the plaster
    now points at a path that no longer exists in HEAD.
    """


class PlasterApplyError(PlasterError):
    """Raised when applying a plaster file produces substitution errors."""

    def __init__(self, errors: list[str]):
        self.errors = errors
        super().__init__(
            'There were errors attempting to apply the patches:\n'
            + '\n'.join(errors)
        )


class RewritersSchemaError(PlasterError):
    """Raised when `rewriters.pyl` does not conform to the expected schema."""


class RepositoriesFileError(PlasterError):
    """Raised when `patches/.repositories.cfg` is missing or malformed."""


class ExcludedPlasterError(PlasterError):
    """Raised for plaster files whose source `update_patches` excludes.

    `update_patches` writes no patch for an excluded path, so an unscoped run
    deletes the patch such a plaster writes.
    """


class UpdatePatchesExclusions:
    """The chromium paths `update_patches` writes no patch for.

    Read from `build/update_patches_exclusions.cfg` as `exclusionsFilter()` in
    `build/commands/lib/updatePatches.ts` reads it: each line is `+<pattern>`,
    excluding the paths it matches, or `-<pattern>`, keeping them whichever `+`
    line also matches. A pattern is a path, a `<prefix>*` or a `*<suffix>`.
    """

    # Process-wide instance, loaded once by `load`.
    _instance: ClassVar[UpdatePatchesExclusions | None] = None

    def __init__(self, content: str):
        self._excluded: list[str] = []
        self._kept: list[str] = []
        for number, line in enumerate(content.splitlines(), 1):
            entry = line.split('#', 1)[0].strip()
            if not entry:
                continue
            sign, pattern = entry[0], entry[1:].strip()
            if sign not in ('+', '-'):
                raise PlasterError(
                    f'{UPDATE_PATCHES_EXCLUSIONS_FILE.name} line {number} '
                    f'must start with + or -: {entry}'
                )
            (self._excluded if sign == '+' else self._kept).append(pattern)

    @classmethod
    def load(cls) -> UpdatePatchesExclusions:
        """Return the process-wide exclusions, reading the file once."""
        if cls._instance is None:
            cls._instance = cls(
                UPDATE_PATCHES_EXCLUSIONS_FILE.read_text(encoding='utf-8')
            )
        return cls._instance

    @staticmethod
    def _matches(pattern: str, path: str) -> bool:
        if pattern.startswith('*'):
            return path.endswith(pattern[1:])
        if pattern.endswith('*'):
            return path.startswith(pattern[:-1])
        return path == pattern

    def excludes(self, path: PurePath) -> bool:
        """Whether `update_patches` writes no patch for chromium's `path`."""
        posix = path.as_posix()
        return not any(
            self._matches(pattern, posix) for pattern in self._kept
        ) and any(self._matches(pattern, posix) for pattern in self._excluded)


class Repositories:
    """The repositories brave-core patches, from `patches/.repositories.cfg`."""

    # The gn source-root prefix every entry carries, `//` being chromium's
    # `src/`, exactly as a gn label spells it.
    SOURCE_ROOT_PREFIX: ClassVar[str] = '//'

    # Process-wide instance, loaded once from REPOSITORIES_FILE by `load`.
    _instance: ClassVar[Repositories | None] = None

    def __init__(self, content: bytes):
        """Parse and validate `content` (the bytes of a repositories file).

        Raises RepositoriesFileError when an entry is malformed or duplicated,
        or when chromium's own `src` is not listed.
        """
        # Every repository the file lists, longest path first, with chromium's
        # own `src` last.
        self._repositories: tuple[Repository, ...] = self._parse(content)

    @classmethod
    def load(cls) -> Repositories:
        """Return the process-wide Repositories, reading the file once."""
        if cls._instance is None:
            try:
                content = REPOSITORIES_FILE.read_bytes()
            except OSError as e:
                raise RepositoriesFileError(
                    f'Failed to read {REPOSITORIES_FILE}: {e}'
                ) from e
            cls._instance = cls(content)
        return cls._instance

    # -- access -------------------------------------------------------------

    def __iter__(self) -> Iterator[Repository]:
        """Every repository, longest path first."""
        return iter(self._repositories)

    def __len__(self) -> int:
        return len(self._repositories)

    @property
    def chromium(self) -> Repository:
        """Chromium's own `src`, which the file always lists."""
        return repository.chromium

    def find(self, path: PurePath) -> Repository | None:
        """The repository rooted exactly at `path`, relative to `src/`.

        None where no repository is rooted there, which is how a patch
        directory plaster does not manage is told apart from one it does.
        """
        return next(
            (
                repo
                for repo in self._repositories
                if repo.relative_to_chromium == path
            ),
            None,
        )

    def split(self, source: PurePath) -> tuple[Repository, PurePath]:
        """The repository holding `source`, and the path of it within.

        `source` is relative to `src/`. The most specific repository claims
        it, and anything carrying no repository's prefix falls to chromium's
        own `src`.
        """
        for repo in self._repositories:
            try:
                return repo, PurePath(
                    source.relative_to(repo.relative_to_chromium)
                )
            except ValueError:
                continue  # A different repository's prefix, or none.
        # `src` is relative to every path and the file is required to list it,
        # so a validated instance never reaches this.
        raise RepositoriesFileError(
            f'{REPOSITORIES_FILE}: no repository holds {str(source)!r}'
        )

    # -- parsing ------------------------------------------------------------

    def _parse(self, content: bytes) -> tuple[Repository, ...]:
        """Parse and validate the repositories file's bytes.

        One repository per line, `#` opening a comment, as the other `.cfg`
        files in the tree are written. Each is a gn-style source-absolute
        path, `//` being the source root, `src/`, so `//v8` is `src/v8` and
        `//` on its own is `src` itself.
        """
        prefix = self.SOURCE_ROOT_PREFIX
        paths: list[PurePath] = []
        for line_number, raw_line in enumerate(
            content.decode('utf-8').splitlines(), 1
        ):
            line = raw_line.split('#', 1)[0].strip()
            if not line:
                continue
            # The prefix each RepositoriesFileError carries, naming the line it
            # was read from, as the other `.cfg` readers in the tree do.
            at_line = f'{REPOSITORIES_FILE}:{line_number}: repository path'
            if not line.startswith(prefix):
                raise RepositoriesFileError(
                    f'{at_line} {line!r} must be source-absolute, i.e. start '
                    f'with `{prefix}`, which is `src/`'
                )
            candidate = PurePath(line[len(prefix) :].strip('/'))
            # A path is a prefix of both a `rewrite/` and a `patches/` path,
            # so anything that does not stay inside those trees cannot be
            # resolved against them.
            if candidate.is_absolute() or '..' in candidate.parts:
                raise RepositoriesFileError(
                    f'{at_line} {line!r} must stay under `{prefix}` and '
                    f'cannot traverse upwards'
                )
            if candidate in paths:
                raise RepositoriesFileError(
                    f'{at_line} {line!r} is listed more than once'
                )
            paths.append(candidate)

        # The empty path is `src` itself, which every patch outside another
        # repository belongs to, so nothing resolves without it.
        if PurePath() not in paths:
            raise RepositoriesFileError(
                f'{REPOSITORIES_FILE}: does not list chromium\'s own `src`; '
                f'add a `{prefix}` line for it'
            )

        # Longest first, so the most specific repository claims a path,
        # leaving `src` last as the fallback for everything unprefixed.
        return tuple(
            self._repository_at(path)
            for path in sorted(paths, key=lambda p: len(p.parts), reverse=True)
        )

    @staticmethod
    def _repository_at(path: PurePath) -> Repository:
        """The `Repository` rooted at `path`, relative to `src/`."""
        # `src` is named directly rather than joined as an empty path, so the
        # instance compares equal to `repository.chromium` and keeps reporting
        # `is_chromium`.
        if not path.parts:
            return repository.chromium
        return Repository(repository.chromium.root / path)


@dataclass(frozen=True)
class PlasterTarget:
    """What a plaster file targets: a source in a repository, and its patch.

    A plaster lives at `rewrite/<path>.yaml`, where `<path>` is its target
    source relative to chromium's `src/`. That path alone says which
    repository holds the source, since a repository plaster supports occupies
    its own prefix of the `rewrite/` tree (see `Repositories`).

    Splitting it back out is what the rest of the tool needs: git commands run
    in the owning repository and take a path relative to it, and a `.patchinfo`
    records its `appliesTo` path the same way.
    """

    # The repository holding the source.
    repository: Repository

    # The source, relative to `repository`'s root. This is the path git
    # commands take, and the one a `.patchinfo` records under `appliesTo`.
    source: PurePath

    # The patch file, relative to cwd like every other path in the tool.
    patch: Path

    @property
    def patchinfo(self) -> Path:
        """The patch's `.patchinfo` metadata file."""
        return self.patch.with_suffix('.patchinfo')

    @property
    def source_path(self) -> Path:
        """The source as a path from cwd, for reading it off disk."""
        return Path(self.repository.from_brave(self.source))

    @staticmethod
    def resolve(plaster_file: Path) -> PlasterTarget:
        """The target of the plaster file at `plaster_file`.

        Raises:
            PlasterError: if the path is not under `rewrite/`, or names a
                repository prefix with no source after it.
        """
        try:
            relative = PurePath(
                Path(plaster_file).relative_to(PLASTER_FILES_PATH)
            )
        except ValueError:
            raise PlasterError(
                f'Plaster file is not under {PLASTER_FILES_PATH}: '
                f'{plaster_file}'
            ) from None
        # `rewrite/base/foo.cc.yaml` -> `base/foo.cc`, the source relative to
        # `src/`, which is what carries the repository prefix.
        repo, source = Repositories.load().split(relative.with_suffix(''))
        if not source.parts:
            raise PlasterError(
                f'Plaster file names repository '
                f'{str(repo.relative_to_chromium)!r} but no source within it: '
                f'{plaster_file}'
            )
        return PlasterTarget(
            repository=repo,
            source=source,
            # A patch sits in its repository's directory under `patches/`,
            # named after the source with its separators flattened.
            patch=(
                PATCHES_PATH
                / repo.relative_to_chromium
                / f'{source.as_posix().replace("/", "-")}.patch'
            ),
        )


def plaster_for_patch(patch_path: PurePath) -> Path | None:
    """The plaster file that would generate `patch_path`, or None.

    `patch_path` is brave-relative, i.e. `patches/[<repository>/]<name>.patch`.
    The result is the path a plaster file for it would occupy, which is not
    necessarily a file that exists.

    None means the patch is not one plaster could own: a repository plaster
    does not support is left to be patched by hand, rather than reported as an
    error, so passing a whole directory of changed patches stays harmless.
    """
    if patch_path.suffix != '.patch':
        return None
    parts = patch_path.parts
    if len(parts) < 2 or parts[0] != 'patches':
        return None
    prefix = PurePath(*parts[1:-1])
    if Repositories.load().find(prefix) is None:
        return None
    # Only the file name is flattened; the directories above it are the
    # repository's own path and are already separated.
    source = patch_path.name[: -len('.patch')].replace('-', '/')
    return PLASTER_FILES_PATH / prefix / f'{source}{PLASTER_EXTENSION}'


@dataclass
class PathChecksumPair:
    """A path/checksum pair to check for changes in a file.

    This class is used to store the path to a file and its checksum, which
    provides a way to track changes in the file content.
    """

    # The file path relative to the brave-core root.
    path: Path

    # Cached checksum of the file content. It will be set to None if the file
    # does not exist.
    checksum: str | None = field(init=False)

    def __post_init__(self):
        """Initialize the PathChecksumPair and calculate the checksum."""
        self.checksum = self.calculate_file_checksum()

    def calculate_file_checksum(self) -> str | None:
        """Calculate the SHA-256 checksum of the file's raw bytes."""
        if not self.path.exists():
            return None
        checksum_generator = hashlib.sha256()
        with self.path.open('rb') as file:
            if os.fstat(file.fileno()).st_size == 0:
                return checksum_generator.hexdigest()
            with mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
                checksum_generator.update(mapped)
        return checksum_generator.hexdigest()

    def save_if_changed(self, new_content: str, dry_run: bool = False) -> bool:
        """Save new content to the file only if its checksum differs.

        Args:
            new_content:
              The new content to write to the file.
            dry_run:
              If True, the actual write will not be performed, only a check
              for changes will be made.
        Returns:
            bool:
              If the contents of the file are considered up-to-date, returns
              False. Otherwise, returns True, applying file changes if not doing
              a dry run.
        """
        new_checksum = hashlib.sha256(new_content.encode()).hexdigest()
        if self.checksum == new_checksum:
            return False  # No change detected
        logging.debug('Saving: %s', self.path)
        if not dry_run:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            # On Windows we checkout files in Linux mode, so we should make
            # sure not to use Windows newlines here.
            self.path.write_text(new_content, encoding='utf-8', newline='\n')
            assert new_checksum == self.calculate_file_checksum()
        self.checksum = new_checksum
        return True


@dataclass(frozen=True)
class Patchinfo:
    """In-memory representation of a parsed .patchinfo file."""

    @dataclass(frozen=True)
    class Entry:
        """A single path/checksum pair from a .patchinfo file."""

        # Path of the file the entry refers to. Stored as a string because
        # that is how it is serialized in JSON.
        path: str

        # SHA-256 checksum (hex) of the file at `path`.
        checksum: str

    # Schema version of the patchinfo file format.
    schema_version: int

    # SHA-256 checksum (hex) of the .patch file.
    patch_checksum: str

    # The file the patch applies to, paired with its post-patch checksum.
    # JSON stores this under "appliesTo" as an array, but in practice we only
    # ever produce and accept a single entry.
    applies_to: Entry

    # The plaster file that produced this patchinfo (`.yaml`).
    plaster: Entry

    @staticmethod
    def from_json(content: str) -> Patchinfo | None:
        """Parse the JSON content of a .patchinfo file.

        Returns None if the content is not valid JSON, if any required
        path/checksum pair is missing, if any field has the wrong type, or
        if "appliesTo" does not contain exactly one entry.
        """
        try:
            data = json.loads(content)
        except json.JSONDecodeError:
            return None
        if not isinstance(data, dict):
            return None

        schema_version = data.get('schemaVersion')
        if not isinstance(schema_version, int):
            return None
        patch_checksum = data.get('patchChecksum')
        if not isinstance(patch_checksum, str):
            return None

        applies_to_raw = data.get('appliesTo')
        if not isinstance(applies_to_raw, list) or len(applies_to_raw) != 1:
            return None
        entry = applies_to_raw[0]
        if not isinstance(entry, dict):
            return None
        applies_path = entry.get('path')
        applies_checksum = entry.get('checksum')
        if not isinstance(applies_path, str) or not isinstance(
            applies_checksum, str
        ):
            return None

        plaster_raw = data.get('plaster')
        if not isinstance(plaster_raw, dict):
            return None
        plaster_path = plaster_raw.get('path')
        plaster_checksum = plaster_raw.get('checksum')
        if not isinstance(plaster_path, str) or not isinstance(
            plaster_checksum, str
        ):
            return None

        return Patchinfo(
            schema_version=schema_version,
            patch_checksum=patch_checksum,
            applies_to=Patchinfo.Entry(
                path=applies_path, checksum=applies_checksum
            ),
            plaster=Patchinfo.Entry(
                path=plaster_path, checksum=plaster_checksum
            ),
        )

    def to_json(self) -> str:
        """Serialize this Patchinfo to the .patchinfo JSON representation."""
        return json.dumps(
            {
                'schemaVersion': self.schema_version,
                'patchChecksum': self.patch_checksum,
                'appliesTo': [
                    {
                        'path': self.applies_to.path,
                        'checksum': self.applies_to.checksum,
                    }
                ],
                'plaster': {
                    'path': self.plaster.path,
                    'checksum': self.plaster.checksum,
                },
            }
        )


@dataclass
class PatchinfoBuilder:
    """Builds a .patchinfo file's contents for a given plaster.

    A builder for the patchfile metadata, known as .patchinfo, which is used
    by our machinery when applying patches to determine if a file needs to be
    updated or not.

    patchinfo files are not committted to the repository. These files have the
    same name as the patch file, but with a .patchinfo extension. They usually
    look like this:
    {
      "schemaVersion": 1,
      "patchChecksum": "78cb50920870416befe307fa4272bb6076e5000ba25dfbcac2cf00",
      "appliesTo": [
        {
          "path": "browser/autocomplete_classifier_factory.cc",
          "checksum": "da89e921d83a9708e2f7490ba72c5c2cd05d22541d8e266611bcd34"
        }
      ]
    }

    This builder extends the contents of patchinfo files to include the
    details of the plaster file, including path and checksum, under the
    "plaster" key.
    {
      "schemaVersion": 1,
      "patchChecksum": "78cb50920870416befe307fa4272bb6076e5000ba25dfbcac2cf00",
      "appliesTo": [
        {
          "path": "browser/autocomplete_classifier_factory.cc",
          "checksum": "da89e921d83a9708e2f7490ba72c5c2cd05d22541d8e266611bcd345"
        }
      ],
      "plaster": {
        "path": "rewrite/browser/autocomplete_classifier_factory.cc.yaml",
        "checksum": "a11a8eed2bec0083f7c9be762fced0f6db372a47d40c20b93037db0473"
      }
    }

    It produces a patchinfo file and, with its hash data, decides whether
    changes need to be persisted to the source, patch, and patchinfo files.
    These three files are supposed to be changed only when the resulting new
    content is different from what is in disk.

    The new additions to .patchinfo are not known yet to `apply_patches`, but
    this may change in the future.
    """

    # Path to the plaster file, relative to the brave-core root.
    plaster_file: Path

    # Contents of the plaster file as a string (read during initialization).
    plaster_contents: str = field(init=False)

    # SHA-256 checksum of the plaster file contents.
    plaster_checksum: str | None = field(init=False)

    # The repository the plaster patches, and the source and patch paths
    # within it.
    target: PlasterTarget = field(init=False)

    # The path to the source file that the plaster file applies to, relative
    # to the repository holding it. This field is kept separate to allow the
    # use in git commands to the repository.
    source: PurePath = field(init=False)

    # PathChecksumPair object representing the target source file.
    source_with_checksum: PathChecksumPair = field(init=False)

    # PathChecksumPair object representing the patch file.
    patch: PathChecksumPair = field(init=False)

    # PathChecksumPair object representing the patchinfo metadata file.
    patchinfo: PathChecksumPair = field(init=False)

    def __post_init__(self):
        """Initializes the PatchinfoBuilder data with checksums and paths."""
        self.plaster_contents = self.plaster_file.read_bytes().decode('utf-8')
        self.plaster_checksum = hashlib.sha256(
            self.plaster_contents.encode()
        ).hexdigest()

        # The plaster path says which repository it patches and where its
        # source and patch sit within it.
        self.target = PlasterTarget.resolve(self.plaster_file)
        self.source = self.target.source
        self.source_with_checksum = PathChecksumPair(self.target.source_path)
        self.patch = PathChecksumPair(self.target.patch)
        self.patchinfo = PathChecksumPair(self.target.patchinfo)

        # This is set relative, so it gets validated to be under the
        # brave-core root.
        self.plaster_file = self.plaster_file.relative_to(repository.brave.root)

    def save_source_if_changed(
        self, content: str, dry_run: bool = False
    ) -> bool:
        """Save new content to the source file only if its checksum has changed.

        Args:
            content:
              The new content to write to the source file.
            dry_run:
              Indicates whether the actual write should not be performed.
        """
        return self.source_with_checksum.save_if_changed(
            new_content=content, dry_run=dry_run
        )

    def save_patch_if_changed(self, dry_run: bool = False) -> bool:
        """Save the generated git diff to the patch file only if it has changed.

        Args:
            dry_run:
              Indicates whether the actual write should not be performed.
        """
        # The hunk-header function context (the text git appends after
        # `@@ ... @@`) is computed by the userdiff driver git selects for the
        # source. That selection depends on the ambient environment (a
        # per-user/global `core.attributesFile`, the system gitattributes, and
        # git version built-ins), so the same source can yield different patch
        # bytes on different machines even though the change is identical. This
        # git diff peculiarity was causing `.mm` files to produce different
        # patch files depending in which platform plaster was being run.
        #
        # We pin the attibutes when creating a diff (`plaster_gitattributes`),
        # and ignore the system gitattributes (`GIT_ATTR_NOSYSTEM`), so the
        # output is deterministic across platforms and git versions.
        #
        # We also pin the diff algorithm, since a user's `.gitconfig` may
        # select a different one (e.g. `histogram`) than git's own default,
        # which would produce different hunks for the same change and fail
        # presubmit in CI.
        #
        # `GIT_CONFIG_GLOBAL` is repointed at an empty file instead of
        # `~/.gitconfig`, and `GIT_CONFIG_NOSYSTEM` drops `/etc/gitconfig`. This
        # is done to prevent certain user tools from mangling the diff.
        #
        # No `--ignore-space-at-eol`: it hides newline-at-EOF changes, so
        # appending to a source lacking a trailing newline yields a patch that
        # glues the addition onto the last line when applied.
        content = self.target.repository.run_git(
            '-c',
            f'core.attributesFile={PLASTER_GITATTRIBUTES_PATH}',
            '-c',
            'diff.algorithm=histogram',
            'diff',
            '--no-ext-diff',
            '--src-prefix=a/',
            '--dst-prefix=b/',
            '--default-prefix',
            '--full-index',
            self.source,
            no_trim=True,
            env={
                **os.environ,
                'GIT_ATTR_NOSYSTEM': '1',
                'GIT_CONFIG_GLOBAL': '/dev/null',
                'GIT_CONFIG_NOSYSTEM': '1',
            },
        )
        return self.patch.save_if_changed(new_content=content, dry_run=dry_run)

    def save_patchinfo_if_changed(self):
        """Save the patchinfo metadata JSON only if it has changed."""
        content = Patchinfo(
            schema_version=1,
            patch_checksum=self.patch.checksum,
            applies_to=Patchinfo.Entry(
                path=str(self.source),
                checksum=self.source_with_checksum.checksum,
            ),
            plaster=Patchinfo.Entry(
                path=str(self.plaster_file),
                checksum=self.plaster_checksum,
            ),
        ).to_json()
        self.patchinfo.save_if_changed(content)


@dataclass(frozen=True)
class BlankForParseOptions:
    """File level blank-related flags used by ast parsers.

    This type merely bundles these values together.
    """

    # Blanks class-head export macros and preprocessor conditionals.
    macros: bool = False

    # Blanks a macro/identifier directly adjacent to a string literal.
    string_adjacent_macros: bool = False

    # Blanks the Views METADATA_HEADER/BEGIN_METADATA/END_METADATA macros.
    metadata_header_macros: bool = False

    def __bool__(self) -> bool:
        """True if any pass is enabled, i.e. parsing needs preparation at all."""
        return (
            self.macros
            or self.string_adjacent_macros
            or self.metadata_header_macros
        )


class Rewriter(abc.ABC):
    """A single transformation applied to a plaster's target file.

    Each rewriter knows how to parse and validate them from its YAML body via
    `parse`.
    """

    # Static, per-subclass metadata. Declared `ClassVar` so they are shared by
    # the class (never per-instance); each concrete rewriter overrides them
    # with `Final` constants (see `AllRegexRewriter`).

    # The `<name>:` key that selects this rewriter in a `substitutions:` entry.
    NAME: ClassVar[str] = ''

    # A rewriter-specific override for the default value of `count:`.
    DEFAULT_COUNT: ClassVar[int | None] = None

    # One-line summary shown in the `Rewriters` help index.
    SUMMARY: ClassVar[str] = ''

    # Full Markdown help shown by `plaster --help <NAME>`. Falls back to the
    # docstring.
    HELP: ClassVar[str] = ''

    @abc.abstractmethod
    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        """Transform `contents`, returning (new_contents, validation_errors).

        `count` is the entry's `count:` (default 1, `0` meaning "one or more").
        Each rewriter decides how it applies. For a single-site rewriter it is
        the expected number of matches. A composed rewriter may instead give
        each of its operations its own expectation. `errors` is the list of
        human-readable count/validation failures (empty when the entry applied
        as expected). `blank_for_parse` bundles the file-wide
        `blank_macros_for_ast_parsing` / `blank_string_adjacent_macros_for_ast_parsing`
        / `blank_metadata_header_macros` flags used by AST rewriters.
        """

    @classmethod
    @abc.abstractmethod
    def parse(cls, body: object, *, description: str) -> Rewriter:
        """Build a rewriter from its YAML body, validating its fields."""

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        """Reject an unsupported `count:` for this rewriter."""

    @classmethod
    def help_text(cls) -> str:
        """The full, user-facing help for this rewriter as dedented Markdown."""
        return textwrap.dedent(cls.HELP or cls.__doc__ or '').strip('\n')

    @classmethod
    def namespace(cls) -> str:
        """The namespace this rewriter belongs to.

        A rewriter bound to one kind of source names that namespace (the
        `<ns>.` prefix of its op id), and may only be used on a target
        `RewriterNamespace` claims for it. The default is the global
        namespace, `all`.
        """
        return _GLOBAL_NAMESPACE


# The file-wide plaster keys allowed at the top level of a YAML plaster.
_TOP_LEVEL_KEYS: Final = frozenset(
    {
        'substitutions',
        'blank_macros_for_ast_parsing',
        'blank_string_adjacent_macros_for_ast_parsing',
        'blank_metadata_header_macros',
    }
)


@dataclass(frozen=True)
class RewriterNamespace:
    """A rewriter namespace, which ties it to particular sources and a grammar.

    The `<namespace>.` prefix an op id carries in `rewriters.pyl`, the target
    sources that prefix may be used on, and the grammar `ast-grep` parses those
    sources with are tied together.

    A rewriter belongs to the namespace named by its op id, and a particular
    plaster matches a namespace based on its extension. Based on that a
    substitution can resolve which rewriter to use.

    `all` (`_GLOBAL_NAMESPACE`) is the global namespace, and therefore it
    doesn't provide any information about grammar or extensions.
    """

    # The op-id prefix (e.g. `cxx` in `cxx.make_virtual`), and the name this
    # namespace is known by everywhere else.
    name: str

    # The grammar `ast-grep` should use for rewriters in this namespace, or
    # None when there is none to use.
    ast_grep_language: str | None

    # The extensions matched with this namespace. (e.g. `.cc`, `.cpp`, `.h`,
    # etc. for `cxx`).
    suffixes: frozenset[str]


# The global namespace, available to all plaster extensions.
_GLOBAL_NAMESPACE: Final = 'all'

# The namespace for `gn` files.
_GN_NAMESPACE: Final = 'gn'

# Every namespace plaster knows. The single place to register a language.
_NAMESPACES: Final = (
    RewriterNamespace(
        name=_GLOBAL_NAMESPACE, ast_grep_language=None, suffixes=frozenset()
    ),
    RewriterNamespace(
        name=_GN_NAMESPACE,
        ast_grep_language='gn',
        suffixes=frozenset({'.gn', '.gni'}),
    ),
    RewriterNamespace(
        name='cxx',
        ast_grep_language='cpp',
        suffixes=frozenset(
            {'.h', '.hpp', '.hxx', '.h++', '.cc', '.cpp', '.cxx', '.c++', '.mm'}
        ),
    ),
    # We include JSON5 with js because `ast-grep` has no tree-sitter for it, but
    # the JS one works just fine.
    RewriterNamespace(
        name='js', ast_grep_language='js', suffixes=frozenset({'.js', '.json5'})
    ),
    # TypeScript gets its own namespace rather than riding on `js`: the JS
    # grammar chokes on the type syntax WebUI sources are full of (`declare
    # global`, type annotations, `as` casts), which would leave a matcher
    # searching a partially-parsed tree.
    RewriterNamespace(
        name='ts', ast_grep_language='ts', suffixes=frozenset({'.ts'})
    ),
    RewriterNamespace(
        name='py', ast_grep_language='python', suffixes=frozenset({'.py'})
    ),
)

_NAMESPACE_BY_NAME: Final = MappingProxyType(
    {namespace.name: namespace for namespace in _NAMESPACES}
)

_NAMESPACE_BY_SUFFIX: Final = MappingProxyType(
    {
        suffix: namespace
        for namespace in _NAMESPACES
        for suffix in namespace.suffixes
    }
)


def _namespace_of_source(plaster_path: Path) -> str | None:
    """The namespace for a given plaster file extension, or None.

    Never returns `all`: that namespace claims no suffixes.
    """
    source_name = plaster_path.with_suffix('').name
    # `pathlib` treats a dotfile name with a single dot (e.g. `.gn`) as having
    # no suffix, but we want to have those files picked up too as part of the
    # namespace resolution.
    if source_name.startswith('.') and source_name.count('.') == 1:
        suffix = source_name
    else:
        suffix = Path(source_name).suffix
    namespace = _NAMESPACE_BY_SUFFIX.get(suffix)
    return namespace.name if namespace else None


def _is_cxx_source(plaster_path: Path) -> bool:
    """Indicates if a plaster file extension corresponds to a C++ source."""
    return _namespace_of_source(plaster_path) == 'cxx'


@dataclass(frozen=True)
class PlasterSpec:
    """A parsed plaster file: its substitutions plus its file-wide options."""

    # The `substitutions:` entries, in order.
    substitutions: list[Substitution]

    # Used to indicate that preprocessor #if/#endif and other macros should be
    # blanked before AST parsing. C++-only.
    blank_macros_for_ast_parsing: bool = False

    # Used to indicate that preprocessor macros adjacent to string literals
    # should be blanked before AST parsing. C++-only.
    blank_string_adjacent_macros_for_ast_parsing: bool = False

    # Used to indicate that the Views METADATA_HEADER/BEGIN_METADATA/
    # END_METADATA macros should be blanked before AST parsing. C++-only.
    blank_metadata_header_macros: bool = False


@dataclass(frozen=True)
class Substitution:
    """One `substitutions:` entry: a shared envelope composing a `Rewriter`.

    The envelope carries `description` and `expected_count` and owns the YAML
    dispatch in `from_yaml`, which picks the `Rewriter` per item and hands it
    its body to parse. `apply` simply delegates to the composed rewriter.
    """

    # Human-readable label, used as a prefix in error messages.
    description: str

    # Expected number of changes; `0` means "one or more matches".
    expected_count: int

    # The rewriter this entry composes; `apply` delegates to it.
    rewriter: Rewriter

    def apply(
        self,
        contents: str,
        *,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        """Apply the composed rewriter, returning (new_contents, errors)."""
        return self.rewriter.apply(
            contents,
            count=self.expected_count,
            description=self.description,
            blank_for_parse=blank_for_parse,
        )

    class _NoDupSafeLoader(yaml.SafeLoader):
        """`yaml.SafeLoader` that rejects duplicate mapping keys.

        `yaml.safe_load` silently keeps the last value for a duplicate
        key — which would let a typo'd substitution field shadow the
        real one and apply the wrong patch. We surface those cases as
        a `ValueError` instead.
        """

        @staticmethod
        def _construct_mapping_strict(
            loader: yaml.SafeLoader, node: yaml.MappingNode
        ) -> dict:
            """Construct a dict from `node`, raising on duplicate keys."""
            loader.flatten_mapping(node)
            seen: set = set()
            duplicates: list = []
            for key_node, _ in node.value:
                key = loader.construct_object(key_node, deep=True)
                if key in seen:
                    duplicates.append(key)
                else:
                    seen.add(key)
            if duplicates:
                raise ValueError(
                    'Duplicate key(s) in YAML mapping: '
                    + ', '.join(repr(k) for k in duplicates)
                )
            return loader.construct_mapping(node, deep=True)

        # Install the strict constructor.
        yaml_constructors = yaml.SafeLoader.yaml_constructors | {
            'tag:yaml.org,2002:map': _construct_mapping_strict,
        }

    @staticmethod
    def from_yaml(contents: str, *, namespace: str | None) -> PlasterSpec:
        """Parse a YAML plaster file into a `PlasterSpec`.

        YAML plasters use a top-level `substitutions:` list, plus file-level
        values.

        `namespace` is the namespace for this plaster file and is what a
        `substitutions:` key resolves against, with no collisions when the same
        key names a rewriter in more than one namespace. When `None` is
        provided, only the global namespace is supported.
        """
        data = yaml.load(contents, Loader=Substitution._NoDupSafeLoader)
        if data is None:
            data = {}
        if not isinstance(data, dict):
            raise ValueError('Plaster YAML must be a mapping at the top level')
        unknown = sorted(set(data) - _TOP_LEVEL_KEYS)
        if unknown:
            raise ValueError(
                'Unrecognised top-level plaster key(s): '
                + ', '.join(repr(k) for k in unknown)
                + '; allowed: '
                + ', '.join(sorted(_TOP_LEVEL_KEYS))
            )
        blank_macros = data.get('blank_macros_for_ast_parsing', False)
        if not isinstance(blank_macros, bool):
            raise ValueError('`blank_macros_for_ast_parsing` must be a boolean')
        blank_string_adjacent_macros = data.get(
            'blank_string_adjacent_macros_for_ast_parsing', False
        )
        if not isinstance(blank_string_adjacent_macros, bool):
            raise ValueError(
                '`blank_string_adjacent_macros_for_ast_parsing` must be a '
                'boolean'
            )
        blank_metadata_header_macros = data.get(
            'blank_metadata_header_macros', False
        )
        if not isinstance(blank_metadata_header_macros, bool):
            raise ValueError('`blank_metadata_header_macros` must be a boolean')
        raw = data.get('substitutions')
        if raw is None:
            raise ValueError(
                'Plaster YAML is missing required `substitutions:` key'
            )
        if not isinstance(raw, list):
            raise ValueError('YAML `substitutions` must be a list')
        if not raw:
            raise ValueError(
                'Plaster YAML `substitutions:` must contain at least one entry'
            )
        return PlasterSpec(
            substitutions=[
                Substitution._from_item(entry, namespace=namespace)
                for entry in raw
            ],
            blank_macros_for_ast_parsing=blank_macros,
            blank_string_adjacent_macros_for_ast_parsing=(
                blank_string_adjacent_macros
            ),
            blank_metadata_header_macros=blank_metadata_header_macros,
        )

    @staticmethod
    def _from_item(data: object, *, namespace: str | None) -> Substitution:
        """Validate one `substitutions:` entry and build its rewriter.

        An entry names a rewriter by carrying one of `_REWRITERS` as a key,
        alongside the item-level `description` and optional `count`. That name
        is resolved against `namespace`, the target's namespace.

        Raises:
            ValueError: on a malformed entry (missing/typo'd keys; a missing,
                unknown, or wrong-namespace rewriter; or invalid
                rewriter-specific fields).
        """
        if not isinstance(data, dict):
            raise ValueError(
                f'substitution entry must be a mapping, got '
                f'{type(data).__name__}'
            )
        keys = set(data)

        description = data.get('description')
        if not isinstance(description, str):
            raise ValueError('No description specified for substitution entry')

        rewriter_keys = sorted(keys & _REWRITERS.names)
        if len(rewriter_keys) > 1:
            raise ValueError(
                f'Only one rewriter allowed per entry, got '
                f'{", ".join(rewriter_keys)} (in "{description}")'
            )

        if rewriter_keys:
            name = rewriter_keys[0]
            unknown = sorted(keys - {'description', 'count', name})
            if unknown:
                raise ValueError(
                    f'Unrecognised key(s) for the "{name}" '
                    f'rewriter: '
                    f'{", ".join(repr(k) for k in unknown)} '
                    f'(in "{description}")'
                )
            cls = _REWRITERS.resolve(name, namespace)
            if cls is None:
                available = ', '.join(sorted(_REWRITERS.candidates(name)))
                raise ValueError(
                    f'the `{name}` rewriter is not available for this '
                    f'source, which is not in any namespace it serves '
                    f'({available}) (in "{description}")'
                )
            # The chosen rewriter decides what an omitted `count:` means, and
            # may reject a count it does not support.
            expected_count = Substitution._parse_count(
                data, description, cls.DEFAULT_COUNT
            )
            cls.validate_count(expected_count, description)
            rewriter = cls.parse(data[name], description=description)
            return Substitution(
                description=description,
                expected_count=expected_count,
                rewriter=rewriter,
            )

        # Every entry must name a rewriter. Surface the most helpful error we
        # can: a mapping-valued stray key is almost certainly an attempt to use
        # a rewriter that is not registered -- point the user at the ones that
        # are; anything else is an unrecognised key.
        unknown = sorted(keys - {'description', 'count'})
        bad_rewriters = [k for k in unknown if isinstance(data[k], dict)]
        if bad_rewriters:
            available = ', '.join(sorted(_REWRITERS.names)) or '(none)'
            raise ValueError(
                f'Unknown rewriter(s): '
                f'{", ".join(repr(k) for k in bad_rewriters)}; available '
                f'rewriters: {available} (in "{description}")'
            )
        if unknown:
            raise ValueError(
                'Unrecognised substitution key(s): '
                f'{", ".join(repr(k) for k in unknown)}'
            )
        raise ValueError(
            f'No rewriter specified (in "{description}"); expected one of: '
            f'{", ".join(sorted(_REWRITERS.names)) or "(none)"}'
        )

    @staticmethod
    def _parse_count(
        data: dict[str, object], description: str, default: int | None = None
    ) -> int:
        expected_count = data.get('count', 1 if default is None else default)
        # bool is a subclass of int; reject it explicitly.
        if not isinstance(expected_count, int) or isinstance(
            expected_count, bool
        ):
            raise ValueError(f'count must be an integer (in "{description}")')
        return expected_count


@dataclass(frozen=True)
class MatchExpectation:
    """How many matches an operation must make to count as correctly applied.

    A closed range `[minimum, maximum]`; `maximum is None` means unbounded. The
    canonical forms cover every case plaster needs:

    - `exactly(n)`   — precisely `n` matches (the default, `exactly(1)`).
    - `at_least_one` — one or more (the `count: 0` form).
    - `optional`     — any number including zero; never fails on its own. Use
      for an operation that may legitimately find nothing, leaving a
      cross-operation rule (e.g. "at least one of these") to a rewriter's own
      validation.
    """

    minimum: int
    maximum: int | None

    @classmethod
    def exactly(cls, n: int) -> MatchExpectation:
        return cls(n, n)

    @classmethod
    def at_least_one(cls) -> MatchExpectation:
        return cls(1, None)

    @classmethod
    def optional(cls) -> MatchExpectation:
        return cls(0, None)

    @classmethod
    def from_count(cls, count: int) -> MatchExpectation:
        """Map an entry's `count:` to an expectation (`0` -> one-or-more)."""
        return cls.at_least_one() if count == 0 else cls.exactly(count)

    def accepts(self, matches: int) -> bool:
        """True if `matches` satisfies this expectation."""
        return matches >= self.minimum and (
            self.maximum is None or matches <= self.maximum
        )

    def error_for(self, matches: int) -> str | None:
        """A failure message if `matches` is unacceptable, else None.

        The `exactly`/`at_least_one` wordings match plaster's historical count
        errors so existing diagnostics are unchanged.
        """
        if self.accepts(matches):
            return None
        if self.minimum == 1 and self.maximum is None:
            return 'Expected at least one match but found none'
        if self.minimum == self.maximum:
            return f'Unexpected number of matches ({matches} vs {self.minimum})'
        upper = 'any' if self.maximum is None else self.maximum
        return (
            f'Unexpected number of matches ({matches} vs '
            f'{self.minimum}..{upper})'
        )


def _is_valid_re_flag_name(flag: str) -> bool:
    """True if `flag` names a real `re` module flag (e.g. `DOTALL`)."""
    return flag.isupper() and hasattr(re, flag)


def _parse_re_flags(flags_raw: object, description: str) -> int:
    """Combine `re_flags` flag names (e.g. `['DOTALL']`) into one `re` mask."""
    if not isinstance(flags_raw, list):
        raise ValueError(
            f're_flags must be a list of strings (in "{description}")'
        )
    re_flags = 0
    for flag in flags_raw:
        if not isinstance(flag, str):
            raise ValueError(
                f're_flags entries must be strings (in "{description}")'
            )
        if not _is_valid_re_flag_name(flag):
            raise ValueError(f'Invalid re flag specified: {flag}')
        re_flags |= getattr(re, flag)
    return re_flags


class AllRegexRewriter(Rewriter):
    """A regex substitution applied with `re.subn` (the native rewriter)."""

    NAME: Final = 'regex'
    SUMMARY: Final = 'A Python `re.subn` substitution (the default rewriter).'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Applies a Python `re.subn` substitution to the target source. This is
        the default rewriter, and the most flexible one.

        Fields (nested under the `regex:` key):

        - `pattern` — a literal string to match; it is regex-escaped for you.
          Mutually exclusive with `re_pattern`.
        - `re_pattern` — a regular expression to match. Mutually exclusive with
          `pattern`.
        - `replace` — the replacement string. Backreferences such as `\1` refer
          to capture groups in the pattern.
        - `re_flags` — a list of Python `re` flag names, e.g. `[DOTALL]`.

        The item-level `count` field asserts how many matches are expected
        (default 1; 0 means "one or more").

        Example:

        ```yaml
        substitutions:
          - description: Zero the split-view inset.
            regex:
              re_pattern: 'kSplitViewContentInset = 8;'
              replace: 'kSplitViewContentInset = 0;'
        ```
    """

    # The pattern/replacement fields, nested under the `regex:` op key.
    _FIELD_KEYS = frozenset(('pattern', 're_pattern', 'replace', 're_flags'))

    def __init__(self, *, re_pattern: str, replace: str, re_flags: int = 0):
        self._re_pattern = re_pattern
        self._replace = replace
        self._re_flags = re_flags

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del description  # Only the count matters for the regex diagnostic.
        del blank_for_parse  # Text substitution never parses; nothing to relax.
        # `count=0` here means "replace every match"; how many were expected is
        # validated afterwards against the entry's `count:`.
        content, matches = re.subn(
            self._re_pattern,
            self._replace,
            contents,
            flags=self._re_flags,
            count=0,
        )
        error = MatchExpectation.from_count(count).error_for(matches)
        return content, [error] if error else []

    @classmethod
    def parse(cls, body: object, *, description: str) -> AllRegexRewriter:
        """Build from a `regex:` body (a mapping of the regex fields)."""
        if not isinstance(body, dict):
            raise ValueError(f'"regex" must be a mapping (in "{description}")')
        unknown = sorted(set(body) - cls._FIELD_KEYS)
        if unknown:
            raise ValueError(
                f'Unrecognised regex field(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )

        pattern = body.get('pattern')
        re_pattern = body.get('re_pattern')
        if pattern is not None and re_pattern is not None:
            raise ValueError(
                f'Please specify either pattern or re_pattern, not both '
                f'(in "{description}")'
            )
        if pattern is None and re_pattern is None:
            raise ValueError(f'No pattern specified (in "{description}")')
        if pattern is not None:
            if not isinstance(pattern, str):
                raise ValueError(
                    f'pattern must be a string (in "{description}")'
                )
            re_pattern = re.escape(pattern)
        elif not isinstance(re_pattern, str):
            raise ValueError(
                f're_pattern must be a string (in "{description}")'
            )

        replace = body.get('replace')
        if not isinstance(replace, str):
            raise ValueError(f'No replace value specified (in "{description}")')

        return cls(
            re_pattern=re_pattern,
            replace=replace,
            re_flags=_parse_re_flags(body.get('re_flags', []), description),
        )


@dataclass(frozen=True)
class Operation:
    """One planned ast-grep op invocation: the whole contract to the engine.

    `op_id` names an `ast.rewriter` in `rewriters.pyl`; `inputs` binds each of
    that op's declared `inputs` to a concrete string. Everything else the engine
    needs -- which matcher to run, which adjacent tokens to consume, the
    replacement template -- lives in the op spec, so a frontend `Rewriter`
    composes purely by emitting `Operation`s (one, several of the same op, or a
    mix of different ops) and never touches engine internals.

    `expectation` is how many matches this operation must make to be considered
    correctly applied; it is validation metadata that `AstRewriter.run` ignores
    (the engine just reports how many matches it made) and the composing
    `Rewriter` checks. A composed rewriter sets a per-operation expectation --
    e.g. `add_friend` expects each friend inserted exactly once regardless of
    how many friends there are -- rather than folding everything into one total.
    """

    # The `rewriters.pyl` rewriter op id this invokes (e.g. `cxx.make_virtual`).
    op_id: str

    # Values bound to the op's declared `inputs`, injected into its templates.
    inputs: dict[str, str]

    # How many matches this operation must make (default: exactly one).
    expectation: MatchExpectation = MatchExpectation.exactly(1)


class _AstGrepRewriter(Rewriter):
    """Base for rewriters backed by an ast-grep op declared in `rewriters.pyl`.

    A concrete subclass sets the usual `NAME`/`SUMMARY`/`HELP` metadata plus the
    `OP_ID` it resolves to. `apply` runs whatever `operations` returns against
    the engine, so a subclass expresses itself entirely by *composing*
    operations rather than by driving the engine.

    The default `operations`/`parse` cover the common 1:1 case: the YAML body is
    a flat mapping of exactly the op's declared `inputs` (read from the spec,
    the single source of truth), producing a single operation whose expectation
    is the entry's `count:`. Subclasses that take a richer body (e.g. a list-
    valued field expanding to several operations) override `parse` and
    `operations`, and may override `validate_outcomes` to add cross-operation
    rules (e.g. "at least one of these optional operations must apply").
    """

    # The `rewriters.pyl` op id this resolves to (e.g. `cxx.make_virtual`).
    OP_ID: ClassVar[str] = ''

    def __init__(self, inputs: dict[str, str] | None = None):
        # The flat default binds these to the op's single operation; composing
        # subclasses hold their own parsed shape and leave this empty.
        self._inputs = inputs if inputs is not None else {}

    @classmethod
    def namespace(cls) -> str:
        """The `<ns>.` prefix of the op (e.g. `cxx` for `cxx.make_virtual`).

        Read off `OP_ID` rather than declared separately, so a rewriter can
        never claim a namespace its ops do not belong to.
        """
        return cls.OP_ID.split('.', 1)[0]

    def operations(self, count: int) -> list[Operation]:
        """The ordered ast-grep operations this rewriter expands to.

        `count` is the entry's `count:`; the default single operation adopts it
        as its expectation, so a flat rewriter keeps plaster's original count
        semantics. Composed rewriters typically ignore it in favour of a
        per-operation expectation.
        """
        return [
            Operation(
                self.OP_ID, self._inputs, MatchExpectation.from_count(count)
            )
        ]

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        outcomes = [(op, engine.run(op)) for op in self.operations(count)]
        return engine.content, self.validate_outcomes(outcomes, description)

    def validate_outcomes(
        self, outcomes: list[tuple[Operation, int]], description: str
    ) -> list[str]:
        """Errors for `(operation, matches)` outcomes; empty when all applied.

        The default checks each operation against its own `expectation`.
        Override to add cross-operation rules -- an override typically calls
        `super().validate_outcomes(...)` first, then appends group checks.
        """
        del description  # Historical count diagnostics do not name the entry.
        errors = []
        for op, matches in outcomes:
            error = op.expectation.error_for(matches)
            if error:
                errors.append(error)
        return errors

    @classmethod
    def declared_inputs(cls) -> frozenset[str]:
        """The op's declared `inputs`, read from the `rewriters.pyl` spec."""
        return frozenset(RewritersEval.load().rewriter(cls.OP_ID)['inputs'])

    @classmethod
    def parse(cls, body: object, *, description: str) -> _AstGrepRewriter:
        """Validate a `<NAME>:` body of string args and build the rewriter."""
        keys = cls.declared_inputs()
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        unknown = sorted(set(body) - keys)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(keys - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(keys):
            if not isinstance(body[key], str):
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a string (in "{description}")'
                )
        return cls({key: body[key] for key in keys})


class CxxMakeVirtualRewriter(_AstGrepRewriter):
    """Make a C++ method declaration `virtual`, via the ast-grep rewriters."""

    NAME: Final = 'make_virtual'
    OP_ID: Final = 'cxx.make_virtual'
    SUMMARY: Final = 'Prepend `virtual ` to a class method declaration.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Adds `virtual ` to a C++ method declaration. A leading attribute like
        `[[nodiscard]]` is kept first, so `virtual` lands after it
        (`[[nodiscard]] virtual T Foo()`), as the grammar requires.

        Fields:

        - `class_name` — the class declaring the method.
        - `method_name` — the method's name. Quote a destructor
          (`'~Foo'`), since a leading `~` is YAML null.

        Static declarations can't be virtual, and are never changed. Each
        other overload sharing the name is one change, so an overloaded method
        needs a matching `count`.

        Example:

        ```yaml
        substitutions:
          - description: Make the destructor virtual for subclassing.
            make_virtual:
              class_name: DraggingTabsSession
              method_name: '~DraggingTabsSession'
        ```
    """


class CxxAddFriendRewriter(_AstGrepRewriter):
    """Add one or more `friend` declarations to a C++ class's private section,
    via the ast-grep rewriters."""

    NAME: Final = 'add_friend'
    OP_ID: Final = 'cxx.add_friend'
    SUMMARY: Final = 'Add `friend` declaration(s) to a class private section.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Inserts one or more `friend` declarations as the first lines of a
        class's private section. The class must have a `private:` section.

        Fields:

        - `class_name` — the class to befriend from.
        - `friend_type` — the friend's declaration body, e.g. `class BraveFoo`
          becomes `friend class BraveFoo;`. May be a single string, or a list
          of them.

        Example:

        ```yaml
        substitutions:
          - description: Let the Brave subclass reach private members.
            add_friend:
              class_name: MultiContentsView
              friend_type: class BraveMultiContentsView

          - description: Friend the Brave worker and its test.
            add_friend:
              class_name: DataTypeWorker
              friend_type:
                - class BraveDataTypeWorker
                - class BraveDataTypeWorkerTest
        ```
    """

    def __init__(self, *, class_name: str, friend_types: list[str]):
        # This rewriter holds its own parsed shape and builds operations from
        # it, so the base's flat inputs stay empty.
        super().__init__()
        self._class_name = class_name
        self._friend_types = friend_types

    def operations(self, count: int) -> list[Operation]:
        # Each friend targets the class's single private section, so it is
        # expected exactly once -- independent of how many friends are listed,
        # which is why the entry's `count:` is not used here.
        #
        # `add_friend` inserts each friend as the *first* private line, so a
        # later insertion ends up above an earlier one. Emit in reverse so the
        # friends land in the order the user listed them.
        del count
        return [
            Operation(
                self.OP_ID,
                {
                    'class_name': self._class_name,
                    'friend_type': friend_type,
                },
                MatchExpectation.exactly(1),
            )
            for friend_type in reversed(self._friend_types)
        ]

    @classmethod
    def parse(cls, body: object, *, description: str) -> CxxAddFriendRewriter:
        """Validate an `add_friend:` body, accepting a single friend or a list.

        `friend_type` may be a string (one friend) or a non-empty list of
        strings (several); everything else matches the flat-args form.
        """
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        required = {'class_name', 'friend_type'}
        unknown = sorted(set(body) - required)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(required - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        if not isinstance(body['class_name'], str):
            raise ValueError(
                f'{cls.NAME} `class_name` must be a string (in "{description}")'
            )
        return cls(
            class_name=body['class_name'],
            friend_types=cls._parse_friend_types(
                body['friend_type'], description
            ),
        )

    @staticmethod
    def _parse_friend_types(value: object, description: str) -> list[str]:
        """Normalise `friend_type` to a non-empty list of strings."""
        if isinstance(value, str):
            return [value]
        if (
            isinstance(value, list)
            and value
            and all(isinstance(item, str) for item in value)
        ):
            return list(value)
        raise ValueError(
            f'{CxxAddFriendRewriter.NAME} `friend_type` must be a string or a non-empty '
            f'list of strings (in "{description}")'
        )


class CxxDropFinalRewriter(_AstGrepRewriter):
    """Remove the `final` specifier from a C++ class declaration, via the
    ast-grep rewriters, so the class can be subclassed."""

    NAME: Final = 'drop_final'
    OP_ID: Final = 'cxx.drop_final'
    SUMMARY: Final = 'Remove the `final` specifier from a class declaration.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Removes the `final` specifier from a C++ class declaration, so the class
        can be subclassed. Only the class-head `final` is removed; a method's
        trailing `final` is left untouched.

        Fields:

        - `class_name` — the class to drop `final` from.

        Example:

        ```yaml
        substitutions:
          - description: Drop `final` so Brave can subclass.
            drop_final:
              class_name: DraggingTabsSession
        ```
    """


class CxxPreemptFunctionImplRewriter(_AstGrepRewriter):
    """Insert a statement block at the top of a C++ function body, via the
    ast-grep rewriters.
    """

    NAME: Final = 'preempt_function_impl'
    OP_ID: Final = 'cxx.preempt_function_impl'
    SUMMARY: Final = 'Insert a statement block at the top of a function body.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Inserts a statement block as the first thing in a C++ function's body,
        right after the opening brace. Use it to preempt the implementation of
        an upstream function, rather than renaming it to an inner
        `_ChromiumImpl`.

        Fields:

        - `function_name` — the function's name exactly as its definition
          writes it: a qualified `Class::Method` for a member, or the bare name
          for a free function.

        Exactly one of the following selects what to insert:

        - `return_if` — a boolean condition that expands to `if (<condition>)
          return;`, or `if (<condition>) return <return_value>;` when
          `return_value` is also given.
        - `code` — a free-form statement block. Write it flush-left; the whole
          block is indented to the body's first-statement level for you.

        - `return_value` — optional, only valid with `return_if`: the value the
          generated early return yields.

        Each overload sharing the name is one match, so an overloaded method
        needs a matching `count`.

        Examples:

        ```yaml
        substitutions:
          - description: Skip autocomplete when Brave has it disabled.
            preempt_function_impl:
              function_name: OmniboxController::StartAutocomplete
              return_if: '!IsAutocompleteEnabled(client_->GetPrefs())'

          - description: Never expose the feedback buttons; return false early.
            preempt_function_impl:
              function_name: OmniboxResultView::IsFeedbackButtonVisible
              return_if: 'true'
              return_value: 'false'

          - description: Pin Brave-managed actions before the upstream body.
            preempt_function_impl:
              function_name: CustomizeToolbarHandler::PinAction
              code: |-
                if (PinBraveAction(action_id, prefs(), pin)) {
                  return;
                }
        ```

        The last entry turns this upstream definition:

        ```cpp
        void CustomizeToolbarHandler::PinAction(int action_id, bool pin) {
          // ... upstream body ...
        }
        ```

        into (note the flush-left `code` block indented to the body level):

        ```cpp
        void CustomizeToolbarHandler::PinAction(int action_id, bool pin) {
          if (PinBraveAction(action_id, prefs(), pin)) {
            return;
          }
          // ... upstream body ...
        }
        ```
    """

    # The keys that select what to insert; exactly one must be present.
    _MODE_KEYS: Final = frozenset({'code', 'return_if'})

    def __init__(self, *, function_name: str, prologue: str):
        # This rewriter holds its own parsed shape (the resolved prologue text)
        # and builds its operation from it, so the base's flat inputs stay
        # empty.
        super().__init__()
        self._function_name = function_name
        self._prologue = prologue

    def operations(self, count: int) -> list[Operation]:
        # A function body is matched once per overload, so the entry's `count:`
        # carries through unchanged (an overloaded method needs a matching
        # count).
        #
        # The prologue lands as the body's first statement, so indent every
        # non-blank line to the body's first level -- two spaces, which is where
        # an out-of-line `Class::Method` definition always sits (file/namespace
        # scope). Escape backslashes last, since the text is spliced into a
        # `re.sub` replacement where a backslash is special.
        prologue = _indent_yaml(self._prologue).replace('\\', '\\\\')
        return [
            Operation(
                self.OP_ID,
                {
                    'function_name': self._function_name,
                    'prologue': prologue,
                },
                MatchExpectation.from_count(count),
            )
        ]

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> CxxPreemptFunctionImplRewriter:
        """Validate a `preempt_function_impl:` body and resolve what to insert.

        Requires `function_name`, plus exactly one of `code` or `return_if`;
        `return_value` is optional and only valid with `return_if`.
        """
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        allowed = {'function_name', 'return_value'} | cls._MODE_KEYS
        unknown = sorted(set(body) - allowed)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        if (
            not isinstance(body.get('function_name'), str)
            or not body['function_name']
        ):
            raise ValueError(
                f'{cls.NAME} `function_name` must be a non-empty '
                f'string (in "{description}")'
            )
        prologue = cls._resolve_prologue(body, description)
        return cls(function_name=body['function_name'], prologue=prologue)

    @classmethod
    def _resolve_prologue(cls, body: dict, description: str) -> str:
        """Build the text to insert from the `code`/`return_if` fields."""
        modes = sorted(cls._MODE_KEYS & set(body))
        if len(modes) != 1:
            raise ValueError(
                f'{cls.NAME} requires exactly one of `code` or `return_if` '
                f'(in "{description}")'
            )
        mode = modes[0]
        if mode == 'code':
            if 'return_value' in body:
                raise ValueError(
                    f'{cls.NAME} `return_value` is only valid with `return_if` '
                    f'(in "{description}")'
                )
            code = body['code']
            if not isinstance(code, str) or not code:
                raise ValueError(
                    f'{cls.NAME} `code` must be a non-empty string '
                    f'(in "{description}")'
                )
            return code
        condition = body['return_if']
        if not isinstance(condition, str) or not condition:
            raise ValueError(
                f'{cls.NAME} `return_if` must be a non-empty '
                f'string (in "{description}")'
            )
        return_value = body.get('return_value', '')
        if not isinstance(return_value, str):
            raise ValueError(
                f'{cls.NAME} `return_value` must be a string '
                f'(in "{description}")'
            )
        value = f' {return_value}' if return_value else ''
        return f'if ({condition}) return{value};'


class CxxAfterFunctionImplRewriter(_AstGrepRewriter):
    """Wrap a function body in a lambda and run a code block after it.

    The upstream body runs first, then our code. The idea of this rewriter is to
    eliminate the need for certain cases where we either rename a function in
    upstream to an inner `_ChromiumImpl` and call it, or when we subclass a
    function to override it and call the base.

    This rewriter offers a third option: wrap the upstream body in a lambda and
    run a code block after it.
    """

    NAME: Final = 'after_function_impl'
    OP_ID: Final = 'cxx.after_function_impl'
    SUMMARY: Final = (
        'Run a statement block after a function body, wrapped so '
        'it always runs.'
    )
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Wraps a C++ function's whole body in an immediately-invoked `[&]` lambda
        and runs a statement block after it, so that code always runs before the
        function ends. This is an alternative to renaming the function to an
        inner `_ChromiumImpl`, or to subclassing and calling the base, when you
        want to run code after the upstream body.

        The upstream body becomes `[&]() -> T { ... }();`: a lambda capturing
        everything (including `this`) by reference and invoked immediately. `T`
        is the enclosing function's return type, read from the definition, so a
        body that returns `{}` still compiles and a `const T&` return is not
        quietly deduced down to a `T` copy.

        Fields:

        - `function_name` — the function's name exactly as its definition
          writes it: a qualified `Class::Method` for a member, or the bare name
          for a free function.
        - `code` — the statement block to append.
        - `result_var` — optional. For a non-void function, names a variable
          bound to the wrapped body's return value (`T <result_var> = [&]() ->
          T { ... }();`) so the appended `code` can use it. When set, the
          appended `code` owns the function's final `return`.
        - `lambda_return_type` — optional. Used to specify a particular return
          type for the lambda.

        Each overload sharing the name is one match, so an overloaded method
        needs a matching `count`.

        The return type is taken from the definition as upstream spells it,
        including a trailing `-> T`, while for constructors and destructors the
        return type is `void`. `lambda_return_type` is provided to permit users
        to specify a particular return type for the lambda if needed.

        This rewriter is not supported with macros (`NOINLINE bool Foo::Bar()`).
        See `blank_macros_for_ast_parsing` for more details.

        Examples:

        ```yaml
        substitutions:
          - description: Record a metric after the upstream body always runs.
            after_function_impl:
              function_name: DownloadDisplayController::OnButtonPressed
              code: |-
                RecordBraveDownloadInteraction();

          - description: Let Brave adjust the computed value before returning.
            after_function_impl:
              function_name: OmniboxController::ComputeScore
              result_var: score
              code: |-
                return ComputeScore_BraveImpl(score);
        ```

        The second entry turns this upstream definition:

        ```cpp
        int OmniboxController::ComputeScore() {
          // ... upstream body with its own returns ...
        }
        ```

        into (the upstream body is wrapped, not reindented):

        ```cpp
        int OmniboxController::ComputeScore() {
          int score = [&]() -> int {
          // ... upstream body with its own returns ...
          }();
          return ComputeScore_BraveImpl(score);
        }
        ```
    """

    def __init__(
        self,
        *,
        function_name: str,
        result_var: str,
        epilogue: str,
        lambda_return_type: str,
    ):
        super().__init__()
        self._function_name = function_name
        self._result_var = result_var
        self._epilogue = epilogue
        self._lambda_return_type = lambda_return_type

    def operations(self, count: int) -> list[Operation]:
        # Escape backslashes last, since the text is spliced into a `re.sub`
        # replacement where a backslash is special. `result_var` is empty for a
        # void wrap, which the op's `when_set` renders as no declaration at
        # all. The lambda's return type goes in as `return_type`, the name of
        # the capture the op lists in `capture_overrides`: empty leaves the
        # engine to read the function's own type off each match, and the
        # entry's `lambda_return_type` spelling keeps the two apart for the
        # caller, who is stating what the lambda returns, not what the
        # function does.
        epilogue = _indent_yaml(self._epilogue).replace('\\', '\\\\')
        return [
            Operation(
                self.OP_ID,
                {
                    'function_name': self._function_name,
                    'result_var': self._result_var,
                    'epilogue': epilogue,
                    'return_type': self._lambda_return_type,
                },
                MatchExpectation.from_count(count),
            )
        ]

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> CxxAfterFunctionImplRewriter:
        """Validate an `after_function_impl:` body and resolve what to append.

        Requires `function_name` and `code`. `result_var` is optional and, when
        given, binds the wrapped body's value to `auto <result_var>`.
        `lambda_return_type` is optional and, when given, is what the lambda
        returns instead of the type read off the definition.
        """
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        allowed = {'function_name', 'code', 'result_var', 'lambda_return_type'}
        unknown = sorted(set(body) - allowed)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        if (
            not isinstance(body.get('function_name'), str)
            or not body['function_name']
        ):
            raise ValueError(
                f'{cls.NAME} `function_name` must be a non-empty '
                f'string (in "{description}")'
            )
        code = body.get('code')
        if not isinstance(code, str) or not code:
            raise ValueError(
                f'{cls.NAME} `code` must be a non-empty string '
                f'(in "{description}")'
            )
        return cls(
            function_name=body['function_name'],
            result_var=cls._optional_arg(body, 'result_var', description),
            epilogue=code,
            lambda_return_type=cls._optional_arg(
                body, 'lambda_return_type', description
            ),
        )

    @classmethod
    def _optional_arg(cls, body: dict, key: str, description: str) -> str:
        """An optional arg's value, or '' when the entry omits it.

        Empty means "leave it to the engine": no result variable to declare,
        or a return type read off each match instead of stated here.
        """
        if key not in body:
            return ''
        value = body[key]
        if not isinstance(value, str) or not value:
            raise ValueError(
                f'{cls.NAME} `{key}` must be a non-empty '
                f'string (in "{description}")'
            )
        return value


class CxxRenameClassRewriter(_AstGrepRewriter):
    """Rename a C++ class."""

    NAME: Final = 'rename_class'
    OP_ID: Final = 'cxx.rename_class'
    SUMMARY: Final = 'Rename a class and every code token of its name.'
    # For this rewriter we have less of a concerns about `count`.
    DEFAULT_COUNT: Final = 0
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Renames a C++ class everywhere its name appears as a *code token*: the
        class declaration, type positions (`Foo*`, `<Foo>`), the `Foo::`
        qualifier on out-of-line members, and constructor/destructor names.

        Fields:

        - `class_name` — the current class name.
        - `rename` — the name to rename it to (e.g. `Foo_ChromiumImpl`).

        Example:

        ```yaml
        substitutions:
          - description: Rename so the Brave subclass can reuse the name.
            rename_class:
              class_name: TestLauncher
              rename: TestLauncher_ChromiumImpl
        ```
    """


class CxxAddToProtectedRewriter(_AstGrepRewriter):
    """Add a member declaration to a C++ class's `protected:` section"""

    NAME: Final = 'add_to_protected'
    # Two ops share the work (see `operations`); this names the language and a
    # representative op for the base's helpers.
    OP_ID: Final = 'cxx.add_to_protected'
    SUMMARY: Final = (
        'Add code to a class protected section (creating one if needed).'
    )
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Adds code to a C++ class's `protected:` section. It will either use an
        existing `protected:` section or create a new one.

        Fields:

        - `class_name` — the class to add to.
        - `code` — free-form text to insert in the protected section, e.g. a
          declaration like `virtual void OnFoo() = 0;`.

        Example:

        ```yaml
        substitutions:
          - description: Add a protected hook for the Brave subclass to override.
            add_to_protected:
              class_name: TestLauncher_ChromiumImpl
              code: 'virtual const TestResult& OnTestResult(const TestResult& result) = 0;'
        ```
    """

    # This rewriter uses composite operations that look for an existing
    # protected section, or add one before `private:`.
    _ADD_TO_EXISTING: Final = 'cxx.add_to_protected'
    _CREATE_BEFORE_PRIVATE: Final = 'cxx.add_protected_before_private'

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The code is inserted once, into whichever placement applies, so a
        # `count:` other than 1 is meaningless here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} adds the code exactly once and does '
                f'not accept a count other than 1 '
                f'(in "{description}")'
            )

    def __init__(self, *, class_name: str, code: str):
        super().__init__()
        self._class_name = class_name
        self._code = code

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        # The code is inserted exactly once either in an existing protected
        # section or in a new one created just before a private section. Each
        # placement is indented to the anchor's real column (Chromium members
        # sit one space in from their access specifier), so a nested class is
        # indented correctly rather than at the top-level column.
        del count, description
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        source = contents.encode('utf-8')
        class_inputs = {'class_name': self._class_name}

        anchor = engine.first_match(
            Operation(self._ADD_TO_EXISTING, class_inputs)
        )
        if anchor is not None:
            member = len(_leading_indent(source, anchor.start)) + 1
            op = Operation(
                self._ADD_TO_EXISTING,
                {
                    'class_name': self._class_name,
                    'code': _indent_code(self._code, member),
                },
                MatchExpectation.exactly(1),
            )
        else:
            anchor = engine.first_match(
                Operation(self._CREATE_BEFORE_PRIVATE, class_inputs)
            )
            # A missing anchor leaves the run to report the count shortfall.
            indent = _leading_indent(source, anchor.start) if anchor else ''
            op = Operation(
                self._CREATE_BEFORE_PRIVATE,
                {
                    'class_name': self._class_name,
                    'code': _indent_code(self._code, len(indent) + 1),
                    'indent': indent,
                },
                MatchExpectation.exactly(1),
            )
        changes = engine.run(op)
        error = op.expectation.error_for(changes)
        return engine.content, [error] if error else []

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> CxxAddToProtectedRewriter:
        """Validate an `add_to_protected:` body of string args."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        required = {'class_name', 'code'}
        unknown = sorted(set(body) - required)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(required - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(required):
            if not isinstance(body[key], str) or not body[key]:
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        return cls(class_name=body['class_name'], code=body['code'])


class CxxAddToPublicRewriter(_AstGrepRewriter):
    """Append a member declaration to the end of a C++ class's `public:` section"""

    NAME: Final = 'add_to_public'
    # Two ops share the work (see `apply`); this names the language and a
    # representative op for the base's helpers.
    OP_ID: Final = 'cxx.append_to_public_before_section'
    SUMMARY: Final = 'Append code to the end of a class public section.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Appends code to a C++ class's `public:` section, at the end of it.

        Fields:

        - `class_name` — the class to add to.
        - `code` — free-form text to append to the public section, e.g. a
          declaration like `virtual void OnFoo();`.

        Example:

        ```yaml
        substitutions:
          - description: Expose a Brave hook on the public interface.
            add_to_public:
              class_name: TestLauncher_ChromiumImpl
              code: 'virtual const TestResult& OnTestResult(const TestResult& result);'
        ```
    """

    # This rewriter appends either before the section that follows public, or
    # -- when public is the last/only section -- before the class's closing
    # brace.
    _APPEND_BEFORE_SECTION: Final = 'cxx.append_to_public_before_section'
    _APPEND_BEFORE_CLOSE: Final = 'cxx.append_to_public_before_close'

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The code is inserted once, into whichever placement applies, so a
        # `count:` other than 1 is meaningless here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} adds the code exactly once and does '
                f'not accept a count other than 1 '
                f'(in "{description}")'
            )

    def __init__(self, *, class_name: str, code: str):
        super().__init__()
        self._class_name = class_name
        self._code = code

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        # The code is appended exactly once, either just before the section
        # that follows public or, when public is last, before the closing brace.
        # Each placement is indented to the anchor's real column so a nested
        # class is indented correctly rather than at the top-level column.
        del count, description
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        source = contents.encode('utf-8')
        class_inputs = {'class_name': self._class_name}

        anchor = engine.first_match(
            Operation(self._APPEND_BEFORE_SECTION, class_inputs)
        )
        if anchor is not None:
            indent = _leading_indent(source, anchor.start)
            op = Operation(
                self._APPEND_BEFORE_SECTION,
                {
                    'class_name': self._class_name,
                    'code': _indent_code(self._code, len(indent) + 1),
                    'indent': indent,
                },
                MatchExpectation.exactly(1),
            )
        else:
            anchor = engine.first_match(
                Operation(self._APPEND_BEFORE_CLOSE, class_inputs)
            )
            # The closing brace is the last byte of the matched body; a missing
            # anchor leaves the run to report the count shortfall.
            indent = _leading_indent(source, anchor.end - 1) if anchor else ''
            op = Operation(
                self._APPEND_BEFORE_CLOSE,
                {
                    'class_name': self._class_name,
                    'code': _indent_code(self._code, len(indent) + 2),
                    'indent': indent,
                },
                MatchExpectation.exactly(1),
            )
        changes = engine.run(op)
        error = op.expectation.error_for(changes)
        return engine.content, [error] if error else []

    @classmethod
    def parse(cls, body: object, *, description: str) -> CxxAddToPublicRewriter:
        """Validate an `add_to_public:` body of string args."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        required = {'class_name', 'code'}
        unknown = sorted(set(body) - required)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(required - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(required):
            if not isinstance(body[key], str) or not body[key]:
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        return cls(class_name=body['class_name'], code=body['code'])


class CxxAddEnumEntriesRewriter(_AstGrepRewriter):
    """Append entries to a C++ enum, keeping its max-value entry last."""

    NAME: Final = 'add_enum_entries'
    # Two ops share the work (see `apply`); this names the language and a
    # representative op for the base's helpers.
    OP_ID: Final = 'cxx.insert_enum_entries_before_max_value'
    SUMMARY: Final = 'Append entries to an enum, re-pointing its max value.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Appends entries to an enum.

        This rewriter appends entries at the end of an enum. When `max_value` is
        provided, the keys are appended just before the max-value entry. If the
        max-value entry has a value assigned to it, the last appended entry is
        assigned as the new max-value.

        Fields:

        - `enum_name` — the enum to extend (can be `enum` or `enum class`).
        - `entries` — the entry to add, or a list of them, in the order they
          should appear. Each is an entry name, optionally with an `= value` of
          its own (`kBraveMaxValue = kBraveCardano`).
        - `max_value` — optional: the name of the entry that must stay last.
          Omit it for an enum that ends in an ordinary entry.

        The insertion happens exactly once, so `count` is always 1. Declaring a
        `max_value` that is not the enum's last entry is an error, rather than
        an insertion in the wrong place.

        Examples:

        ```yaml
        substitutions:
          - description: Add the Brave properties, keeping kMaxValue last.
            add_enum_entries:
              enum_name: Property
              max_value: kMaxValue
              entries:
                - kAlwaysShowLabel
                - kOverrideChipColors
                - kOverrideBorder

          - description: Add ECDSA_SHA384 so downstream switches handle it.
            add_enum_entries:
              enum_name: SignatureAlgorithm
              entries: ECDSA_SHA384
        ```

        The first entry turns this upstream enum:

        ```cpp
        enum class Property {
          // ... upstream entries ...
          kOverrideBackgroundColor,
          kMaxValue = kOverrideBackgroundColor,
        };
        ```

        into:

        ```cpp
        enum class Property {
          // ... upstream entries ...
          kOverrideBackgroundColor,
          kAlwaysShowLabel,
          kOverrideChipColors,
          kOverrideBorder,
          kMaxValue = kOverrideBorder,
        };
        ```
    """

    # The two placements: before the declared max-value entry, or after the
    # enum's current last entry when no `max_value` is declared.
    _INSERT_BEFORE_MAX_VALUE: Final = 'cxx.insert_enum_entries_before_max_value'
    _APPEND_AFTER_LAST: Final = 'cxx.append_enum_entries_after_last'

    # One entry as authored: a name, optionally with an `= value`. A comma or a
    # newline would take the shape of the emitted list out of our hands.
    _ENTRY_RE: Final = re.compile(r'\w+(?:\s*=\s*[^,\n]+)?')

    # The name leading an entry, as authored or as read back from the source.
    _ENTRY_NAME_RE: Final = re.compile(r'\s*(\w+)')

    # The separator following an entry, with any spacing before it.
    _SEPARATOR_RE: Final = re.compile(rb'[ \t]*,')

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The insertion happens once, in whichever placement applies, so a
        # `count:` other than 1 is meaningless here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} inserts exactly once and does not '
                f'accept a count other than 1 '
                f'(in "{description}")'
            )

    def __init__(
        self, *, enum_name: str, entries: list[str], max_value: str | None
    ):
        super().__init__()
        self._enum_name = enum_name
        self._entries = entries
        self._max_value = max_value

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        # The insertion happens exactly once, either above the declared
        # max-value entry or after the enum's current last entry. Both
        # placements anchor on that last entry, so the new entries take its
        # column, and a trailing comment in the body never displaces them.
        del count
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        source = contents.encode('utf-8')
        enum_inputs = {'enum_name': self._enum_name}

        last = engine.first_match(
            Operation(self._INSERT_BEFORE_MAX_VALUE, enum_inputs)
        )
        # A missing anchor leaves the run to report the count shortfall.
        last_text = (
            source[last.start : last.end].decode('utf-8') if last else ''
        )
        indent = _leading_indent(source, last.start) if last else ''

        if self._max_value is not None:
            name = self._entry_name(last_text)
            if last is not None and name != self._max_value:
                return contents, [
                    f'Enum `{self._enum_name}` ends in `{name}`, not in the '
                    f'declared `max_value` entry `{self._max_value}` '
                    f'(in "{description}")'
                ]
            op = Operation(
                self._INSERT_BEFORE_MAX_VALUE,
                {
                    'enum_name': self._enum_name,
                    'entries': self._entry_block(indent, indent_first=False),
                    'indent': indent,
                    'value': self._repointed_entry(last_text),
                },
                MatchExpectation.exactly(1),
            )
        else:
            op = Operation(
                self._APPEND_AFTER_LAST,
                {
                    'enum_name': self._enum_name,
                    'entries': self._entry_block(indent, indent_first=True),
                    'comma': self._separator(source, last.end) if last else '',
                },
                MatchExpectation.exactly(1),
            )
        changes = engine.run(op)
        error = op.expectation.error_for(changes)
        return engine.content, [error] if error else []

    def _entry_block(self, indent: str, *, indent_first: bool) -> str:
        """The entries as `<entry>,` lines at `indent`, ready to splice in.

        `indent_first` opens the first line at `indent` too; it is off where the
        block starts at the column the matched entry already sits at. Escapes
        backslashes, since the text is spliced into a `re.sub` replacement where
        a backslash is special.
        """
        block = (
            (indent if indent_first else '')
            + f',\n{indent}'.join(self._entries)
            + ','
        )
        return block.replace('\\', '\\\\')

    def _repointed_entry(self, last_text: str) -> str:
        """The entry the max value is re-pointed at, or '' where it keeps none.

        An entry carrying no value of its own takes the one that follows on from
        whatever precedes it, so inserting entries above it moves it along by
        itself, and the op's `when_set` leaves it alone for an empty value. One
        that does carry a value has to be re-pointed, or it would keep covering
        the upstream entries alone.
        """
        if '=' not in last_text:
            return ''
        return self._entry_name(self._entries[-1])

    @classmethod
    def _entry_name(cls, text: str) -> str | None:
        """The entry name leading `text`, or None where it holds no name."""
        match = cls._ENTRY_NAME_RE.match(text)
        return match.group(1) if match else None

    @classmethod
    def _is_entry_name(cls, value: object) -> bool:
        """True where `value` is a bare entry name, e.g. `kMaxValue`."""
        return isinstance(value, str) and cls._entry_name(value) == value

    @classmethod
    def _separator(cls, source: bytes, pos: int) -> str:
        """The separator following the entry ending at `pos`, or '' for none.

        Returned as the source's own text, spacing included, so a placement can
        fold it into the span it rewrites rather than leave a comma dangling
        after the appended entries.
        """
        match = cls._SEPARATOR_RE.match(source, pos)
        return match.group().decode('utf-8') if match else ''

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> CxxAddEnumEntriesRewriter:
        """Validate the body, accepting one entry or a list of them."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        allowed = {'enum_name', 'entries', 'max_value'}
        unknown = sorted(set(body) - allowed)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted({'enum_name', 'entries'} - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        if not isinstance(body['enum_name'], str) or not body['enum_name']:
            raise ValueError(
                f'{cls.NAME} `enum_name` must be a non-empty '
                f'string (in "{description}")'
            )
        max_value = body.get('max_value')
        if max_value is not None and not cls._is_entry_name(max_value):
            raise ValueError(
                f'{cls.NAME} `max_value` must be an entry name '
                f'(in "{description}")'
            )
        return cls(
            enum_name=body['enum_name'],
            entries=cls._parse_entries(body['entries'], description),
            max_value=max_value,
        )

    @classmethod
    def _parse_entries(cls, value: object, description: str) -> list[str]:
        """Normalise `entries` to a non-empty list of entries, as authored."""
        entries = [value] if isinstance(value, str) else value
        if not (
            isinstance(entries, list)
            and entries
            and all(isinstance(entry, str) for entry in entries)
        ):
            raise ValueError(
                f'{cls.NAME} `entries` must be a string or a non-empty list of '
                f'strings (in "{description}")'
            )
        for entry in entries:
            if not cls._ENTRY_RE.fullmatch(entry):
                raise ValueError(
                    f'{cls.NAME} `entries` items must be an entry name, '
                    f'optionally with an `= value`, and carry no trailing '
                    f'comma: {entry!r} (in "{description}")'
                )
        return list(entries)


# The header an include names, ahead of any comment an `#import`'s argument
# carries after it.
_CXX_DECORATED_HEADER_RE: Final = re.compile(r'<[^<>"\s]+>|"[^<>"\s]+"')

# A header as `add_include` takes it: a system header in angle brackets, or the
# path of any other, which is included in quotes.
_CXX_HEADER_ARG_RE: Final = re.compile(r'<[^<>"\s]+>|[^<>"\s]+')

# `selector`s for `cxx.find_preamble_directive`, picking out every directive,
# or every include.
_CXX_ANY_DIRECTIVE: Final = '^#'
_CXX_ANY_INCLUDE: Final = '^#[ \\t]*(?:include|import)'

# The `IncludeCategories` of Chromium's `//.clang-format`, in the order they
# are tried: the first regex found in a decorated header name gives its
# priority. Includes of one priority form one group, groups are ordered by
# priority, and clang-format ignores case in these regexes.
_CXX_INCLUDE_CATEGORIES: Final = tuple(
    (re.compile(pattern, re.IGNORECASE), priority)
    for pattern, priority in (
        (r'^<objbase\.h>', 1),
        (
            r'^<(atlbase|initguid|mmdeviceapi|ocidl|ole2|shobjidl|tchar|'
            r'unknwn|windows|winsock2|winternl|ws2tcpip)\.h>',
            2,
        ),
        (r'^<UIAutomation.*\.h>', 6),
        (r'^<.*\.h>', 3),
        (r'^<.*>', 4),
        (r'"(.*/)?windows_h_disallowed\.h"', 7),
        (r'.*', 5),
    )
)


def _cxx_include_sort_key(header: str) -> tuple[int, str]:
    """The order clang-format sorts `header` in: priority, then name."""
    priority = next(
        priority
        for regex, priority in _CXX_INCLUDE_CATEGORIES
        if regex.search(header)
    )
    return (priority, header)


def _rest_of_line(source: bytes, end: int) -> tuple[str, str]:
    """What a paragraph inserted after the directive ending at `end` needs.

    That is the remainder of the directive's line, for the op to re-emit, and
    the blank line to close the paragraph with, unless one is there already.
    """
    newline = source.find(b'\n', end - 1)
    after = len(source) if newline < 0 else newline + 1
    rest = source[end:after].decode('utf-8')
    blank_follows = after == len(source) or source[after : after + 1] == b'\n'
    return rest, '' if blank_follows else '\n'


@dataclass(frozen=True)
class _CxxInclude:
    """An unconditional include a C++ source opens with."""

    # The include's directive, newline included.
    match: AstMatch

    # The header as included, e.g. `<vector>` or `"base/check.h"`.
    header: str

    @property
    def sort_key(self) -> tuple[int, str]:
        return _cxx_include_sort_key(self.header)

    @property
    def priority(self) -> int:
        return self.sort_key[0]

    @property
    def selector(self) -> str:
        return f'{_CXX_ANY_INCLUDE}[ \\t]*{re.escape(self.header)}'


class CxxAddIncludeRewriter(_AstGrepRewriter):
    """Include one or more headers in a C++ source, in order."""

    NAME: Final = 'add_include'
    OP_ID: Final = 'cxx.insert_before_preamble_directive'
    SUMMARY: Final = 'Add `#include`(s), in order.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Adds an `#include` for each header, in order among the file's own.
        A header the file already includes fails the substitution.

        Fields:

        - `header` — a list of the headers to include.

        Example:

        ```yaml
        substitutions:
          - description: Make the Brave browser process available.
            add_include:
              header:
                - brave/browser/brave_browser_process.h
                - <vector>
        ```

        ```diff
         #include "chrome/browser/browser_process_impl.h"

        +#include <vector>
        +
         #include "base/memory/ptr_util.h"
        +#include "brave/browser/brave_browser_process.h"
         #include "chrome/browser/browser_process.h"
        ```
    """

    _INSERT_AFTER: Final = 'cxx.insert_after_preamble_directive'

    def __init__(self, *, headers: list[str]):
        super().__init__()
        self._headers = headers

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # Each header is included once, so no other count means anything here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} adds each include exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        # Blanking macros would blank the conditionals the includes are told
        # apart by, so the source is parsed as is.
        del blank_for_parse
        engine = AstRewriter(RewritersEval.load(), contents)
        errors: list[str] = []
        for header in self._headers:
            if re.search(
                rf'^[ \t]*#[ \t]*(?:include|import)[ \t]*{re.escape(header)}',
                engine.content,
                re.MULTILINE,
            ):
                errors.append(
                    f'{self.NAME} found {header} already included '
                    f'(in "{description}")'
                )
                continue
            op = self._operation(engine, header)
            if op is None or engine.run(op) != 1:
                errors.append(
                    f'{self.NAME} found no includes or include guard to add '
                    f'{header} by (in "{description}")'
                )
        return engine.content, errors

    def _operation(self, engine: AstRewriter, header: str) -> Operation | None:
        """The op inserting `header` where clang-format would sort it.

        None when the source opens with code, leaving nowhere to include it.
        """
        source = engine.content.encode('utf-8')
        line = f'#include {header}\n'
        sort_key = _cxx_include_sort_key(header)
        priority = sort_key[0]
        matches = engine.matches(
            Operation(
                self._INSERT_AFTER,
                {'selector': _CXX_ANY_INCLUDE, 'rest': '', 'text': ''},
            )
        )
        regions = self._regions(source, matches)
        main_include = self._main_include(regions, matches)
        if main_include:
            regions[0] = regions[0][1:]
        regions = [region for region in regions if region]

        if not regions:
            if main_include:
                return self._paragraph_after(source, main_include, line)
            directives = engine.matches(
                Operation(
                    'cxx.insert_after_preamble',
                    {'selector': _CXX_ANY_DIRECTIVE, 'rest': '', 'text': ''},
                )
            )
            if not directives:
                return None
            rest, trail = _rest_of_line(source, directives[-1].end)
            return Operation(
                'cxx.insert_after_preamble',
                {
                    'selector': _CXX_ANY_DIRECTIVE,
                    'rest': rest,
                    'text': f'\n{line}{trail}',
                },
            )

        def has_priority(group: list[_CxxInclude]) -> bool:
            return any(i.priority == priority for i in group)

        # A conditional block or a comment splits the includes into regions,
        # which clang-format sorts separately. The header joins the region
        # already holding its kind of include, or else the first one.
        region = next(
            (r for r in regions if any(has_priority(g) for g in r)), regions[0]
        )
        same_priority = [group for group in region if has_priority(group)]
        if same_priority:
            group = next(
                (g for g in same_priority if g[-1].sort_key > sort_key),
                same_priority[-1],
            )
            successor = next((i for i in group if i.sort_key > sort_key), None)
            if successor:
                return self._before(successor, line)
            return Operation(
                self._INSERT_AFTER,
                {'selector': group[-1].selector, 'rest': '', 'text': line},
            )

        # A new group, ordered among the others by its priority.
        successor_group = next(
            (
                group
                for group in region
                if min(i.priority for i in group) > priority
            ),
            None,
        )
        if successor_group:
            return self._before(successor_group[0], f'{line}\n')
        return self._paragraph_after(source, region[-1][-1], line)

    def _before(self, include: _CxxInclude, text: str) -> Operation:
        return Operation(
            self.OP_ID, {'selector': include.selector, 'text': text}
        )

    def _paragraph_after(
        self, source: bytes, include: _CxxInclude, line: str
    ) -> Operation:
        rest, trail = _rest_of_line(source, include.match.end)
        return Operation(
            self._INSERT_AFTER,
            {
                'selector': include.selector,
                'rest': rest,
                'text': f'\n{line}{trail}',
            },
        )

    @staticmethod
    def _regions(
        source: bytes, matches: list[AstMatch]
    ) -> list[list[list[_CxxInclude]]]:
        """The includes, split as clang-format sees them.

        A region is a run of include and blank lines, which clang-format sorts
        as a unit, and its groups are split by those blank lines. An include
        naming its header through a macro has no header to sort by, and splits
        the regions as any other directive does.
        """
        regions: list[list[list[_CxxInclude]]] = []
        previous: AstMatch | None = None
        for match in matches:
            start, end = match.metavars['HEADER']
            header = _CXX_DECORATED_HEADER_RE.match(
                source[start:end].decode('utf-8')
            )
            if not header:
                previous = None
                continue
            include = _CxxInclude(match=match, header=header[0])
            between = source[previous.end : match.start] if previous else b''
            if previous is None or between.strip():
                regions.append([[include]])
            elif between:
                regions[-1].append([include])
            else:
                regions[-1][-1].append(include)
            previous = match
        return regions

    @staticmethod
    def _main_include(
        regions: list[list[list[_CxxInclude]]], matches: list[AstMatch]
    ) -> _CxxInclude | None:
        """The include of the header a source implements, if it has one.

        Plaster does not hand rewriters the target's path, so the main include
        is told apart the way it is laid out: a source's first include, quoted
        and alone in its group, as the style guide places it. A header, whose
        includes sit in its include guard, has none.
        """
        if not regions or any('GUARD' in m.metavars for m in matches):
            return None
        first_group = regions[0][0]
        if len(first_group) == 1 and first_group[0].header.startswith('"'):
            return first_group[0]
        return None

    @classmethod
    def parse(cls, body: object, *, description: str) -> CxxAddIncludeRewriter:
        """Validate an `add_include:` body and its list of headers."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        unknown = sorted(set(body) - {'header'})
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        headers = body.get('header')
        if not (
            isinstance(headers, list)
            and headers
            and all(isinstance(header, str) for header in headers)
        ):
            raise ValueError(
                f'{cls.NAME} `header` must be a non-empty list of strings '
                f'(in "{description}")'
            )
        for header in headers:
            if not _CXX_HEADER_ARG_RE.fullmatch(header):
                raise ValueError(
                    f'{cls.NAME} `header` items must be a path, e.g. '
                    f'base/check.h, or a system header in angle brackets, '
                    f'e.g. <vector>: {header!r} (in "{description}")'
                )
        if len(set(headers)) != len(headers):
            raise ValueError(
                f'{cls.NAME} `header` lists a header more than once '
                f'(in "{description}")'
            )
        return cls(
            headers=[h if h.startswith('<') else f'"{h}"' for h in headers]
        )


class CxxAddAfterIncludesRewriter(_AstGrepRewriter):
    """Insert code after a C++ source's includes, ahead of its declarations."""

    NAME: Final = 'add_after_includes'
    OP_ID: Final = 'cxx.insert_after_preamble'
    SUMMARY: Final = 'Insert code after the includes, before any declaration.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Inserts code after a file's includes and before its first
        declaration, e.g. forward declarations.

        Fields:

        - `code` — the line(s) to insert.

        Example:

        ```yaml
        substitutions:
          - description: Forward declare the Brave delegate.
            add_after_includes:
              code: |-
                namespace brave {
                class BraveTabStripModelDelegate;
                }  // namespace brave
        ```

        ```diff
         #include "ui/base/models/list_selection_model.h"

        +namespace brave {
        +class BraveTabStripModelDelegate;
        +}  // namespace brave
        +
         class Profile;
        ```
    """

    def __init__(self, *, code: str):
        super().__init__()
        self._code = code

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # A file has a single place after its includes.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} inserts the code exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        # Blanking macros would blank the conditionals the preamble is told
        # apart by, so the source is parsed as is.
        del blank_for_parse
        engine = AstRewriter(RewritersEval.load(), contents)
        inputs = {'selector': _CXX_ANY_DIRECTIVE, 'rest': '', 'text': ''}
        directives = engine.matches(Operation(self.OP_ID, inputs))
        if not directives:
            return contents, [
                f'{self.NAME} found no includes or include guard to insert '
                f'after (in "{description}")'
            ]
        source = contents.encode('utf-8')
        rest, trail = _rest_of_line(source, directives[-1].end)
        code = self._code.strip('\n').replace('\\', '\\\\')
        engine.run(
            Operation(
                self.OP_ID,
                inputs | {'rest': rest, 'text': f'\n{code}\n{trail}'},
            )
        )
        return engine.content, []

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> CxxAddAfterIncludesRewriter:
        """Validate an `add_after_includes:` body."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        unknown = sorted(set(body) - {'code'})
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        code = body.get('code')
        if not isinstance(code, str) or not code.strip():
            raise ValueError(
                f'{cls.NAME} `code` must be a non-empty string '
                f'(in "{description}")'
            )
        return cls(code=code)


class JsSetBlinkRuntimeEnabledFeatureStateRewriter(_AstGrepRewriter):
    """Override a value `base::Feature` for a `runtime_enabled_features.json5`.

    This rewriter has the same purpose as the one used for C++,
    `CxxSetFeatureFlagDefaultStateRewriter`, which is override the default state
    of a particular flag. It is named for the field it sets rather than after
    that rewriter, since the flag it overrides is one Blink generates from
    this file rather than one declared in C++.
    """

    NAME: Final = 'set_blink_runtime_enabled_feature_state'

    # Two ops share the work (see `apply`); this names the namespace and a
    # representative op for the base's helpers.
    OP_ID: Final = 'js.set_blink_runtime_enabled_feature_state'

    SUMMARY: Final = "Force a runtime feature's `base::Feature` default state."

    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Sets `base_feature_status` on a `runtime_enabled_features.json5`
        feature entry, overriding it, and marks the entry
        `brave_base_feature_overridden`. The mark makes Blink generate its
        `base::Feature` with `BASE_OVERRIDDEN_FEATURE`, so that the state is
        also copied into the runtime flag, which `status` would otherwise
        decide. The feature must be listed in
        `brave/base/compile_overridden_features.inc`.

        Fields:

        - `feature_name` — the entry's `name`, unquoted, e.g. `MyFeature`.
        - `value` — `enabled` or `disabled`.

        Example:

        ```yaml
        substitutions:
          - description: Ship MyFeature's base feature disabled.
            set_blink_runtime_enabled_feature_state:
              feature_name: MyFeature
              value: disabled
        ```

        ```diff
         {
           name: "MyFeature",
        +  brave_base_feature_overridden: true,
        +  base_feature_status: "disabled",
           status: "stable",
         },
        ```
    """

    # Replaces the value of a `base_feature_status` the entry already has.
    _SET_EXISTING: Final = 'js.set_blink_runtime_enabled_feature_state'

    # Adds the field to an entry that lacks it.
    _ADD_NEW: Final = 'js.add_blink_runtime_enabled_feature_state'

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # One entry, one field, set once, so no other count means anything.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} sets the field exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        # Which op applies turns on whether the entry already declares the
        # field, so `count` -- already validated as 1 -- says nothing here.
        del count, description
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        # Locating the entry first is what tells the two apart. A missing
        # entry leaves `has_field` False, and the add op then reports the
        # shortfall through the usual count check.
        entry = engine.first_match(Operation(self.OP_ID, self._inputs))
        source = contents.encode('utf-8')
        has_field = (
            entry is not None
            and b'base_feature_status:' in source[entry.start : entry.end]
        )
        op = Operation(
            self._SET_EXISTING if has_field else self._ADD_NEW,
            self._inputs,
            MatchExpectation.exactly(1),
        )
        changes = engine.run(op)
        error = op.expectation.error_for(changes)
        return engine.content, [error] if error else []


class GnAddLiteralToListRewriter(_AstGrepRewriter):
    """Adds a literal to a GN target's list attribute.

    This particular rewrite is meant to be used to append a gn literal to a
    target's list attribute. This usually entails adding also an import for the
    `.gni` where the literal is defined.
    """

    NAME: Final = 'add_literal_to_list'
    OP_ID: Final = 'gn.append_literal_to_list'
    SUMMARY: Final = "Add a literal to a GN target's list attribute."
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Adds a `gn` literal to a target's list attribute. The addition is done
        either by appending the literal to an existing list with `+=` or by
        creating a new attribute with `=`.

        Fields:

        - `target` — the target to edit, e.g. `browser` for
          `static_library("browser")`.
        - `list_name` — the target's list attribute, e.g. `deps`, `sources`,
          `configs`, `public_deps`, or `visibility`.
        - `literal` — the value to add, typically a `.gni` variable name.
        - `import` — optional path to `import()`, if `literal` comes from a
          `.gni` the target file does not already import. Added at the top of
          the file if not present.
        - `conditional` — optional gn condition the literal is added under,
          e.g. `is_android`. It is appended inside the target's own
          `if (<condition>)`, or that conditional is added after the list's
          assignment when the target does not have it.
        - `type` — optional call declaring the target, e.g. `source_set`,
          narrowing `target` to that declaration.
        - `template` — optional `template()` holding the target, e.g.
          `generate_bindings`, for a target declared through `target_name`
          in a file where more than one template does so.
        - `assume_defined` — optional flag indicating that the attribute has
          been defined elsewhere, always using `+=` for assignment.

        Example:

        ```yaml
        substitutions:
          - description: Depend on the Brave omnibox additions.
            add_literal_to_list:
              target: browser
              list_name: deps
              literal: brave_omnibox_deps
              import: //brave/components/omnibox/browser/buildflags.gni
        ```

        ```diff
         # found in the LICENSE file.

        +import("//brave/components/omnibox/browser/buildflags.gni")
         import("//build/config/features.gni")

         source_set("browser") {
           deps = [
             "//build:branding_buildflags",
           ]
        +  deps += brave_omnibox_deps
        ```
    """

    # Appends to `list_name`'s existing assignment.
    _APPEND_EXISTING: Final = 'gn.append_literal_to_list'

    # Assigns `list_name` fresh, when the target declares none yet.
    _ASSIGN_NEW: Final = 'gn.assign_literal_to_list'

    # Appends inside the conditional body `conditional:` names.
    _APPEND_CONDITIONAL: Final = 'gn.append_literal_to_conditional'

    # Adds that conditional, for a target that does not have it yet.
    _ASSIGN_CONDITIONAL: Final = 'gn.assign_conditional_literal_to_list'

    # Appends at the end of the target's body, for an attribute defined
    # outside the file rather than assigned in it.
    _APPEND_TO_BODY: Final = 'gn.append_literal_to_body'

    # Adds the optional `import()` line at the top of the file.
    _ADD_IMPORT: Final = 'gn.add_import'

    # One level of GN body indentation. gn format fixes this at two spaces.
    _BODY_INDENT: Final = '  '

    # The condition regex that matches whichever conditions a target has, for
    # asking whether it conditions the list at all rather than matching one.
    _ANY_CONDITION: Final = '.'

    def __init__(
        self,
        *,
        target: str,
        list_name: str,
        literal: str,
        import_path: str,
        conditional: str,
        assume_defined: bool,
        target_type: str,
        template: str,
    ):
        super().__init__()
        self._target = target
        # Empty when the plaster entry gave no `type:`.
        self._target_type = target_type
        # Empty when the plaster entry gave no `template:`.
        self._template = template
        self._list_name = list_name
        self._literal = literal

        # Empty when the plaster entry gave no `import:`.
        self._import_path = import_path

        # Empty when the plaster entry gave no `conditional:`.
        self._conditional = conditional

        # True when the entry vouches for the attribute already existing.
        self._assume_defined = assume_defined

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The literal is added exactly once, into whichever placement
        # applies, so a `count:` other than 1 is meaningless here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} adds the literal exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        # The literal goes in first: it is the edit the entry is really for,
        # and failing it (no such target) makes the import moot, so stopping
        # there reports the one root cause rather than it twice over.
        error = self._add_literal(engine) or self._add_import(engine)
        return engine.content, [
            f'{error} (in "{description}")'
        ] if error else []

    def _add_literal(self, engine: AstRewriter) -> str | None:
        """Add the literal to `list_name`; returns a failure, or None.

        Appends to the list the target already assigns, or assigns it fresh
        when the target has none, mirroring how a value would be added by
        hand. A target that is not declared exactly once is refused first.
        """
        inputs = {
            'target': self._target,
            'type': _gn_type_pattern(self._target_type),
            **_gn_template_inputs(self._template),
            'list_name': self._list_name,
        }
        # This rewriter only supports count one, so if an attribute is declared
        # more than once, in different conditional branches, we error out.
        bodies = engine.matches(Operation(self._ASSIGN_NEW, inputs))
        if not bodies:
            return (
                f'{self.NAME} found no body for target '
                f'{self._target!r} to add {self._list_name!r} to'
            )
        if len(bodies) > 1:
            return (
                f'{self.NAME} found {len(bodies)} declarations of target '
                f'{self._target!r} and cannot tell which one the literal '
                f'belongs in; name what declares the one you mean with '
                f'`type:` or the template holding it with `template:`, or '
                f'patch it by hand'
            )

        if self._conditional:
            return self._add_conditional_literal(engine, inputs)
        return self._add_direct_literal(engine, inputs, bodies[0])

    def _add_direct_literal(
        self, engine: AstRewriter, inputs: dict[str, str], body: AstMatch
    ) -> str | None:
        """Add the literal to the target's body itself; a failure, or None."""
        if self._assume_defined:
            # Vouched for as existing, so nothing is created and the append
            # closes the body, adding to whatever the attribute already holds.
            op = Operation(
                self._APPEND_TO_BODY,
                {
                    **inputs,
                    'literal': self._literal,
                    'indent': self._indent_at(engine, body.end - 1),
                },
                MatchExpectation.exactly(1),
            )
            return op.expectation.error_for(engine.run(op))

        anchor = engine.first_match(Operation(self._APPEND_EXISTING, inputs))
        if anchor is not None:
            # The `+=` opens the line below the assignment, at its column.
            op_id = self._APPEND_EXISTING
            indent = self._indent_at(engine, anchor.start)
        else:
            if self._assigns_conditionally(engine, inputs):
                return (
                    f'{self.NAME} found {self._list_name!r} assigned only '
                    f'inside a conditional in target {self._target!r}; '
                    f'creating it unconditionally would apply '
                    f'{self._literal!r} in every configuration, so name '
                    f'that condition with `conditional:` instead'
                )
            # The assignment opens the body, one level in from the brace that
            # closes it, which unlike the opening brace, has a line of its
            # own to read an indentation off.
            op_id = self._ASSIGN_NEW
            indent = self._indent_at(engine, body.end - 1) + self._BODY_INDENT
        op = Operation(
            op_id,
            {
                **inputs,
                'literal': self._literal,
                'indent': indent,
            },
            MatchExpectation.exactly(1),
        )
        return op.expectation.error_for(engine.run(op))

    def _add_conditional_literal(
        self, engine: AstRewriter, inputs: dict[str, str]
    ) -> str | None:
        """Add the literal under `conditional:`; a failure, or None.

        Appends inside the conditional when the target already has it, and
        adds the conditional itself when it does not.
        """
        # The matcher takes the condition as a regex, so an exact one is
        # escaped and anchored; `!` and `&&` are common in a gn condition.
        # The ops name that input `condition`, since a condition is what
        # they interpolate, where the entry's field names the conditional.
        conditional_inputs = dict(
            inputs, condition=f'^{re.escape(self._conditional)}$'
        )
        block = engine.first_match(
            Operation(self._APPEND_CONDITIONAL, conditional_inputs)
        )
        if block is not None:
            # The append is the conditional body's last statement, indented
            # one level in from the brace closing that body.
            op = Operation(
                self._APPEND_CONDITIONAL,
                {
                    **conditional_inputs,
                    'literal': self._literal,
                    'indent': self._indent_at(engine, block.end - 1),
                },
                MatchExpectation.exactly(1),
            )
            return op.expectation.error_for(engine.run(op))

        # With no such conditional, one is added after the list's own
        # assignment. Lacking that too there is nothing to append to, and a
        # `+=` against an undefined variable is a gn error, so rather than
        # guess at an assignment the target never makes, it is refused.
        anchor = engine.first_match(Operation(self._APPEND_EXISTING, inputs))
        if anchor is None:
            return (
                f'{self.NAME} found no `if ({self._conditional})` in target '
                f'{self._target!r}, nor a {self._list_name!r} assignment '
                f'to add one after'
            )
        op = Operation(
            self._ASSIGN_CONDITIONAL,
            {
                **inputs,
                'condition': self._conditional,
                'literal': self._literal,
                'indent': self._indent_at(engine, anchor.start),
            },
            MatchExpectation.exactly(1),
        )
        return op.expectation.error_for(engine.run(op))

    def _assigns_conditionally(
        self, engine: AstRewriter, inputs: dict[str, str]
    ) -> bool:
        """Whether the target assigns `list_name` only inside a conditional.

        Only ever asked once the target makes no direct assignment, so a hit
        here means an unconditional one would change what upstream conditions.
        The conditional bodies come from the AST; which of them assigns the
        list is read off their text, since any of gn's assignment operators
        counts and the matchers pin one.
        """
        assigns = re.compile(
            rb'^\s*'
            + re.escape(self._list_name.encode('utf-8'))
            + rb'\s*[-+]?=',
            re.MULTILINE,
        )
        source = engine.content.encode('utf-8')
        blocks = engine.matches(
            Operation(
                self._APPEND_CONDITIONAL,
                dict(inputs, condition=self._ANY_CONDITION),
            )
        )
        return any(
            assigns.search(source[block.start : block.end]) for block in blocks
        )

    def _add_import(self, engine: AstRewriter) -> str | None:
        """Add the entry's optional `import()`; a failure, or None."""
        return _add_gn_import(engine, self._import_path, self.NAME)

    @staticmethod
    def _indent_at(engine: AstRewriter, position: int) -> str:
        """The indentation of the line holding `position`.

        Read off the engine's live content, since each edit shifts the offsets
        of everything after it.
        """
        return _leading_indent(engine.content.encode('utf-8'), position)

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> GnAddLiteralToListRewriter:
        """Validate an `add_literal_to_list:` body of string args."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        required = {'target', 'list_name', 'literal'}
        optional = {'import', 'conditional', 'type', 'template'}
        flags = {'assume_defined'}
        unknown = sorted(set(body) - required - optional - flags)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(required - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(required):
            if not isinstance(body[key], str) or not body[key]:
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        # Both optional keys reject an empty value: leaving the key out is how
        # the rewriter is asked to do without, so a blank one is a mistake.
        for key in sorted(optional):
            value = body.get(key, '')
            if not isinstance(value, str) or (key in body and not value):
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        assume_defined = body.get('assume_defined', False)
        # A flag is a flag: a truthy string would read as one in YAML while
        # meaning nothing here, so only a real boolean is taken.
        if not isinstance(assume_defined, bool):
            raise ValueError(
                f'{cls.NAME} `assume_defined` must be a boolean '
                f'(in "{description}")'
            )
        return cls(
            target=body['target'],
            list_name=body['list_name'],
            literal=body['literal'],
            import_path=body.get('import', ''),
            conditional=body.get('conditional', ''),
            assume_defined=assume_defined,
            target_type=body.get('type', ''),
            template=body.get('template', ''),
        )


def _gn_type_pattern(target_type: str) -> str:
    """The regex matching the call that declares a target.

    A matcher always carries the constraint, so an entry naming no `type:`
    passes a pattern matching whichever call it happens to be.
    """
    return f'^{re.escape(target_type)}$' if target_type else '.'


# A pattern no text matches, for switching off a branch of a matcher's `any`.
_GN_NEVER: Final = r'\b\B'


def _gn_template_inputs(template: str) -> dict[str, str]:
    """The inputs confining a target matcher to one `template()`, or not.

    With no template named, `unscoped` matches anything, which satisfies the
    matcher's scope on its own; with one, it matches nothing, leaving only
    the branch that places the target inside that template.
    """
    if not template:
        return {'template': '.', 'unscoped': '.'}
    return {'template': f'^"{re.escape(template)}"$', 'unscoped': _GN_NEVER}


def _add_gn_import(
    engine: AstRewriter, import_path: str, rewriter_name: str
) -> str | None:
    """Add `import_path` to the top of a gn file; a failure, or None.

    No-op when the import already exists.
    """
    if not import_path:
        return None
    if f'import("{import_path}")' in engine.content:
        return None
    # The matcher reads no inputs of its own, so the separator this lookup
    # carries is a placeholder for the one settled on below.
    add_import = 'gn.add_import'
    anchor = engine.first_match(
        Operation(
            add_import,
            {
                'import': import_path,
                'separator': '',
            },
        )
    )
    if anchor is None:
        return (
            f'{rewriter_name} found no statement to import '
            f'{import_path!r} above'
        )
    # An import joins the file's existing import block rather than being split
    # off from it by a blank line, so the separator is only for the case where
    # the statement below is code.
    source = engine.content.encode('utf-8')
    first_statement = source[anchor.start : anchor.end]
    joins_imports = re.match(rb'import\s*\(', first_statement)
    op = Operation(
        add_import,
        {
            'import': import_path,
            'separator': '' if joins_imports else '\n',
        },
        MatchExpectation.exactly(1),
    )
    error = op.expectation.error_for(engine.run(op))
    return (
        (f'{rewriter_name} could not import {import_path!r}: {error}')
        if error
        else None
    )


def _add_ts_import(
    engine: AstRewriter, import_statement: str, rewriter_name: str
) -> str | None:
    """Add `import_statement` to the top of a .ts file; a failure, or None."""
    if not import_statement:
        return None
    if import_statement in engine.content:
        return None
    # The matcher reads no inputs of its own, so the separator this lookup
    # carries is a placeholder for the one settled on below.
    add_import = 'ts.add_import'
    anchor = engine.first_match(
        Operation(
            add_import,
            {
                'import': import_statement,
                'separator': '',
            },
        )
    )
    if anchor is None:
        return (
            f'{rewriter_name} found no statement to import '
            f'{import_statement!r} above'
        )
    # An import joins the file's existing import/export block rather than
    # being split off from it by a blank line, so the separator is only for
    # the case where the statement below is code.
    source = engine.content.encode('utf-8')
    first_statement = source[anchor.start : anchor.end]
    joins_imports = re.match(rb'(?:import|export)\b', first_statement)
    op = Operation(
        add_import,
        {
            'import': import_statement,
            'separator': '' if joins_imports else '\n',
        },
        MatchExpectation.exactly(1),
    )
    error = op.expectation.error_for(engine.run(op))
    return (
        (f'{rewriter_name} could not import {import_statement!r}: {error}')
        if error
        else None
    )


class _GnVariableRewriter(_AstGrepRewriter):
    """Base for the rewriters editing a file-scope gn list variable.

    Check subclasses for ops that adds or subtracts, and may reject a placement
    its operator cannot make safely.
    """

    # The optional string fields every variable rewriter takes.
    _OPTIONAL_STRINGS: ClassVar[frozenset[str]] = frozenset({'import'})

    # Optional boolean fields, which a subclass declares and reads itself.
    _OPTIONAL_FLAGS: ClassVar[frozenset[str]] = frozenset()

    def __init__(self, *, variable: str, literal: str, import_path: str):
        super().__init__()
        self._variable = variable
        self._literal = literal

        # Empty when the plaster entry gave no `import:`.
        self._import_path = import_path

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The literal is applied exactly once, so no other count means
        # anything here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} applies the literal exactly once '
                f'and does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`. Always applies once.
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        error = self._apply_literal(engine) or _add_gn_import(
            engine, self._import_path, self.NAME
        )
        return engine.content, [
            f'{error} (in "{description}")'
        ] if error else []

    def _apply_literal(self, engine: AstRewriter) -> str | None:
        """Add or subtract the literal."""
        inputs = {'variable': self._variable}
        op_id = self._anchor_op()
        assignments = engine.matches(Operation(op_id, inputs))
        if not assignments:
            return self._no_anchor_error()
        if len(assignments) > 1:
            return (
                f'{self.NAME} found {len(assignments)} file-scope '
                f'assignments of {self._variable!r} and cannot tell '
                f'which one the literal belongs after'
            )
        # A file-scope assignment opens its own line, so the statement added
        # after it needs no indentation to match.
        op = Operation(
            op_id,
            {
                **inputs,
                'literal': self._literal,
            },
            MatchExpectation.exactly(1),
        )
        return op.expectation.error_for(engine.run(op))

    def _anchor_op(self) -> str:
        """The op whose matcher locates what the statement is added after."""
        return self.OP_ID

    def _no_anchor_error(self) -> str:
        """The failure for a file offering nothing to anchor on."""
        return (
            f'{self.NAME} found no file-scope assignment of '
            f'{self._variable!r} to follow'
        )

    def _modified_after(
        self, engine: AstRewriter, assignment: AstMatch
    ) -> bool:
        """Whether anything later in the file assigns the variable again.

        Read as text rather than matched, since a later modification counts
        wherever it sits, commonly inside one of the conditionals a `.gni`
        collects a list through, which is not a file-scope statement at all.
        """
        later = re.compile(
            r'(?<![A-Za-z0-9_])'
            + re.escape(self._variable)
            + r'(?![A-Za-z0-9_])\s*[-+]?='
        )
        return bool(later.search(engine.content[assignment.end :]))

    @classmethod
    def parse(cls, body: object, *, description: str) -> _GnVariableRewriter:
        """Validate the rewriter's body of string args."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        required = {'variable', 'literal'}
        optional = cls._OPTIONAL_STRINGS
        unknown = sorted(set(body) - required - optional - cls._OPTIONAL_FLAGS)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(required - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(required | optional):
            value = body.get(key, '')
            if not isinstance(value, str) or (key in body and not value):
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        flags = {}
        for key in sorted(cls._OPTIONAL_FLAGS):
            value = body.get(key, False)
            # A flag is a flag: a truthy string would read as one in YAML
            # while meaning nothing here, so only a real boolean is taken.
            if not isinstance(value, bool):
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a boolean (in "{description}")'
                )
            flags[key] = value
        return cls(
            variable=body['variable'],
            literal=body['literal'],
            import_path=body.get('import', ''),
            **flags,
        )


class GnAddLiteralToVariableRewriter(_GnVariableRewriter):
    """Appends a literal to a file-scope gn list variable."""

    NAME: Final = 'add_literal_to_variable'
    OP_ID: Final = 'gn.append_literal_to_variable'
    SUMMARY: Final = 'Append a literal to a file-scope gn list variable.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Appends a literal to a file-scope gn list variable.

        Fields:

        - `variable` — the file-scope variable to append to, e.g.
          `sync_protocol_sources`.
        - `literal` — the value to append, typically a `.gni` variable name.
        - `import` — optional path to `import()`, if `literal` comes from a
          `.gni` the file does not already import. Added at the top of the
          file if not present.

        - `assume_defined` — optional flag indicating that a variable is assumed
          to have been defined elsewhere, always using `+=` for assignment.
          Without it the variable has to be assigned by the file being patched.

        Example:

        ```yaml
        substitutions:
          - description: Add the Brave sync protocol sources.
            add_literal_to_variable:
              variable: sync_protocol_sources
              literal: brave_sync_protocol_sources
              import: //brave/components/sync/protocol/protocol_sources.gni
        ```

        ```diff
         sync_protocol_sources = [
           "wifi_configuration_specifics.proto",
         ]
        +sync_protocol_sources += brave_sync_protocol_sources
        ```
    """

    # Appends below the imports, for a variable defined outside this file.
    _BELOW_IMPORTS: Final = 'gn.append_literal_after_imports'

    _OPTIONAL_FLAGS: ClassVar[frozenset[str]] = frozenset({'assume_defined'})

    def __init__(self, *, assume_defined: bool = False, **kwargs):
        super().__init__(**kwargs)
        self._assume_defined = assume_defined

    def _anchor_op(self) -> str:
        return self._BELOW_IMPORTS if self._assume_defined else self.OP_ID

    def _no_anchor_error(self) -> str:
        if self._assume_defined:
            return f'{self.NAME} found no `import()` to append after'
        return (
            f'{self.NAME} found no file-scope assignment of '
            f'{self._variable!r} to follow; a variable defined elsewhere, '
            f'as by an `import()`, needs `assume_defined: true`'
        )


class GnSubtractLiteralFromVariableRewriter(_GnVariableRewriter):
    """Subtracts a literal from a file-scope gn list variable."""

    NAME: Final = 'subtract_literal_from_variable'
    OP_ID: Final = 'gn.subtract_literal_from_variable'
    SUMMARY: Final = 'Subtract a literal from a file-scope gn list variable.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Subtracts `variable -= literal` from a gn list.

        Unlike an append, where a subtraction sits matters: anything that adds
        the value back further down the file would undo it. So a file that
        modifies the variable again after its assignment is refused rather
        than subtracted from in the wrong place.

        Fields:

        - `variable` — the file-scope variable to subtract from, e.g.
          `extended_locales`.
        - `literal` — the value to subtract, typically a `.gni` variable name.
        - `import` — optional path to `import()`, if `literal` comes from a
          `.gni` the file does not already import. Added at the top of the
          file if not present.

        Example:

        ```yaml
        substitutions:
          - description: Drop the locales Brave does not ship.
            subtract_literal_from_variable:
              variable: extended_locales
              literal: brave_extended_locales_exclusions
              import: //brave/build/config/locales.gni
        ```

        ```diff
         extended_locales = [
           "zu",
         ]
        +extended_locales -= brave_extended_locales_exclusions
        ```
    """

    def _apply_literal(self, engine: AstRewriter) -> str | None:
        """Subtract the literal, unless something adds it back afterwards."""
        assignment = engine.first_match(
            Operation(self.OP_ID, {'variable': self._variable})
        )
        if assignment is not None and self._modified_after(engine, assignment):
            return (
                f'{self.NAME} found {self._variable!r} modified again '
                f'below its assignment, so subtracting there could be '
                f'undone by whatever adds to it after; that placement '
                f'has to be chosen by hand'
            )
        return super()._apply_literal(engine)


class GnAppendToTargetRewriter(_AstGrepRewriter):
    """Appends free-form code to the end of a GN target's body."""

    NAME: Final = 'append_to_target'
    OP_ID: Final = 'gn.append_code_to_body'
    SUMMARY: Final = "Append code to the end of a GN target's body."
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Appends `code` as the last statements of a GN target's body, for the
        additions no single list append expresses.

        Before resorting to this rewriter, attempt more specific ones, for
        instance `add_literal_to_list`, only appending raw code to a target when
        necessary.

        Fields:

        - `target` — the target to append to, e.g. `browser` for
          `static_library("browser")`.
        - `code` — the statements to append. Write it flush-left; the whole
          block is indented to the target's body level for you.
        - `type` — optional call declaring the target, e.g. `source_set`,
          narrowing `target` to that declaration.
        - `template` — optional `template()` holding the target, e.g.
          `generate_bindings`, for a target declared through `target_name`
          in a file where more than one template does so.

        Example:

        ```yaml
        substitutions:
          - description: Add the Brave color mixers.
            append_to_target:
              target: color
              code: |-
                sources += brave_color_sources
                deps += brave_color_deps
        ```

        ```diff
         component("color") {
           sources = [ "color_mixers.cc" ]
        +  sources += brave_color_sources
        +  deps += brave_color_deps
         }
        ```
    """

    # Locates the target's body, one match per declaration of it.
    _FIND_BODY: Final = 'gn.append_code_to_body'

    # One level of GN body indentation. gn format fixes this at two spaces.
    _BODY_INDENT: Final = '  '

    def __init__(
        self, *, target: str, code: str, target_type: str, template: str
    ):
        super().__init__()
        self._target = target
        self._code = code
        # Empty when the plaster entry gave no `type:`.
        self._target_type = target_type
        # Empty when the plaster entry gave no `template:`.
        self._template = template

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The code is appended once, so no other count means anything here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} appends the code exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        error = self._append_code(engine)
        return engine.content, [
            f'{error} (in "{description}")'
        ] if error else []

    def _append_code(self, engine: AstRewriter) -> str | None:
        """Append the code to the target's body; a failure, or None."""
        inputs = {
            'target': self._target,
            'type': _gn_type_pattern(self._target_type),
            **_gn_template_inputs(self._template),
        }
        bodies = engine.matches(Operation(self._FIND_BODY, inputs))
        if not bodies:
            return f'{self.NAME} found no body for target {self._target!r}'
        if len(bodies) > 1:
            return (
                f'{self.NAME} found {len(bodies)} declarations of target '
                f'{self._target!r} and cannot tell which one the code '
                f'belongs in; name what declares the one you mean with '
                f'`type:` or the template holding it with `template:`, or '
                f'append to it by hand'
            )
        # The brace closing the body has a line of its own to read a column
        # off, which the code then sits one level in from.
        indent = _leading_indent(
            engine.content.encode('utf-8'), bodies[0].end - 1
        )
        op = Operation(
            self._FIND_BODY,
            {
                **inputs,
                'code': _indent_code(
                    self._code, len(indent) + len(self._BODY_INDENT)
                ),
                'indent': indent,
            },
            MatchExpectation.exactly(1),
        )
        return op.expectation.error_for(engine.run(op))

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> GnAppendToTargetRewriter:
        """Validate an `append_to_target:` body of string args."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        required = {'target', 'code'}
        optional = {'type', 'template'}
        unknown = sorted(set(body) - required - optional)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(required - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(required | optional):
            value = body.get(key, '')
            if not isinstance(value, str) or (key in body and not value):
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        return cls(
            target=body['target'],
            code=body['code'],
            target_type=body.get('type', ''),
            template=body.get('template', ''),
        )


class GnAddImportRewriter(_AstGrepRewriter):
    """Adds an `import()` to the top of a gn file.

    The same import the other gn rewriters add alongside their own edit, for
    the cases where making a `.gni` visible is the whole change.
    """

    NAME: Final = 'add_import'
    OP_ID: Final = 'gn.add_import'
    SUMMARY: Final = 'Add an `import()` to the top of a gn file.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Adds an `import()` at the top of a `.gn`/`.gni` file, if needed.

        Fields:

        - `import` — the path to import, e.g.
          `//brave/build/config/brave_build.gni`.

        Example:

        ```yaml
        substitutions:
          - description: Make Brave's build config available to Chromium.
            add_import:
              import: //brave/build/config/brave_build.gni
        ```

        ```diff
         # found in the LICENSE file.

        +import("//brave/build/config/brave_build.gni")
         import("//build/config/chrome_build.gni")
        ```
    """

    def __init__(self, *, import_path: str):
        super().__init__()
        self._import_path = import_path

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The import is added once, so no other count means anything here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} adds the import exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        # Where the other gn rewriters treat an import already present as
        # nothing to do, here it is the substitution's only job, so a file
        # that has it means the entry has gone stale.
        if f'import("{self._import_path}")' in contents:
            return contents, [
                f'{self.NAME} found {self._import_path!r} already imported '
                f'(in "{description}")'
            ]
        error = _add_gn_import(engine, self._import_path, self.NAME)
        return engine.content, [
            f'{error} (in "{description}")'
        ] if error else []

    @classmethod
    def parse(cls, body: object, *, description: str) -> GnAddImportRewriter:
        """Validate an `add_import:` body."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        unknown = sorted(set(body) - {'import'})
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        import_path = body.get('import')
        if not isinstance(import_path, str) or not import_path:
            raise ValueError(
                f'{cls.NAME} `import` must be a non-empty '
                f'string (in "{description}")'
            )
        return cls(import_path=import_path)


class TsAddImportRewriter(_AstGrepRewriter):
    """Adds one or more `import` statements to the top of a TypeScript file."""

    NAME: Final = 'add_import'
    OP_ID: Final = 'ts.add_import'
    SUMMARY: Final = 'Add import(s) to the top of a .ts file.'
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Adds one or more `import` statements at the top of a `.ts` file, below
        its copyright header. They join the file's imports (or exports) when
        the file opens with them, and are otherwise separated from the code
        below by a blank line.

        Fields:

        - `entry` — the full import statement, e.g.
          `import './br/index.js';`. May be a single string, or a list
          of them.

        Example:

        ```yaml
        substitutions:
          - description: Load Brave's Polymer overrides first.
            add_import:
              entry: import 'chrome://resources/brave/polymer_overriding.js';

          - description: Load Brave's modules.
            add_import:
              entry:
                - import './brave_routes.js'
                - import './brave_settings.js'
        ```

        ```diff
          // found in the LICENSE file.

         +import 'chrome://resources/brave/polymer_overriding.js';
          import './settings_ui/settings_ui.js';
        ```
    """

    def __init__(self, *, import_statements: list[str]):
        super().__init__()
        self._import_statements = import_statements

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # Each import is added once, so no other count means anything here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} adds the import(s) exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        engine = AstRewriter(
            RewritersEval.load(), contents, blank_for_parse=blank_for_parse
        )
        errors: list[str] = []
        # `_add_ts_import` inserts each import as the *first* statement, so a
        # later insertion ends up above an earlier one. Iterate in reverse so
        # the imports land in the order the user listed them.
        for import_statement in reversed(self._import_statements):
            # Adding the import is the whole substitution, so a file that has
            # it means the entry has gone stale.
            if import_statement in engine.content:
                errors.append(
                    f'{self.NAME} found {import_statement!r} already '
                    f'imported (in "{description}")'
                )
                continue
            error = _add_ts_import(engine, import_statement, self.NAME)
            if error:
                errors.append(f'{error} (in "{description}")')
        return engine.content, errors

    @classmethod
    def parse(cls, body: object, *, description: str) -> TsAddImportRewriter:
        """Validate an `add_import:` body, accepting a single entry or a list.

        `entry` may be a string (one import) or a non-empty list of
        strings (several).
        """
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        unknown = sorted(set(body) - {'entry'})
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        entry = body.get('entry')
        return cls(import_statements=cls._parse_entries(entry, description))

    @staticmethod
    def _parse_entries(value: object, description: str) -> list[str]:
        """Normalise `entry` to a non-empty list of strings."""
        if isinstance(value, str) and value.strip():
            return [value]
        if (
            isinstance(value, list)
            and value
            and all(isinstance(item, str) and item.strip() for item in value)
        ):
            return list(value)
        raise ValueError(
            f'{TsAddImportRewriter.NAME} `entry` must be a non-empty '
            f'string or a non-empty list of strings (in "{description}")'
        )


class TsDropMethodRewriter(_AstGrepRewriter):
    """Remove one TypeScript class method and its attached metadata."""

    NAME: Final = 'drop_method'
    OP_ID: Final = 'ts.drop_method'
    SUMMARY: Final = 'Remove a method from a TypeScript class.'
    HELP: Final = r"""
        Removes the method named by `method_name` from `class_name`, including
        its leading comments and decorators. The name must identify exactly
        one method. Overloads are ambiguous.

        ```yaml
        substitutions:
          - description: Drop the unused extensions link handler.
            drop_method:
              class_name: SettingsMenuElement
              method_name: onExtensionsLinkClick_
        ```
    """

    @classmethod
    def declared_inputs(cls) -> frozenset[str]:
        return super().declared_inputs() - {'before', 'after'}

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        if count != 1:
            raise ValueError(
                f'{cls.NAME} does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        engine = AstRewriter(RewritersEval.load(), contents)
        # Match literal names, including '$', in the YAML rule's regex fields.
        names = {
            key: json.dumps(f'^{re.escape(value)}$')
            for key, value in self._inputs.items()
        }
        methods = engine.matches(Operation(self.OP_ID, names))
        if len(methods) != 1:
            name = (
                self._inputs['class_name'] + '.' + self._inputs['method_name']
            )
            return contents, [
                f'{self.NAME} expected one {name}, found {len(methods)} '
                f'(in "{description}")'
            ]

        method = methods[0]
        source = contents.encode('utf-8')
        start, end = self._span(
            source, method, engine.query('ts.find_member_prefix', {})
        )
        op = Operation(
            self.OP_ID,
            {
                **names,
                'before': source[start : method.start].decode('utf-8'),
                'after': source[method.end : end].decode('utf-8'),
            },
        )
        error = op.expectation.error_for(engine.run(op))
        return engine.content, [error] if error else []

    @staticmethod
    def _span(
        source: bytes, method: AstMatch, prefixes: list[AstMatch]
    ) -> tuple[int, int]:
        """Include attached comments, decorators and one separator line."""
        start = method.start
        for node in reversed(prefixes):
            if node.end > start:
                continue
            gap = source[node.end : start]
            if gap.strip():
                break
            # Keep a separated comment or a previous member's trailing one.
            # Decorators belong to their member even across a blank line.
            if source.startswith(b'/', node.start):
                line = source.rfind(b'\n', 0, node.start) + 1
                if gap.count(b'\n') > 1 or source[line : node.start].strip():
                    break
            start = node.start

        # A signature's semicolon is outside the matched node.
        end = method.end
        if source.startswith(b';', end):
            end += 1

        line = source.rfind(b'\n', 0, start) + 1
        tail = re.match(rb'[ \t]*\r?\n(?:[ \t]*\r?\n)?', source[end:])
        if source[line:start].strip() or not tail:
            # Inline method. Leave the other code on this line in place.
            return start, end

        end += tail.end()
        if source[end:].lstrip(b' \t').startswith(b'}'):
            # For the last member the separator usually precedes it.
            previous = source.rfind(b'\n', 0, line - 1) + 1
            if not source[previous:line].strip():
                line = previous
        return line, end


class TsDropCustomElementRegistrationRewriter(_AstGrepRewriter):
    """Remove a WebUI element's `customElements.define` call."""

    NAME: Final = 'drop_custom_element_registration'
    OP_ID: Final = 'ts.drop_custom_element_registration'
    SUMMARY: Final = "Remove a class's `customElements.define` registration."
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Removes the `customElements.define(...)` call registering `class_name`,
        so a Brave subclass in `chromium_src/` can register the tag instead.

        Fields:

        - `class_name` — the element class whose registration to remove.

        Example:

        ```yaml
        substitutions:
          - description: >-
              Free `settings-search-page` so the Brave subclass can claim it.
            drop_custom_element_registration:
              class_name: SettingsSearchPageElement
        ```

        ```diff
          }
         }
        -
        -customElements.define(SettingsSearchPageElement.is, SettingsSearchPageElement);
        ```
    """

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # A tag can only be registered once, so a class has exactly one
        # registration to remove and no other count means anything.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} removes a single registration and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )


class PyInlineChromiumSrcOverrideRewriter(_AstGrepRewriter):
    """Inject Brave's `sys.path` adjuster and `chromium_src` override loader."""

    NAME: Final = 'inline_chromium_src_override'
    OP_ID: Final = 'py.insert_before_main_guard'
    SUMMARY: Final = (
        "Inject Brave's `sys.path` adjuster and `chromium_src` override loader."
    )
    # Authored in Markdown; `Help` renders it with rich.
    HELP: Final = r"""
        Injects a `pathlib.Path`-based `sys.path` lookup for `brave/script`
        together with a `brave_chromium_utils` call to load Brave's
        `chromium_src` override for this `.py` file.

        If the file has a top-level `if __name__ == '__main__':` guard (with
        either quote style or operand order), the snippet is inserted right
        before it so overrides take effect before `main()` runs; otherwise it
        is appended at the end of the file.

        Fields:

        - `file` — optional workspace path (e.g.
          `//brave/chromium_src/chrome/installer/mac/signing/pipeline.py`).
          When omitted, calls `inline_chromium_src_override(globals(),
          locals())`; when provided, calls `inline_file("<file>", globals(),
          locals())` instead.

        Example:

        ```yaml
        substitutions:
          - description: Load the Brave chromium_src override.
            inline_chromium_src_override: {}
        ```

        ```diff
           return


        +import pathlib, sys; sys.path.append(str(next(p / 'brave/script' ...)))
        +from brave_chromium_utils import inline_chromium_src_override; ...
         if __name__ == '__main__':
           main(sys.argv[1:])
        ```
    """

    _SYS_PATH_SNIPPET: Final = (
        'import pathlib, sys; sys.path.append(str(next('
        "p / 'brave/script' for p in pathlib.Path(__file__).resolve().parents "
        "if (p / 'brave/script').is_dir())))"
    )

    def __init__(self, *, override_file: str = ''):
        super().__init__()
        self._override_file = override_file

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # The override loader is injected once, so no other count means
        # anything here.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} injects the override exactly once and '
                f'does not accept a count other than 1 '
                f'(in "{description}")'
            )

    def _inline_call(self) -> str:
        if self._override_file:
            return (
                'from brave_chromium_utils import inline_file; '
                f'inline_file({json.dumps(self._override_file)}, '
                'globals(), locals())'
            )
        return (
            'from brave_chromium_utils import '
            'inline_chromium_src_override; '
            'inline_chromium_src_override(globals(), locals())'
        )

    def _snippet(self) -> str:
        return f'{self._SYS_PATH_SNIPPET}\n{self._inline_call()}'

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; always applies once.
        del blank_for_parse  # Python does not use C++ macro blanking.
        marker = (
            self._inline_call()
            if self._override_file
            else 'inline_chromium_src_override'
        )
        if marker in contents:
            return contents, [
                f'{self.NAME} found override call already present '
                f'(in "{description}")'
            ]
        snippet = self._snippet()
        engine = AstRewriter(RewritersEval.load(), contents)
        op = Operation(
            self.OP_ID,
            {'code': snippet.replace('\\', '\\\\')},
            MatchExpectation.exactly(1),
        )
        if engine.run(op):
            return engine.content, []

        if not contents:
            return f'{snippet}\n', []
        separator = '' if contents.endswith('\n') else '\n'
        return f'{contents}{separator}{snippet}\n', []

    @classmethod
    def parse(
        cls, body: object, *, description: str
    ) -> PyInlineChromiumSrcOverrideRewriter:
        """Validate an `inline_chromium_src_override:` body."""
        if body is None:
            return cls()
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping or empty (in "{description}")'
            )
        unknown = sorted(set(body) - {'file'})
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        override_file = body.get('file', '')
        if 'file' in body and (
            not isinstance(override_file, str) or not override_file
        ):
            raise ValueError(
                f'{cls.NAME} `file` must be a non-empty string '
                f'(in "{description}")'
            )
        return cls(override_file=override_file)


# The hand-written rewriters. `_REWRITERS` is assembled from these plus the
# ones generated from `rewriters.pyl` for `RegexMacro`.
_DECLARED_REWRITERS: Final = (
    AllRegexRewriter,
    CxxMakeVirtualRewriter,
    CxxAddFriendRewriter,
    CxxDropFinalRewriter,
    CxxPreemptFunctionImplRewriter,
    CxxAfterFunctionImplRewriter,
    CxxRenameClassRewriter,
    CxxAddToProtectedRewriter,
    CxxAddToPublicRewriter,
    CxxAddEnumEntriesRewriter,
    CxxAddIncludeRewriter,
    CxxAddAfterIncludesRewriter,
    JsSetBlinkRuntimeEnabledFeatureStateRewriter,
    GnAddLiteralToListRewriter,
    GnAddLiteralToVariableRewriter,
    GnSubtractLiteralFromVariableRewriter,
    GnAddImportRewriter,
    GnAppendToTargetRewriter,
    TsAddImportRewriter,
    TsDropMethodRewriter,
    TsDropCustomElementRegistrationRewriter,
    PyInlineChromiumSrcOverrideRewriter,
)


class RewriterRegistry:
    """Every rewriter, indexed by its `NAME` and then by its namespace.

    A `substitutions:` key names a rewriter, but a name alone does not
    identify one: two rewriters may share a `NAME` as long as they declare
    different namespaces, which is how one key can mean "the C++ rewriter" in a
    `.cc.yaml` and a different rewriter elsewhere. `resolve` picks between
    them using the namespace of the plaster's target.
    """

    def __init__(self, *rewriters: type[Rewriter]) -> None:
        by_name: dict[str, dict[str, type[Rewriter]]] = {}
        for rewriter in rewriters:
            candidates = by_name.setdefault(rewriter.NAME, {})
            namespace = rewriter.namespace()
            if namespace in candidates:
                raise AssertionError(
                    f'rewriter {rewriter.NAME!r} is registered twice for '
                    f'namespace {namespace!r}: '
                    f'{candidates[namespace].__name__} and '
                    f'{rewriter.__name__}'
                )
            candidates[namespace] = rewriter
        self._by_name: Mapping[str, Mapping[str, type[Rewriter]]] = (
            MappingProxyType(
                {
                    name: MappingProxyType(candidates)
                    for name, candidates in by_name.items()
                }
            )
        )

    def __contains__(self, name: object) -> bool:
        return name in self._by_name

    @property
    def names(self) -> KeysView[str]:
        """Every registered `NAME`, regardless of namespace."""
        return self._by_name.keys()

    def candidates(self, name: str) -> Mapping[str, type[Rewriter]]:
        """The rewriters registered under `name`, keyed by namespace."""
        return self._by_name[name]

    def resolve(
        self, name: str, namespace: str | None
    ) -> type[Rewriter] | None:
        """Retrieves the rewriter under `name` for `namespace`.

        This function resolves a rewriter lookup for a given `namespace`, and if
        any is found returns that for the namespace, otherwise it attempts to
        find that rewriter in the global namespace.
        """
        candidates = self._by_name[name]
        return candidates.get(namespace) or candidates.get(_GLOBAL_NAMESPACE)

    def by_namespace(self) -> list[tuple[str, list[type[Rewriter]]]]:
        """`(namespace, rewriters)` pairs, name-sorted, for the help index.

        The rewriter name can be read from `NAME` inside `rewriters`. Namespaces
        sort by name, with the global one last.
        """
        grouped: dict[str, list[type[Rewriter]]] = {}
        for candidates in self._by_name.values():
            for namespace, rewriter in candidates.items():
                grouped.setdefault(namespace, []).append(rewriter)
        return [
            (namespace, sorted(grouped[namespace], key=lambda cls: cls.NAME))
            for namespace in sorted(
                grouped, key=lambda ns: (ns == _GLOBAL_NAMESPACE, ns)
            )
        ]


@dataclass
class PlasterFile:
    """Class representing an plaster file.
    This class is used to apply plaster files to sources in other repositories.
    """

    # The path to the plaster file. This path is relative to the brave-core
    # root.
    path: Path

    @classmethod
    def find_all(cls) -> list[PlasterFile]:
        """Finds all plaster files in the rewrite directory.
        Returns:
            A list of PlasterFile objects.
        """
        plaster_files = []

        for root, _, files in os.walk(PLASTER_FILES_PATH):
            for file in files:
                if file.endswith(PLASTER_EXTENSION):
                    plaster_files.append(cls(Path(root) / file))

        return plaster_files

    def needs_apply(self) -> bool:
        """Returns True if this plaster file needs to be re-applied.

        The basics of this function is that it checks if a given plaster file
        or its source last change occurred after the last change for
        `.pathcinfo`. If that's the case, then it means something changed in
        these files, since the last time the patch was applied with our
        tooling, which warrent checksum checks for all of them, and at that
        point if any of the checksum values don't match, we do return True.
        """
        target = PlasterTarget.resolve(self.path)
        source_path = target.source_path
        patch_path = target.patch
        patchinfo_path = target.patchinfo

        # Only the plaster file itself is guaranteed to exist here; any
        # of the other files may be missing and that is by itself a
        # reason to re-apply.
        if (
            not patchinfo_path.exists()
            or not patch_path.exists()
            or not source_path.exists()
        ):
            return True

        patchinfo_mtime = patchinfo_path.stat().st_mtime
        plaster_mtime = self.path.stat().st_mtime
        patch_mtime = patch_path.stat().st_mtime
        source_mtime = source_path.stat().st_mtime

        if (
            patchinfo_mtime >= plaster_mtime
            and patchinfo_mtime >= source_mtime
            and patchinfo_mtime >= patch_mtime
        ):
            return False

        try:
            content = patchinfo_path.read_bytes().decode('utf-8')
        except OSError:
            return True

        info = Patchinfo.from_json(content)
        if info is None:
            return True

        return (
            PathChecksumPair(source_path).checksum != info.applies_to.checksum
            or PathChecksumPair(self.path).checksum != info.plaster.checksum
            or PathChecksumPair(patch_path).checksum != info.patch_checksum
        )

    def apply(self, dry_run=False):
        suffix = self.path.suffix.lower()

        info = PatchinfoBuilder(self.path)
        if suffix == '.yaml':
            # Each `substitutions:` key resolves against the target's own
            # namespace, so a rewriter that does not serve this kind of source
            # is already rejected by the time this returns.
            doc = Substitution.from_yaml(
                info.plaster_contents, namespace=_namespace_of_source(self.path)
            )
            if not _is_cxx_source(self.path):
                if doc.blank_macros_for_ast_parsing:
                    raise ValueError(
                        '`blank_macros_for_ast_parsing` is only supported for '
                        f'C++ sources (in {self.path})'
                    )
                if doc.blank_string_adjacent_macros_for_ast_parsing:
                    raise ValueError(
                        '`blank_string_adjacent_macros_for_ast_parsing` is '
                        f'only supported for C++ sources (in {self.path})'
                    )
                if doc.blank_metadata_header_macros:
                    raise ValueError(
                        '`blank_metadata_header_macros` is only supported '
                        f'for C++ sources (in {self.path})'
                    )
        else:
            raise ValueError(f'Unsupported plaster file extension: {suffix}')
        try:
            contents = info.target.repository.read_file(info.source)
        except subprocess.CalledProcessError as e:
            raise OrphanedPlasterError(
                f'Failed to read the source targeted by {self.path} from '
                f'git: {info.source}. The upstream file may have been moved '
                'or deleted'
            ) from e
        errors = []
        blank_for_parse = BlankForParseOptions(
            macros=doc.blank_macros_for_ast_parsing,
            string_adjacent_macros=(
                doc.blank_string_adjacent_macros_for_ast_parsing
            ),
            metadata_header_macros=doc.blank_metadata_header_macros,
        )

        try:
            for substitution in doc.substitutions:
                # Each substitution owns its count validation (per-operation for
                # composed rewriters) and reports any failures; we just attach
                # the file being patched.
                contents, sub_errors = substitution.apply(
                    contents, blank_for_parse=blank_for_parse
                )
                errors.extend(f'{error} in {self.path}' for error in sub_errors)

        except re.error as e:
            errors.append(f'Invalid regex: {e} in {self.path}')

        if errors:
            raise PlasterApplyError(errors)

        has_changed = info.save_source_if_changed(contents, dry_run=dry_run)
        has_changed = info.save_patch_if_changed(dry_run=dry_run) or has_changed
        if dry_run:
            if has_changed:
                raise PlasterFileNeedsRegen(
                    f"Plaster file needs to be reapplied: {self.path}"
                )
        else:
            info.save_patchinfo_if_changed()


def _is_regex(pattern: str) -> bool:
    """schema predicate: True if `pattern` compiles as a regular expression."""
    try:
        re.compile(pattern)
        return True
    except re.error:
        return False


def _is_op_id(op_id: str) -> bool:
    """schema predicate: True if `op_id` is `<known-namespace>.<name>`."""
    prefix, _, name = op_id.partition('.')
    return bool(name) and prefix in _NAMESPACE_BY_NAME


def _placeholders(template: str) -> set[str]:
    """The set of named `{placeholder}` fields referenced in `template`."""
    return {
        name for _, name, _, _ in string.Formatter().parse(template) if name
    }


# An ast-grep metavariable as written in a rule template (`$RETURN_TYPE`). This
# mirrors ast-grep's own grammar rather than imposing a house style: a name it
# does not recognise (`$ret`, `$Ret`) is matched as literal source text, and a
# leading underscore (`$_`, `$_RET`) means non-capturing. Neither can ever back
# a capture, so neither belongs here.
_METAVARIABLE_RE = re.compile(r'\$([A-Z][A-Z0-9_]*)')


def _metavariables(template: str) -> set[str]:
    """The set of named `$METAVARIABLE`s a matcher template binds."""
    return set(_METAVARIABLE_RE.findall(template))


def _is_metavariable(name: str) -> bool:
    """schema predicate: True if `name` is a metavariable name (no `$`)."""
    return bool(re.fullmatch(r'[A-Z][A-Z0-9_]*', name))


def _is_capture_name(name: str) -> bool:
    """schema predicate: True if `name` can be a `{placeholder}` field."""
    return name.isidentifier()


def _candidate_metavariables(candidate: dict) -> list[str]:
    """The metavariables one capture candidate reads (none for a literal)."""
    if 'text' in candidate:
        return [candidate['text']]
    if 'span' in candidate:
        return list(candidate['span'])
    return []


# Reusable leaf schemas.
_NON_EMPTY_STR = schema.And(str, len, error='must be a non-empty string')
_REGEX_STR = schema.And(
    str, _is_regex, error='must be a valid regular expression'
)
_OP_ID = schema.And(
    str,
    _is_op_id,
    error='op id must be "<lang>.<name>" with a known language prefix',
)

# The "result" block of a rewriter op: the node kind it replaces.
_RESULT_SCHEMA = {
    'node': _NON_EMPTY_STR,
}

_METAVARIABLE = schema.And(
    str,
    _is_metavariable,
    error='metavariable must be an upper-case name without its leading "$"',
)

# One way to derive a capture from a match: the text a single metavariable
# matched, the source spanning from the start of the first metavariable to the
# start of the second (for a value no single node covers), or a fixed string
# for code that binds nothing (only useful last in a candidate list).
_SPAN_PAIR = schema.And(
    [_METAVARIABLE],
    lambda pair: len(pair) == 2,
    error='`span` must name exactly two metavariables',
)

_CAPTURE_CANDIDATE = schema.Or(
    {'text': _METAVARIABLE},
    {'span': _SPAN_PAIR},
    {'literal': _NON_EMPTY_STR},
    # No braces in this message: the schema library `.format()`s it.
    error='a capture candidate must have a `text`, `span` or `literal` key',
)

_CAPTURE_NAME = schema.And(
    str, _is_capture_name, error='capture name must be a valid identifier'
)

_CAPTURE_CANDIDATES = schema.And(
    [_CAPTURE_CANDIDATE], len, error='a capture needs at least one candidate'
)

# The "result" block of a matcher op: the node kind each match is, plus the
# values it can hand a rewriter. A capture is an ordered candidate list; the
# first candidate whose metavariables are all bound resolves it.
_MATCHER_RESULT_SCHEMA = {
    'node': _NON_EMPTY_STR,
    schema.Optional('captures'): {_CAPTURE_NAME: _CAPTURE_CANDIDATES},
}

# A matcher op: a templated ast-grep query plus its result shape. Its inputs
# are the template's `{placeholder}`s, inferred rather than declared. `utils`
# are named ast-grep rule bodies the template refers to with `matches:`; they
# are passed through as they are, unformatted.
_MATCHER_SCHEMA = {
    'template': _NON_EMPTY_STR,
    schema.Optional('utils'): {_NON_EMPTY_STR: _NON_EMPTY_STR},
    'result': _MATCHER_RESULT_SCHEMA,
}

# A rewriter op: locates nodes through a matcher op and edits each via a regex
# substitution. `inputs` is its public interface (validated against the
# templates it feeds in `_check_cross_references`); `replace` may name adjacent
# tokens to fold into each rewritten span, which are `{input}`-formatted like
# `replace` itself. `first_match`, when true, rewrites only the first match (in
# source order) and ignores any later ones; `last_match` likewise rewrites only
# the last one, and an op sets one or the other. `capture_overrides` names
# matcher captures the caller may supply directly, as an input of the same
# name: a set one wins and the match is not read for it, an unset one leaves
# the capture to resolve as usual. An input may not otherwise share a capture's
# name, so listing it here is what makes that precedence visible at the spec.
_REWRITER_SCHEMA = {
    'matcher': _NON_EMPTY_STR,
    'inputs': [str],
    schema.Optional('capture_overrides'): [_CAPTURE_NAME],
    schema.Optional('first_match'): bool,
    schema.Optional('last_match'): bool,
    schema.Optional('when_set'): {_NON_EMPTY_STR: _NON_EMPTY_STR},
    'replace': {
        schema.Optional('consume_before'): str,
        schema.Optional('consume_after'): str,
        're_pattern': _REGEX_STR,
        'replace': str,
    },
    'result': _RESULT_SCHEMA,
}

# Regex macros have input fields, and those input fields also require a
# documentation for them.
_REGEX_MACRO_INPUT_SCHEMA = {
    'name': _NON_EMPTY_STR,
    'description': _NON_EMPTY_STR,
}

# A regex macro schema. A regex macro is similar to a substitution, so it has
# the same entries that a regular regex rewriter has.
_REGEX_MACRO_SCHEMA = {
    'description': _NON_EMPTY_STR,
    'inputs': [_REGEX_MACRO_INPUT_SCHEMA],
    schema.Optional('pattern'): _NON_EMPTY_STR,
    schema.Optional('re_pattern'): _NON_EMPTY_STR,
    'replace': str,
    schema.Optional('re_flags'): [str],
}

# One declared input of a `gn_edit` op. `variadic` marks the input a plaster
# may pass a list to (the values being added), which renders as gn's
# space-separated value list; every other input takes a single string.
_GN_EDIT_INPUT_SCHEMA = {
    'name': _NON_EMPTY_STR,
    'description': _NON_EMPTY_STR,
    schema.Optional('variadic'): bool,
}

# A `gn edit` op: the two arguments `gn edit` takes, as templates over the op's
# declared `inputs`. `additive` marks an op that only adds to the build file,
# so an edit that takes anything out of it is refused.
_GN_EDIT_SCHEMA = {
    'description': _NON_EMPTY_STR,
    'inputs': [_GN_EDIT_INPUT_SCHEMA],
    'pattern': _NON_EMPTY_STR,
    'command': _NON_EMPTY_STR,
    schema.Optional('additive'): bool,
}

# Top-level schema for rewriters.pyl.
_REWRITERS_SCHEMA = schema.Schema(
    {
        schema.Optional('ast.matcher'): {
            schema.Optional(_OP_ID): _MATCHER_SCHEMA
        },
        schema.Optional('ast.rewriter'): {
            schema.Optional(_OP_ID): _REWRITER_SCHEMA
        },
        schema.Optional('regex_macro'): {
            schema.Optional(_OP_ID): _REGEX_MACRO_SCHEMA
        },
        schema.Optional('gn_edit'): {schema.Optional(_OP_ID): _GN_EDIT_SCHEMA},
    }
)


class RewritersEval:
    """Loads and schema-validates `rewriters.pyl`.

    The main function of this class is to make sure the file is valid, and to
    provide access to the loaded content. Note the distinction from the
    `Rewriter` op classes above: `Rewriter`/`AllRegexRewriter` are the
    `substitutions:` transforms, while this loads the declarative ast-grep
    matcher/rewriter *specs* those transforms will drive.
    """

    # Process-wide singleton, loaded once from REWRITERS_FILE by load().
    _instance: RewritersEval | None = None

    def __init__(self, content: str, *, source: str = str(REWRITERS_FILE)):
        """Parse and validate `content` (the text of a rewriters.pyl file).

        Raises RewritersSchemaError if the content is not a valid literal or
        does not satisfy the schema. `source` is only used in error messages.
        """
        self._source = source
        data = self._parse(content, source)
        try:
            data = _REWRITERS_SCHEMA.validate(data)
        except schema.SchemaError as e:
            raise RewritersSchemaError(f'{source}: {e}') from e
        self._matchers = data.get('ast.matcher', {})
        self._rewriters = data.get('ast.rewriter', {})
        self._regex_macros = data.get('regex_macro', {})
        self._gn_edits = data.get('gn_edit', {})
        self._check_cross_references()

    @classmethod
    def load(cls) -> RewritersEval:
        """Return the process-wide RewritersEval, reading rewriters.pyl once."""
        if cls._instance is None:
            cls._instance = cls(
                REWRITERS_FILE.read_bytes().decode('utf-8'),
                source=str(REWRITERS_FILE),
            )
        return cls._instance

    # -- access -------------------------------------------------------------

    @property
    def matchers(self) -> MappingProxyType[str, dict]:
        """Read-only mapping of matcher op id -> validated matcher spec."""
        return MappingProxyType(self._matchers)

    @property
    def rewriters(self) -> MappingProxyType[str, dict]:
        """Read-only mapping of rewriter op id -> validated rewriter spec."""
        return MappingProxyType(self._rewriters)

    def matcher(self, op_id: str) -> dict:
        """Return the matcher spec for `op_id`, or raise if it is unknown."""
        try:
            return self._matchers[op_id]
        except KeyError:
            raise RewritersSchemaError(
                f'unknown matcher op: {op_id!r}'
            ) from None

    def rewriter(self, op_id: str) -> dict:
        """Return the rewriter spec for `op_id`, or raise if it is unknown."""
        try:
            return self._rewriters[op_id]
        except KeyError:
            raise RewritersSchemaError(
                f'unknown rewriter op: {op_id!r}'
            ) from None

    @property
    def regex_macros(self) -> MappingProxyType[str, dict]:
        """Read-only mapping of regex macro op id -> validated macro spec."""
        return MappingProxyType(self._regex_macros)

    def regex_macro(self, op_id: str) -> dict:
        """Return the regex macro spec for `op_id`, or raise if unknown."""
        try:
            return self._regex_macros[op_id]
        except KeyError:
            raise RewritersSchemaError(
                f'unknown regex macro op: {op_id!r}'
            ) from None

    @property
    def gn_edits(self) -> MappingProxyType[str, dict]:
        """Read-only mapping of gn edit op id -> validated op spec."""
        return MappingProxyType(self._gn_edits)

    def gn_edit(self, op_id: str) -> dict:
        """Return the gn edit spec for `op_id`, or raise if it is unknown."""
        try:
            return self._gn_edits[op_id]
        except KeyError:
            raise RewritersSchemaError(
                f'unknown gn edit op: {op_id!r}'
            ) from None

    @classmethod
    def language_of(cls, op_id: str) -> str:
        """Return the ast-grep language id for `op_id`'s namespace.

        This function is use to determine which grammar to request from
        `ast-grep`, however by the time exection has reached this point, it is
        assumed that namespace resolution already took place, so there should be
        a value always.
        """
        prefix = op_id.split('.', 1)[0]
        try:
            language = _NAMESPACE_BY_NAME[prefix].ast_grep_language
        except KeyError:
            raise RewritersSchemaError(
                f'op {op_id!r} has unknown namespace prefix {prefix!r}; '
                f'known namespaces: {sorted(_NAMESPACE_BY_NAME)}'
            ) from None
        if language is None:
            raise RewritersSchemaError(
                f'op {op_id!r} is in the {prefix!r} namespace, which names no '
                f'grammar to parse with'
            )
        return language

    # -- validation ---------------------------------------------------------

    @staticmethod
    def _parse(content: str, source: str) -> object:
        """Evaluate `content` as a Python literal (shape is checked later)."""
        try:
            return ast.literal_eval(content)
        except (ValueError, SyntaxError, TypeError) as e:
            raise RewritersSchemaError(
                f'{source}: not a valid Python literal: {e}'
            ) from e

    def _check_cross_references(self) -> None:
        """Validate rules that span records, which schema cannot express."""

        # An ast op has to sit in a namespace `ast-grep` can parse. The schema
        # only checks the namespace is *known*, however it is necessary to also
        # check that a particular ast-based entries are using a known namespace
        # with a known supported grammar by ast-grep.
        for category, ops in (
            ('matcher', self._matchers),
            ('rewriter', self._rewriters),
        ):
            for op_id in ops:
                namespace = op_id.split('.', 1)[0]
                if _NAMESPACE_BY_NAME[namespace].ast_grep_language is None:
                    raise RewritersSchemaError(
                        f'{self._source}: ast {category} {op_id!r} is in the '
                        f'{namespace!r} namespace, which names no grammar to '
                        f'parse with; only text ops (regex_macro) can live '
                        f'there'
                    )

        # A gn edit op drives the `gn` binary to edit an upstream `gn` file.
        for op_id in self._gn_edits:
            namespace = op_id.split('.', 1)[0]
            if namespace != _GN_NAMESPACE:
                raise RewritersSchemaError(
                    f'{self._source}: gn edit op {op_id!r} cannot be used in '
                    f'the {namespace!r} namespace. They can only be used in '
                    f'the {_GN_NAMESPACE!r} namespace.'
                )

        # Every other rule is per-op, and each checker below documents the
        # one it enforces.
        for op_id, spec in self._matchers.items():
            self._check_matcher_captures(op_id, spec)
        for op_id, spec in self._rewriters.items():
            self._check_rewriter_interface(op_id, spec)
        for op_id, spec in self._regex_macros.items():
            self._check_regex_macro_interface(op_id, spec)
        for op_id, spec in self._gn_edits.items():
            self._check_gn_edit_interface(op_id, spec)

    def _check_matcher_captures(self, op_id: str, spec: dict) -> None:
        """Every metavariable a capture reads must be bound by the template."""
        bound = _metavariables(spec['template'])
        for name, candidates in spec['result'].get('captures', {}).items():
            read = {
                metavariable
                for candidate in candidates
                for metavariable in _candidate_metavariables(candidate)
            }
            unbound = sorted(read - bound)
            if unbound:
                raise RewritersSchemaError(
                    f'{self._source}: matcher {op_id!r} capture {name!r} '
                    f'reads metavariable(s) its template never binds: '
                    f'{", ".join("$" + m for m in unbound)}'
                )

    def _check_rewriter_interface(self, op_id: str, spec: dict) -> None:
        """A rewriter's matcher, result node, `inputs` and `capture_overrides`
        must all line up."""
        ref = spec['matcher']
        if ref not in self._matchers:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} references unknown '
                f'matcher {ref!r}'
            )
        if spec.get('first_match') and spec.get('last_match'):
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} sets both `first_match` '
                f'and `last_match`'
            )
        matcher = self._matchers[ref]
        matcher_node = matcher['result']['node']
        if spec['result']['node'] != matcher_node:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} result node '
                f'{spec["result"]["node"]!r} does not match matcher '
                f'{ref!r} node {matcher_node!r}'
            )

        declared = set(spec['inputs'])
        captures = set(matcher['result'].get('captures', {}))
        overrides = set(spec.get('capture_overrides', []))
        shadowed = sorted(declared & captures)
        if shadowed:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} declares input(s) '
                f'that shadow matcher {ref!r} capture(s): '
                f'{", ".join(shadowed)}; list them in `capture_overrides` to '
                f'let a caller-supplied value win instead'
            )

        when_set = spec.get('when_set', {})
        undeclared_optional = sorted(set(when_set) - declared)
        if undeclared_optional:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} marks undeclared '
                f'input(s) optional in `when_set`: '
                f'{", ".join(undeclared_optional)}'
            )

        replace = spec['replace']
        templates = [
            matcher['template'],
            replace['replace'],
            replace.get('consume_before', ''),
            replace.get('consume_after', ''),
            *when_set.values(),
        ]
        used = set().union(*map(_placeholders, templates))
        undeclared = sorted(used - declared - captures)
        if undeclared:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} templates use '
                f'undeclared input(s): {", ".join(undeclared)}'
            )
        unused = sorted(declared - used)
        if unused:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} declares input(s) '
                f'never used in its templates: {", ".join(unused)}'
            )

        # An override stands in for a capture the templates render, so one
        # naming anything else is a value no caller could ever supply.
        unknown_overrides = sorted(overrides - captures)
        if unknown_overrides:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} overrides capture(s) '
                f'matcher {ref!r} does not produce: '
                f'{", ".join(unknown_overrides)}'
            )
        unused_overrides = sorted(overrides - used)
        if unused_overrides:
            raise RewritersSchemaError(
                f'{self._source}: rewriter {op_id!r} overrides capture(s) '
                f'never used in its templates: '
                f'{", ".join(unused_overrides)}'
            )

    def _check_regex_macro_interface(self, op_id: str, spec: dict) -> None:
        """A regex macro's `pattern`/`replace` fields and declared `inputs`
        must line up.

        The macro must pick exactly one of `pattern`/`re_pattern` (the same
        mutual exclusivity `AllRegexRewriter.parse` enforces for a plain
        `regex:` block) and name only real `re` flags. Each `inputs` entry's
        `name` must be unique, and the set of names must be exactly the union of
        `{placeholder}`s used across the active pattern field and `replace`,
        so the macro's advertised interface never drifts from what it
        actually consumes or leaves an input undocumented.
        """
        has_pattern = 'pattern' in spec
        has_re_pattern = 're_pattern' in spec
        if has_pattern == has_re_pattern:
            raise RewritersSchemaError(
                f'{self._source}: regex macro {op_id!r} must specify exactly '
                f'one of `pattern` or `re_pattern`'
            )
        for flag in spec.get('re_flags', []):
            if not _is_valid_re_flag_name(flag):
                raise RewritersSchemaError(
                    f'{self._source}: regex macro {op_id!r} has an invalid '
                    f're_flags entry: {flag!r}'
                )

        names = [entry['name'] for entry in spec['inputs']]
        duplicates = sorted({name for name in names if names.count(name) > 1})
        if duplicates:
            raise RewritersSchemaError(
                f'{self._source}: regex macro {op_id!r} declares duplicate '
                f'input name(s): {", ".join(duplicates)}'
            )

        declared = set(names)
        used = _placeholders(spec.get('pattern', spec.get('re_pattern')))
        used |= _placeholders(spec['replace'])

        undeclared = sorted(used - declared)
        if undeclared:
            raise RewritersSchemaError(
                f'{self._source}: regex macro {op_id!r} templates use '
                f'undeclared input(s): {", ".join(undeclared)}'
            )
        unused = sorted(declared - used)
        if unused:
            raise RewritersSchemaError(
                f'{self._source}: regex macro {op_id!r} declares input(s) '
                f'never used in its templates: {", ".join(unused)}'
            )

    def _check_gn_edit_interface(self, op_id: str, spec: dict) -> None:
        """Checks a gn edit op's `pattern`/`command` and declared `inputs`.

        `inputs` entry's `name` must be unique, and the set of names are exactly
        the union of the `{placeholder}`s the templates use, so the op's
        advertised interface matches what is passed to `gn edit`.
        """
        names = [entry['name'] for entry in spec['inputs']]
        duplicates = sorted({name for name in names if names.count(name) > 1})
        if duplicates:
            raise RewritersSchemaError(
                f'{self._source}: gn edit op {op_id!r} declares duplicate '
                f'input name(s): {", ".join(duplicates)}'
            )

        declared = set(names)
        used = _placeholders(spec['pattern']) | _placeholders(spec['command'])

        undeclared = sorted(used - declared)
        if undeclared:
            raise RewritersSchemaError(
                f'{self._source}: gn edit op {op_id!r} templates use '
                f'undeclared input(s): {", ".join(undeclared)}'
            )
        unused = sorted(declared - used)
        if unused:
            raise RewritersSchemaError(
                f'{self._source}: gn edit op {op_id!r} declares input(s) '
                f'never used in its templates: {", ".join(unused)}'
            )


def _ast_grep_platform_dir() -> str:
    """Host-OS token in ast-grep's per-platform dir name (`ast-grep-<os>`).

    Mirrors `_platform_dir()` in third_party/ast-grep/build_ast_grep.py.
    """
    if sys.platform == 'darwin':
        return 'mac_arm64' if platform.machine() == 'arm64' else 'mac'
    if sys.platform == 'win32':
        return 'win'
    return 'linux'


# Path to the ast-grep binary provisioned under brave/third_party/ast-grep.
_AST_GREP_EXE = '.exe' if sys.platform == 'win32' else ''
_AST_GREP_PLATFORM_DIR = (
    Path(__file__).resolve().parents[2]
    / 'third_party'
    / 'ast-grep'
    / f'ast-grep-{_ast_grep_platform_dir()}'
)
AST_GREP_BIN = _AST_GREP_PLATFORM_DIR / 'bin' / f'ast-grep{_AST_GREP_EXE}'

# The `sgconfig.yml` registering the `gn` custom-language grammar.
AST_GREP_SGCONFIG = _AST_GREP_PLATFORM_DIR / 'sgconfig.yml'


class AstGrepError(PlasterError):
    """Raised when the ast-grep binary fails to run a rule."""


class AstCaptureError(PlasterError):
    """Raised when a rewriter needs a capture the matched code cannot supply.

    Not a spec error: the matcher legitimately matched, but none of the
    capture's candidates resolved for *this* node -- e.g. asking for the return
    type of a constructor.
    """


@dataclass(frozen=True)
class AstMatch:
    """The byte range of a single ast-grep match within the scanned source.

    `start` is the match's byte offset and `length` its size in bytes; `end`
    is the exclusive offset one past it. The matched text is not stored -- read
    it back from the source (`source[start:end]`) so the bytes have a single
    source of truth, regardless of multi-byte content upstream.

    `metavars` holds the same for each `$NAME` the rule bound, as
    `name -> (start, end)`. Ranges rather than text for the same reason, and
    because a capture may be derived from the span *between* two of them.
    Metavariables under an unmatched `any:` branch are simply absent.
    """

    start: int
    length: int
    metavars: dict[str, tuple[int, int]] = field(default_factory=dict)

    @property
    def end(self) -> int:
        """Exclusive byte offset one past the match (`start + length`)."""
        return self.start + self.length


def _indent_yaml(text: str, spaces: int = 2) -> str:
    """Indent every non-blank line of `text` by `spaces`, for nesting YAML."""
    pad = ' ' * spaces
    return '\n'.join(
        pad + line if line.strip() else line for line in text.splitlines()
    )


def _indent_code(text: str, spaces: int) -> str:
    """Indent `code` to a member level and escape it for a `re.sub` replacement.

    A member-level rewriter splices `code` into an ast-grep op's `re.sub`
    replacement, so it is indented to the target column and its backslashes are
    doubled (a backslash is special in a replacement string).
    """
    return _indent_yaml(text, spaces).replace('\\', '\\\\')


def _spliced_capture(raw: bytes) -> str:
    """Normalise captured source for splicing into a `re.sub` replacement.

    A capture is spliced into generated code as a single expression, so runs of
    whitespace, which a span crossing a multi-line signature will contain, and
    collapse to single spaces. Backslashes are doubled last, since a backslash
    is special in a replacement string.
    """
    return ' '.join(raw.decode('utf-8').split()).replace('\\', '\\\\')


def _leading_indent(source: bytes, pos: int) -> str:
    """The leading whitespace of the line containing byte offset `pos`.

    Used to anchor an insertion to the real indentation of a class member,
    keyword or brace, rather than assuming the top-level column.
    """
    line_start = source.rfind(b'\n', 0, pos) + 1
    line = source[line_start:pos]
    return line[: len(line) - len(line.lstrip(b' \t'))].decode('utf-8')


def run_ast_grep(
    *,
    language: str,
    rule_body: str,
    source: str,
    utils: Mapping[str, str] | None = None,
) -> list[AstMatch]:
    """Run an ast-grep rule against in-memory source and return its matches.

    This function is the main entrypoint for the ast-grep binary invocation.

    `rule_body` is an ast-grep YAML rule body (the part under `rule:`), and
    `utils` the named rule bodies it may refer to with `matches:`. Source is fed
    over stdin with an explicit `--lang`. The reported offsets are into
    `source`'s UTF-8 bytes, regardless of how stdin is encoded.
    """
    doc = f'id: plaster\nlanguage: {language}\n'
    if utils:
        doc += 'utils:\n' + ''.join(
            f'  {name}:\n{_indent_yaml(body, 4)}\n'
            for name, body in utils.items()
        )
    doc += 'rule:\n' + _indent_yaml(rule_body)
    # Route through terminal.run for consistent logging / infra keep-alive,
    # like the rest of plaster's subprocess use. It runs with check=True, so a
    # non-zero exit (e.g. a bad rule) raises CalledProcessError.
    try:
        result = terminal.run(
            [
                AST_GREP_BIN,
                'scan',
                '--stdin',
                '--inline-rules',
                doc,
                '--config',
                AST_GREP_SGCONFIG,
                '--json=stream',
            ],
            stdin=source,
        )
    except subprocess.CalledProcessError as e:
        raise AstGrepError(
            f'ast-grep failed ({e.returncode}): {(e.stderr or "").strip()}'
        ) from e

    matches = []
    for line in result.stdout.splitlines():
        if not line.strip():
            continue
        obj = json.loads(line)
        span = obj['range']['byteOffset']
        # Only `single` metavariables are read: a `$$$MULTI` binds a node list
        # with no single range, and `transformed` is an ast-grep-side rewrite
        # feature plaster does not use.
        metavars = {
            name: (
                var['range']['byteOffset']['start'],
                var['range']['byteOffset']['end'],
            )
            for name, var in obj.get('metaVariables', {})
            .get('single', {})
            .items()
        }
        matches.append(
            AstMatch(
                start=span['start'],
                length=span['end'] - span['start'],
                metavars=metavars,
            )
        )
    return matches


class CxxMacrosEraser:
    """Blanks C++ macros that confuse `ast-grep`.

    Every substitution replaces characters in place, so byte offsets into the
    original source stay valid.

    There are two types of erasure done in this class. The common macros one
    (e.g #if, #endif, FOO_EXPORT), which is less controversial, and then the
    more targeted erasure of macros that are adjacent to string literals, which
    should be used sparingly. The metadata-header pass goes further and keeps
    identifiers as literal, unmoved text, so a later op like `rename_class`
    can still find and rename them there.
    """

    @dataclass(frozen=True)
    class _OpaqueSpan:
        """A byte range to copy through untouched."""

        start: int
        end: int
        text: str

    # `class MODULES_EXPORT Foo`: tree-sitter reads the macro as the name.
    _EXPORT_MACRO_RE = re.compile(
        r'(\b(?:class|struct)\s+)'
        r'([A-Z][A-Z0-9_]*_EXPORT(?:\s*\([^()]*\))?)'
        r'(\s+[A-Za-z_])'
    )

    # `#if`/`#ifdef`/.../`#endif`: no grammar node in e.g. a base-specifier
    # list.
    _CXX_CONDITIONAL_RE = re.compile(
        r'(?m)^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif|else|endif)\b.*$'
    )

    # Any directive line. `#define FOO "bar"` has the same shape as the
    # macro-adjacent-string regexes below but isn't one so we skip them in
    # `_blank_outside_opaque_spans`.
    _CXX_DIRECTIVE_LINE_RE = re.compile(r'(?m)^[ \t]*#.*$')

    # Raw string literal, matched by its real delimiter-based close so an
    # embedded `"` isn't mistaken for it. These are also skipped in
    # `_blank_outside_opaque_spans`.
    _CXX_RAW_STRING_RE = re.compile(
        r'(?:u8|u|U|L)?R"([^"\\()\s]{0,16})\(.*?\)\1"', re.DOTALL
    )

    # Plain string literal. This regex excludes encoding-prefixed forms
    # (`u8"..."`), which this idiom doesn't use and raw strings already need
    # separate handling for.
    _CXX_STRING_LIT = r'(?<![A-Za-z0-9_])"(?:[^"\\]|\\.)*"'

    # Bare identifier with an optional single-level call, e.g. `FOO(BAR)`.
    _CXX_MACRO_TOKEN = r'[A-Za-z_]\w*(?:\([^()]*\))?'

    # `"Skia/" STRINGIZE(SK_MILESTONE)`: only valid once macros that expand to
    # (or stringize into) a string literal have run.
    _CXX_MACRO_AFTER_STRING_RE = re.compile(
        f'({_CXX_STRING_LIT})([ \\t]+)({_CXX_MACRO_TOKEN})'
    )
    _CXX_MACRO_BEFORE_STRING_RE = re.compile(
        f'({_CXX_MACRO_TOKEN})([ \\t]+)({_CXX_STRING_LIT})'
    )

    # `METADATA_HEADER(Foo, views::View)`: a bare macro call with no trailing
    # `;`, sitting directly in a class body where only a declaration is valid.
    _METADATA_HEADER_RE = re.compile(
        r'METADATA_HEADER\(\s*([\w:]+)\s*(?:,\s*([\w:]+)\s*)?\)'
    )

    # `BEGIN_METADATA(Foo, views::View)` ... `END_METADATA`: the same problem
    # at namespace scope, usually with property-registration macro calls
    # (e.g. `ADD_PROPERTY_METADATA(...)`) in between. Those inner calls are
    # blanked wholesale rather than parsed, since nothing else in plaster ever
    # needs to match them.
    _BEGIN_METADATA_RE = re.compile(
        r'BEGIN_METADATA\(\s*([\w:]+)\s*(?:,\s*([\w:]+)\s*)?\)(.*?)'
        r'END_METADATA',
        re.DOTALL,
    )

    def __init__(self, blank_for_parse: BlankForParseOptions):
        self._blank_for_parse = blank_for_parse

    def erase(self, source: str) -> str:
        """Blank the constructs `self._blank_for_parse` enables."""
        if self._blank_for_parse.macros:
            source = self._EXPORT_MACRO_RE.sub(
                lambda m: m.group(1) + ' ' * len(m.group(2)) + m.group(3),
                source,
            )
            source = self._CXX_CONDITIONAL_RE.sub(
                lambda line: ' ' * len(line.group(0)), source
            )
        if self._blank_for_parse.string_adjacent_macros:
            source = self._blank_outside_opaque_spans(
                source,
                self._CXX_MACRO_AFTER_STRING_RE,
                lambda m: m.group(1) + m.group(2) + ' ' * len(m.group(3)),
            )
            source = self._blank_outside_opaque_spans(
                source,
                self._CXX_MACRO_BEFORE_STRING_RE,
                lambda m: ' ' * len(m.group(1)) + m.group(2) + m.group(3),
            )
        if self._blank_for_parse.metadata_header_macros:
            source = self._METADATA_HEADER_RE.sub(
                self._blank_metadata_header, source
            )
            source = self._BEGIN_METADATA_RE.sub(
                self._blank_begin_metadata, source
            )
        return source

    @staticmethod
    def _metadata_header_using_decl(match: re.Match) -> tuple[str, int]:
        """Builds `using name[,base]` (no trailing `;`) from `match`'s `name`/
        `base` groups, padded so each keeps its original byte offset.

        Returns the declaration text and the offset (relative to the match
        start) where it ends, so callers with trailing content of their own
        (`_BEGIN_METADATA_RE`'s property-macro block) know where to resume.
        """
        name, base = match.group(1), match.group(2)
        prefix = 'using '.ljust(match.start(1) - match.start(0))
        if base is None:
            return prefix + name, match.end(1) - match.start(0)
        middle = ','.ljust(match.start(2) - match.end(1))
        return prefix + name + middle + base, match.end(2) - match.start(0)

    @classmethod
    def _blank_metadata_header(cls, match: re.Match) -> str:
        decl, decl_end = cls._metadata_header_using_decl(match)
        return decl + ';'.ljust(len(match.group(0)) - decl_end)

    @classmethod
    def _blank_begin_metadata(cls, match: re.Match) -> str:
        decl, decl_end = cls._metadata_header_using_decl(match)
        header_len = match.start(3) - match.start(0)
        header = decl + ';'.ljust(header_len - decl_end)
        blanked_middle = re.sub(r'[^\n]', ' ', match.group(3))
        return header + blanked_middle + ' ' * len('END_METADATA')

    def _blank_outside_opaque_spans(
        self, source: str, pattern: re.Pattern, repl: Callable[[re.Match], str]
    ) -> str:
        """Apply `pattern.sub(repl, ...)`, skipping directive lines and raw strings."""
        spans = sorted(
            (
                self._OpaqueSpan(m.start(), m.end(), m.group(0))
                for m in itertools.chain(
                    self._CXX_DIRECTIVE_LINE_RE.finditer(source),
                    self._CXX_RAW_STRING_RE.finditer(source),
                )
            ),
            key=lambda span: span.start,
        )
        pieces = []
        pos = 0
        for span in spans:
            if span.start < pos:
                continue  # Overlaps a span already copied.
            pieces.append(pattern.sub(repl, source[pos : span.start]))
            pieces.append(span.text)
            pos = span.end
        pieces.append(pattern.sub(repl, source[pos:]))
        return ''.join(pieces)


class AstRewriter:
    """Applies ast-grep rewriter ops to the contents of a single file.

    Constructed with an already-parsed `RewritersEval` and the target file's
    contents. `run` executes one bound `Operation` over the current contents,
    mutating them in place and returning how many places changed; call it
    repeatedly to accumulate edits. The engine is fully self-contained: an op's
    matcher, replacement, and any adjacent tokens to consume all come from the
    op spec, so the `Rewriter` classes that drive it only choose which
    operations to run.
    """

    def __init__(
        self,
        rewriters: RewritersEval,
        content: str,
        *,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ):
        self._rewriters = rewriters
        self._source = content
        # None when no pass is enabled, so `query` has nothing to run.
        self._macros_eraser = (
            CxxMacrosEraser(blank_for_parse) if blank_for_parse else None
        )

    @property
    def content(self) -> str:
        """The current file contents, reflecting every applied rewrite."""
        return self._source

    def query(self, matcher_id: str, inputs: dict[str, str]) -> list[AstMatch]:
        """Run a matcher without requiring an edit operation."""
        matcher = self._rewriters.matcher(matcher_id)
        language = self._rewriters.language_of(matcher_id)
        rule_body = matcher['template'].format(**inputs)

        source_for_parse = self._source
        if self._macros_eraser is not None:
            source_for_parse = self._macros_eraser.erase(self._source)
        return run_ast_grep(
            language=language,
            rule_body=rule_body,
            source=source_for_parse,
            utils=matcher.get('utils'),
        )

    def matches(self, op: Operation) -> list[AstMatch]:
        """Every match for `op`'s matcher, in source order. Does not mutate.

        For a caller that has to know how many nodes an op would rewrite
        before it runs, rather than reading the count back afterwards.
        """
        rewriter = self._rewriters.rewriter(op.op_id)
        return self.query(rewriter['matcher'], op.inputs)

    def first_match(self, op: Operation) -> AstMatch | None:
        """The first match for `op`'s matcher, or None. Does not mutate content.

        Parse-normalisation preserves byte offsets, so a caller can read the
        real source (e.g. to derive an insertion's indentation) at the returned
        offsets before running the op.
        """
        matches = self.matches(op)
        return matches[0] if matches else None

    def _resolve_captures(
        self, matcher: dict, match: AstMatch, needed: set[str], op_id: str
    ) -> dict[str, str]:
        """The matcher captures in `needed`, resolved against one match.

        Each capture is an ordered candidate list. The first whose
        metavariables are all bound (and which yields a non-empty value) wins,
        so a value upstream can spell several ways stays one `{placeholder}`.
        Text is read from the real source rather than the parse-normalised
        copy, since blanking preserves offsets but not content.

        A `span` takes everything between the two metavariables' *start*
        offsets, so whatever separates them lands in the value: it reads the
        text a node pair brackets rather than any one node's own extent. The
        second metavariable therefore has to be the token right after the
        wanted text (trailing whitespace is collapsed away, but a comment
        sitting in the gap would be kept).
        """
        captures = matcher['result'].get('captures', {})
        source = self._source.encode('utf-8')
        values = {}
        for name in sorted(needed):
            for candidate in captures[name]:
                if 'literal' in candidate:
                    # Escaped like any other value: the engine owns splicing
                    # into the `re.sub` replacement, not the spec author.
                    values[name] = candidate['literal'].replace('\\', '\\\\')
                    break
                if 'text' in candidate:
                    span = match.metavars.get(candidate['text'])
                    if span is None:
                        continue
                    start, end = span
                else:
                    head, tail = candidate['span']
                    first, last = (
                        match.metavars.get(head),
                        match.metavars.get(tail),
                    )
                    if first is None or last is None:
                        continue
                    if first[0] > last[0]:
                        # Both bound but in the wrong order: the span would run
                        # backwards. Where the grammar binds both, their order
                        # is fixed, so this is the spec listing them the wrong
                        # way round -- not a shape the next candidate covers.
                        raise AstCaptureError(
                            f'{op_id}: capture `{name}` spans ${head} to '
                            f'${tail}, but ${tail} comes first in the source; '
                            f'the candidate lists them in the wrong order'
                        )
                    start, end = first[0], last[0]
                value = _spliced_capture(source[start:end])
                if not value:
                    continue
                values[name] = value
                break
            else:
                line = source[: match.start].count(b'\n') + 1
                bound = ', '.join(
                    '$' + metavariable
                    for metavariable in sorted(match.metavars)
                )
                raise AstCaptureError(
                    f'{op_id}: cannot resolve `{name}` for the match at line '
                    f'{line}; no candidate applies to this code (bound '
                    f'metavariables: {bound or "none"})'
                )
        return values

    @staticmethod
    def _captures_needed(
        rewriter: dict, matcher: dict, op: Operation
    ) -> set[str]:
        """Which of the matcher's captures `op`'s templates actually read.

        An unset optional input's `when_set` template never renders, so nothing
        it reads is needed. A capture the op lists in `capture_overrides` is
        not needed either once the op supplies a value for it: the input fills
        the placeholder, so there is nothing left to read off the match (and no
        way for a match that cannot resolve it to fail). Inputs are fixed for
        the whole op, so which templates render is settled once rather than per
        match.
        """
        replace = rewriter['replace']
        when_set = rewriter.get('when_set', {})
        rendered = [
            replace['replace'],
            replace.get('consume_before', ''),
            replace.get('consume_after', ''),
            *(
                template
                for name, template in when_set.items()
                if op.inputs.get(name)
            ),
        ]
        used = set().union(*map(_placeholders, rendered))
        overridden = {
            name
            for name in rewriter.get('capture_overrides', [])
            if op.inputs.get(name)
        }
        needed = used & matcher['result'].get('captures', {}).keys()
        return needed - overridden

    def _values_for(
        self,
        rewriter: dict,
        matcher: dict,
        match: AstMatch,
        op: Operation,
        needed: set[str],
    ) -> dict[str, str]:
        """Everything one match's templates render with: inputs and captures.

        An optional input renders through its `when_set` template, or as
        nothing when unset. Every such template sees the same unexpanded
        values, so one optional input cannot depend on another's expansion.

        A capture resolved off the match wins over a same-named input, which
        is what makes `capture_overrides` work: `needed` already drops a
        capture the op overrode, so the input's value is the one left standing.
        """
        values = op.inputs | self._resolve_captures(
            matcher, match, needed, op.op_id
        )
        return values | {
            name: (template.format(**values) if values.get(name) else '')
            for name, template in rewriter.get('when_set', {}).items()
        }

    def run(self, op: Operation) -> int:
        """Run one bound `Operation`, mutate content, return the change count.

        Locates nodes via the op's matcher template, applies the op's `replace`
        regex substitution (with `op.inputs`, plus any matcher captures the
        templates name, filled into the replacement template) to each matched
        node, and splices the results back into the held contents from the end
        so earlier byte offsets stay valid. Returns the total number of
        substitutions made.

        An op's `replace` may name `consume_before` / `consume_after` tokens
        (formatted the same way) that sit immediately before / after
        each matched node; they are folded into the rewritten span when the node
        kind stops short of an adjacent token (e.g. the `:` after an
        access_specifier, or the space before a `final` specifier). An op that
        sets `first_match` rewrites only the first match (in source order),
        leaving any later matches untouched, and one that sets `last_match`
        only the last.
        """
        rewriter = self._rewriters.rewriter(op.op_id)
        matcher = self._rewriters.matcher(rewriter['matcher'])
        matches = self.matches(op)
        if rewriter.get('first_match'):
            matches = matches[:1]
        elif rewriter.get('last_match'):
            matches = matches[-1:]

        replace = rewriter['replace']
        pattern = replace['re_pattern']
        needed = self._captures_needed(rewriter, matcher, op)

        source = self._source.encode('utf-8')
        edits = []
        total = 0
        for match in matches:
            values = self._values_for(rewriter, matcher, match, op, needed)
            replacement = replace['replace'].format(**values)
            before = (
                replace.get('consume_before', '')
                .format(**values)
                .encode('utf-8')
            )
            after = (
                replace.get('consume_after', '')
                .format(**values)
                .encode('utf-8')
            )
            start = match.start - len(before)
            end = match.end + len(after)
            if (before and source[start : match.start] != before) or (
                after and source[match.end : end] != after
            ):
                # An assumed adjacent token isn't there; skip rather than
                # corrupt. The caller's count check will flag the shortfall.
                continue
            text = source[match.start : match.end].decode('utf-8')
            new_text, changes = re.subn(pattern, replacement, text)
            if changes:
                edits.append((start, end, new_text))
                total += changes

        # Match offsets are into the source's UTF-8 bytes, so splice on bytes.
        # Apply from the end so each splice leaves earlier offsets unchanged.
        for start, end, new_text in sorted(edits, reverse=True):
            source = source[:start] + new_text.encode('utf-8') + source[end:]
        self._source = source.decode('utf-8')
        return total


def _check_declared_inputs(
    op_id: str, *, declared: frozenset[str], provided: frozenset[str]
) -> None:
    """Raise unless `provided` is exactly the inputs `op_id` declares.

    Shared by the declarative backends, whose ops render templates over a
    declared interface and so cannot render at all with an input missing, nor
    silently ignore one that was never declared.
    """
    if provided == declared:
        return
    problems = []
    missing = sorted(declared - provided)
    if missing:
        problems.append(f'missing input(s): {", ".join(missing)}')
    unknown = sorted(provided - declared)
    if unknown:
        problems.append(f'unknown input(s): {", ".join(unknown)}')
    raise ValueError(f'{op_id}: ' + '; '.join(problems))


class RegexMacroEngine:
    """Applies named `regex_macro` ops (from `rewriters.pyl`) to file contents.

    Similar to `AstRewriter` this type is constructed with `RewritersEval`, but
    it is dedicated to handle regex macros.
    """

    def __init__(self, rewriters: RewritersEval, content: str):
        self._rewriters = rewriters
        self._source = content

    @property
    def content(self) -> str:
        """The current file contents, reflecting every applied rewrite."""
        return self._source

    def run(self, op_id: str, inputs: dict[str, str]) -> int:
        """Run one regex macro, mutate content, return the change count.

        `inputs` must supply exactly the op's declared `inputs`, no more and
        no fewer. `pattern` (escaped) or `re_pattern`, and `replace`, are
        rendered with `inputs` via `str.format` before being handed to
        `re.subn`, so the macro's own backreferences (`\\1`) reach `re.subn`
        untouched. `re_pattern` gets each input escaped first though to avoid
        confusion, and `replace` gets each input's backslashes escaped, so an
        input is inserted verbatim rather than read as a regex escape.
        """
        spec = self._rewriters.regex_macro(op_id)
        declared = frozenset(entry['name'] for entry in spec['inputs'])
        _check_declared_inputs(
            op_id, declared=declared, provided=frozenset(inputs)
        )

        re_pattern = spec.get('re_pattern')
        if re_pattern is not None:
            escaped_inputs = {
                key: re.escape(value) for key, value in inputs.items()
            }
            pattern = re_pattern.format(**escaped_inputs)
        else:
            pattern = re.escape(spec['pattern'].format(**inputs))
        replace = spec['replace'].format(
            **{
                key: value.replace('\\', '\\\\')
                for key, value in inputs.items()
            }
        )
        flags = _parse_re_flags(spec.get('re_flags', []), op_id)
        self._source, matches = re.subn(
            pattern, replace, self._source, flags=flags
        )
        return matches


class RegexMacro(Rewriter):
    """Applies a named `regex_macro` op (declared in `rewriters.pyl`) as a
    substitution.

    Every `regex_macro` op gets a `RegexMacro` subclass generated automatically
    from its `rewriters.pyl` spec (see `_generated_rewriters`), carrying only
    the per-op `NAME` (the `substitutions:` key that selects it), `OP_ID`, and
    the `SUMMARY`/ `HELP` `plaster --help` renders.

    Behaviour validating a body's keys against the op's declared `inputs`, and
    applying it via `RegexMacroEngine` lives in this class.
    """

    # Set on the generated subclass (see `_generated_rewriters`): the
    # `rewriters.pyl` op id this resolves to (e.g.
    # `cxx.set_feature_flag_default_state`).
    OP_ID: ClassVar[str] = ''

    def __init__(self, inputs: dict[str, str]):
        self._inputs = inputs

    @classmethod
    def namespace(cls) -> str:
        """The `<ns>.` prefix of the op (e.g. `cxx`)."""
        return cls.OP_ID.split('.', 1)[0]

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del description  # Only the count matters for the regex diagnostic.
        del (
            blank_for_parse
        )  # Regex macros run over plain text; nothing to relax.
        engine = RegexMacroEngine(RewritersEval.load(), contents)
        matches = engine.run(self.OP_ID, self._inputs)
        error = MatchExpectation.from_count(count).error_for(matches)
        return engine.content, [error] if error else []

    @classmethod
    def parse(cls, body: object, *, description: str) -> RegexMacro:
        """Validate a `<macro-name>:` body against the op's declared `inputs`."""
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        keys = frozenset(
            entry['name']
            for entry in RewritersEval.load().regex_macro(cls.OP_ID)['inputs']
        )
        unknown = sorted(set(body) - keys)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(keys - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )
        for key in sorted(keys):
            if not isinstance(body[key], str):
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a string (in "{description}")'
                )
        return cls({key: body[key] for key in keys})


# TODO(https://brave.dev/b/58378): `gn edit` needs a newer gn than the one in
# the current tag, so so package.json is overriding it, but the override must be
# removed once cr154 is merged.
GN_BIN = 'gn'

# The path `gn` is run at, to make sure the depot_tools shim resolves to the
# correct `gn`.
_BRAVE_CORE_DIR = Path(__file__).resolve().parents[2]


class GnEditError(PlasterError):
    """Raised when the gn binary fails to run an edit command."""


def _quote_for_gn_command(value: str) -> str:
    """Quote one value for the command string `gn edit` tokenises itself.

    `gn edit` takes its subcommand and that subcommand's values as a single
    argument, which it splits with `std::quoted`. A value carrying whitespace
    or a quote therefore has to arrive already quoted and escaped the way
    `std::quoted` expects, rather than relying on argv splitting.
    """
    if not value:
        return '""'
    if not any(character in value for character in ' \t\n"\\'):
        return value
    escaped = value.replace('\\', '\\\\').replace('"', '\\"')
    return f'"{escaped}"'


@dataclass(frozen=True)
class GnEditOutcome:
    """What one `gn edit` invocation did to a build file."""

    # The build file text after the edit.
    contents: str

    # True when gn rewrote the file. gn edits are idempotent, so a `False`
    # here means the edit was a no-op: everything it would add is already
    # present.
    changed: bool


class GnEditSandbox:
    """A throwaway gn source root, so `gn edit` can act on plaster's text.

    `gn edit` only edits build files *on disk*, and only inside a directory gn
    recognises as a source root. So this lays out the smallest tree gn
    accepts, hands it the contents, and reads the result back, leaving nothing
    behind.

    The contents are always written as the root `BUILD.gn`, which makes every
    target addressable as `//:<name>` no matter where the real file lives.
    Nothing is lost by dropping the real directory from the label, because
    plaster already names the plaster file in every diagnostic it reports.
    """

    # A valid fake dotfile for `gn` to load, otherwise it segfaults.
    _DOTFILE_CONTENTS: Final = 'buildconfig = "//build/BUILDCONFIG.gn"\n'

    # The name gn expects of a build file.
    _BUILD_FILE_NAME: Final = 'BUILD.gn'

    # What gn writes into a build file instead of editing it, when the edit is
    # ambiguous. It opens a comment carrying the command that could not be
    # applied, e.g. `# TODO(gn edit: remove deps //win): ...`.
    _AMBIGUITY_NOTE: Final = '# TODO(gn edit:'

    def __init__(self, contents: str):
        # The build file text as it arrived, kept to tell afterwards whether
        # gn actually changed anything.
        self._contents = contents

        # The temporary source root, owned for the life of the `with` block.
        # None outside it, since it only exists between enter and exit.
        self._tempdir: tempfile.TemporaryDirectory | None = None

        # Path of the build file inside that root, i.e. what gn edits and what
        # the result is read back from. None until `__enter__` lays it out.
        self._build_file: Path | None = None

    def __enter__(self) -> GnEditSandbox:
        self._tempdir = tempfile.TemporaryDirectory(prefix='plaster-gn-')
        root = Path(self._tempdir.name)
        (root / '.gn').write_text(
            self._DOTFILE_CONTENTS, encoding='utf-8', newline='\n'
        )
        self._build_file = root / self._BUILD_FILE_NAME
        self._build_file.write_text(
            self._contents, encoding='utf-8', newline='\n'
        )
        return self

    def __exit__(self, *exc_info) -> None:
        assert self._tempdir is not None
        self._tempdir.cleanup()
        self._tempdir = None
        self._build_file = None

    # What a build file is made of, for telling whether an edit took anything
    # out of it whatever the layout: a string, a comment, a name or number, or
    # any other character on its own.
    _TOKEN: Final = re.compile(
        r'"(?:\\.|[^"\\])*"|#[^\n]*|[A-Za-z_][\w.]*|\d+|\S'
    )

    def _removed_by(self, contents: str) -> list[str]:
        """The tokens the edit that produced `contents` took out of the file.

        The edit is compared with the original as `gn format` writes it, which
        sorts a list and spreads out a one-line one, as `gn edit` does when it
        adds to either, so only a value that has gone from where it was counts.
        Commas are left out: a list gains them as it grows.
        """
        try:
            formatted = terminal.run(
                [GN_BIN, 'format', '--stdin'],
                cwd=_BRAVE_CORE_DIR,
                stdin=self._contents,
            ).stdout
        except subprocess.CalledProcessError as e:
            detail = ((e.stdout or '') + (e.stderr or '')).strip()
            raise GnEditError(
                f'gn format failed ({e.returncode}): {detail}'
            ) from e
        before = self._TOKEN.findall(formatted)
        after = self._TOKEN.findall(contents)
        removed = []
        for tag, start, end, _, _ in difflib.SequenceMatcher(
            None, before, after, autojunk=False
        ).get_opcodes():
            if tag in ('delete', 'replace'):
                removed += [t for t in before[start:end] if t != ',']
        return removed

    def run(
        self, *, command: str, pattern: str, additive: bool = False
    ) -> GnEditOutcome:
        """Run `gn edit <command> <pattern>` and report what it did.

        Raises `GnEditError` when gn refuses the edit, which covers both a
        malformed command and a pattern matching no target, either way an error
        in the plaster that named it, when gn leaves a note in place of the
        edit (see `_AMBIGUITY_NOTE`), and when an `additive` edit takes
        something out of the file.
        """
        assert self._build_file is not None
        root = self._build_file.parent
        try:
            terminal.run(
                [GN_BIN, 'edit', command, pattern, f'--root={root}'],
                cwd=_BRAVE_CORE_DIR,
            )
        except subprocess.CalledProcessError as e:
            # gn reports the problem on stdout rather than stderr.
            detail = ((e.stdout or '') + (e.stderr or '')).strip()
            raise GnEditError(
                f'gn edit failed ({e.returncode}): {detail}'
            ) from e
        except (FileNotFoundError, RuntimeError) as e:
            raise GnEditError('the gn binary is missing') from e

        contents = self._build_file.read_text(encoding='utf-8')
        # An edit gn considers ambiguous, as one against a conditional
        # attribute is, leaves a note asking for the decision to be made by
        # hand -- and still reports the file as changed, so the note would
        # otherwise be committed to the patch as though it were the edit.
        if (
            self._AMBIGUITY_NOTE in contents
            and self._AMBIGUITY_NOTE not in self._contents
        ):
            raise GnEditError(
                'gn edit left a note rather than editing, which it does where '
                'the attribute is conditional; that edit has to be made by '
                'hand'
            )
        removed = self._removed_by(contents) if additive else []
        if removed:
            raise GnEditError(
                f'gn edit took {", ".join(removed)} out of the file instead of '
                f'only adding, which it does for a value the target already '
                f'adds under a condition, moving it out of that condition; add '
                f'the value with `add_literal_to_list`, naming that condition '
                f'with `conditional:`, or drop the entry'
            )
        return GnEditOutcome(
            contents=contents, changed=contents != self._contents
        )


class GnEditEngine:
    """Applies named `gn_edit` ops (from `rewriters.pyl`) to file contents."""

    def __init__(self, rewriters: RewritersEval, content: str):
        # The loaded `rewriters.pyl`, which `run` reads an op's `pattern` and
        # `command` templates out of.
        self._rewriters = rewriters

        # The file contents, replaced by each `run` with what gn wrote, so
        # several ops applied in turn accumulate onto one another.
        self._source = content

    @property
    def content(self) -> str:
        """The current file contents, reflecting every applied edit."""
        return self._source

    def run(self, op_id: str, inputs: dict[str, str]) -> GnEditOutcome:
        """Run one gn edit op, mutate content, and report what gn did.

        `inputs` must supply exactly the op's declared `inputs`, no more and
        no fewer. The spec's `pattern` and `command` are rendered with them
        via `str.format` to form the two arguments `gn edit` takes.
        """
        spec = self._rewriters.gn_edit(op_id)
        declared = frozenset(entry['name'] for entry in spec['inputs'])
        _check_declared_inputs(
            op_id, declared=declared, provided=frozenset(inputs)
        )
        with GnEditSandbox(self._source) as sandbox:
            outcome = sandbox.run(
                command=spec['command'].format(**inputs),
                pattern=spec['pattern'].format(**inputs),
                additive=spec.get('additive', False),
            )
        self._source = outcome.contents
        return outcome


class GnEditRewriter(Rewriter):
    """Applies a named `gn_edit` op (declared in `rewriters.pyl`) as a
    substitution.

    Every `gn_edit` op gets a `GnEditRewriter` subclass generated
    automatically from its `rewriters.pyl` spec (see `_generated_rewriters`),
    exactly as `RegexMacro` does for regex macros, carrying only the per-op
    `NAME` (the `substitutions:` key that selects it), `OP_ID`, and the
    `SUMMARY`/`HELP` `plaster --help` renders.

    Behaviour validating a body's keys against the op's declared `inputs`, and
    applying it via `GnEditEngine`, lives in this class.
    """

    # Set on the generated subclass (see `_generated_rewriters`): the
    # `rewriters.pyl` op id this resolves to (e.g. `gn.insert_into_list`).
    OP_ID: ClassVar[str] = ''

    def __init__(self, inputs: dict[str, str]):
        self._inputs = inputs

    @classmethod
    def namespace(cls) -> str:
        """The `<ns>.` prefix of the op (always `gn`)."""
        return cls.OP_ID.split('.', 1)[0]

    @classmethod
    def validate_count(cls, count: int, description: str) -> None:
        # gn reports whether it rewrote the build file, never how many places
        # it touched, so there is no count for a `count:` to assert against.
        if count != 1:
            raise ValueError(
                f'{cls.NAME} does not accept a count other than 1 '
                f'(in "{description}"); gn reports whether the build file '
                f'changed, not a number of matches'
            )

    def apply(
        self,
        contents: str,
        *,
        count: int,
        description: str,
        blank_for_parse: BlankForParseOptions = BlankForParseOptions(),
    ) -> tuple[str, list[str]]:
        del count  # Rejected by `validate_count`; gn reports no match count.
        del blank_for_parse  # gn parses build files itself; nothing to relax.
        engine = GnEditEngine(RewritersEval.load(), contents)
        try:
            outcome = engine.run(self.OP_ID, self._inputs)
        except GnEditError as e:
            # A pattern that matches no target, or a command gn rejects, is a
            # mistake in the plaster rather than a bug in the tool, so it is
            # reported like any other substitution failure instead of
            # aborting the run with a traceback.
            return contents, [f'{e} (in "{description}")']
        # An edit that changed nothing is the one failure gn itself does not
        # report: the values are all present already, so the substitution has
        # become redundant and should be removed from the plaster.
        errors = (
            []
            if outcome.changed
            else [
                f'{self.NAME} changed nothing (in "{description}"); the target is '
                f'already in the state the entry describes'
            ]
        )
        return engine.content, errors

    @classmethod
    def parse(cls, body: object, *, description: str) -> GnEditRewriter:
        """Validate a `<op-name>:` body against the op's declared `inputs`.

        A `variadic` input accepts a single string or a non-empty list of
        them, and is rendered as gn's space-separated value list. Every other
        input takes one non-empty string.
        """
        if not isinstance(body, dict):
            raise ValueError(
                f'"{cls.NAME}" must be a mapping (in "{description}")'
            )
        spec = RewritersEval.load().gn_edit(cls.OP_ID)
        keys = frozenset(entry['name'] for entry in spec['inputs'])
        variadic = frozenset(
            entry['name'] for entry in spec['inputs'] if entry.get('variadic')
        )
        unknown = sorted(set(body) - keys)
        if unknown:
            raise ValueError(
                f'Unrecognised {cls.NAME} arg(s): '
                f'{", ".join(repr(k) for k in unknown)} (in "{description}")'
            )
        missing = sorted(keys - set(body))
        if missing:
            raise ValueError(
                f'{cls.NAME} requires arg(s): '
                f'{", ".join(missing)} (in "{description}")'
            )

        inputs = {}
        for key in sorted(keys):
            value = body[key]
            if key in variadic:
                inputs[key] = ' '.join(
                    _quote_for_gn_command(item)
                    for item in cls._parse_values(key, value, description)
                )
            elif isinstance(value, str) and value:
                inputs[key] = value
            else:
                raise ValueError(
                    f'{cls.NAME} `{key}` must be a non-empty '
                    f'string (in "{description}")'
                )
        return cls(inputs)

    @classmethod
    def _parse_values(
        cls, key: str, value: object, description: str
    ) -> list[str]:
        """Normalise a variadic input to a non-empty list of strings."""
        if isinstance(value, str) and value:
            return [value]
        if (
            isinstance(value, list)
            and value
            and all(isinstance(item, str) and item for item in value)
        ):
            return list(value)
        raise ValueError(
            f'{cls.NAME} `{key}` must be a non-empty string or a '
            f'non-empty list of them (in "{description}")'
        )


def _declared_op_help(spec: dict) -> str:
    """Full `plaster --help <name>` text for one declarative op spec.

    Shared by regex macros and gn edit ops since both document their interface
    the same way, as `inputs` of `{name, description}`.
    """
    lines = spec['description'].rstrip('\n').splitlines()
    fields = ['Fields:', ''] + [
        f"- `{entry['name']}` — {entry['description']}"
        + (
            ' May be a single value or a list of them.'
            if entry.get('variadic')
            else ''
        )
        for entry in spec['inputs']
    ]
    for index, line in enumerate(lines):
        if line.startswith('```'):
            return '\n'.join(lines[:index] + fields + [''] + lines[index:])
    return '\n'.join(lines + [''] + fields)


def _generated_rewriters(
    base: type[Rewriter], specs: Mapping[str, dict]
) -> list[type[Rewriter]]:
    """One generated `base` subclass per declarative op in `specs`.

    The two declarative backends expose their ops as `substitutions:` keys the
    same way, so the class each one needs is built the same: the op's `NAME`
    (the key that selects it) and `OP_ID`, plus the help `plaster --help`
    renders. This function produces the entries `_REWRITERS` registers for
    them.
    """
    rewriters: list[type[Rewriter]] = []
    for op_id, spec in specs.items():
        namespace, name = op_id.split('.', 1)
        first_paragraph = spec['description'].strip().split('\n\n', 1)[0]
        # `[Namespace][Name]Rewriter`, matching how the hand-written rewriters
        # are named, so two rewriters sharing a `NAME` across namespaces never
        # share a class name too.
        class_name = (
            namespace.capitalize()
            + ''.join(word.capitalize() for word in name.split('_'))
            + 'Rewriter'
        )
        rewriters.append(
            type(
                class_name,
                (base,),
                {
                    'NAME': name,
                    'OP_ID': op_id,
                    'SUMMARY': ' '.join(first_paragraph.split()),
                    'HELP': _declared_op_help(spec),
                },
            )
        )
    return rewriters


# The global registry of all rewriters plaster knows about: the hand-written
# ones, plus the generated ones for each declarative backend.
_REWRITERS: Final = RewriterRegistry(
    *_DECLARED_REWRITERS,
    *_generated_rewriters(RegexMacro, RewritersEval.load().regex_macros),
    *_generated_rewriters(GnEditRewriter, RewritersEval.load().gn_edits),
)


def get_plaster_files(filepaths: list[str] | None = None) -> list[PlasterFile]:
    """Returns plaster files matching the provided file paths.

    A path may be a plaster file under `rewrite/`, or the patch one generates
    under `patches/`. Passing `.repositories.cfg`, which decides the repository
    every plaster targets, returns all of them.

    If no file paths are provided, all plaster files are returned.

    Raises:
        ExcludedPlasterError: if any of them targets a chromium path
            `update_patches` excludes.
    """
    plaster_files = _select_plaster_files(filepaths)
    _refuse_excluded_sources(plaster_files)
    return plaster_files


def _refuse_excluded_sources(plaster_files: list[PlasterFile]) -> None:
    """Raises for the plaster files whose chromium source `update_patches`
    excludes, all of them at once."""
    exclusions = UpdatePatchesExclusions.load()
    excluded = []
    for plaster_file in plaster_files:
        target = PlasterTarget.resolve(plaster_file.path)
        if target.repository.is_chromium and exclusions.excludes(target.source):
            excluded.append(
                f'  {plaster_file.path.relative_to(repository.brave.root)}'
                f' targets {target.source.as_posix()}'
            )
    if excluded:
        raise ExcludedPlasterError(
            f'{UPDATE_PATCHES_EXCLUSIONS_FILE.name} excludes the sources of '
            'these plaster files, so update_patches would delete their '
            'patches:\n'
            + '\n'.join(excluded)
            + '\nRemove the plaster file, or keep its source in patches with '
            'a `-<path>` line.'
        )


def _select_plaster_files(
    filepaths: list[str] | None = None,
) -> list[PlasterFile]:
    """The plaster files `get_plaster_files` returns, before any check."""
    if not filepaths:
        return PlasterFile.find_all()

    # The repositories file decides which repository every plaster targets, so
    # a change to it puts every plaster file in question rather than any
    # particular one.
    repositories_path = REPOSITORIES_FILE.relative_to(
        repository.brave.root
    ).as_posix()

    expected_plaster_files = set()
    for filepath in filepaths:
        filepath = PurePath(filepath).as_posix()
        if filepath == repositories_path:
            return PlasterFile.find_all()
        if filepath.startswith('patches/') and filepath.endswith('.patch'):
            # A patch in a repository plaster does not support has no plaster
            # file to check, and is skipped rather than refused.
            plaster_file = plaster_for_patch(PurePath(filepath))
            if plaster_file is not None:
                expected_plaster_files.add(plaster_file)
        elif filepath.startswith('rewrite/') and filepath.endswith(
            PLASTER_EXTENSION
        ):
            expected_plaster_files.add(
                Path(PLASTER_FILES_PATH.parent) / filepath
            )
        else:
            hint = ''
            # Control characters mean the shell interpreted unquoted
            # backslash escapes (e.g. '\a' -> bell) before we saw the path,
            # mangling it beyond recovery. Guide the user to quote it.
            if any(ord(c) < 0x20 for c in filepath):
                hint = (
                    '\nThe path contains control characters, likely '
                    'because an unquoted backslash path was escaped by '
                    'the shell. Quote the path or use forward slashes.'
                )
            raise PlasterError(f'Unexpected file path: {filepath!r}{hint}')

    # A set of candidate plaster files.
    candidate_paths = sorted(expected_plaster_files)

    # TODO(https://github.com/brave/brave-browser/issues/46880): For now we
    # discard any plaster file passed in that does not exist. At some point
    # we will need a good answer of what to do once a plaster file is
    # deleted, but for now no check is being implemented to not break
    # git revert on presubmit checks.
    return [PlasterFile(path) for path in candidate_paths if path.exists()]


def _plasters_changed_in(rev: str) -> list[str]:
    """The plaster files `rev` adds or modifies, brave-relative.

    A single ref is diffed against its parent, and `A..B` is A against B.
    """
    revs = [rev] if '..' in rev else [f'{rev}~1', rev]
    return [
        path
        for path in repository.brave.run_git(
            'diff',
            '--name-only',
            '--no-renames',
            '--diff-filter=AM',
            *revs,
            '--',
            f'{PLASTER_FILES_PATH.name}/',
        ).splitlines()
        if path.endswith(PLASTER_EXTENSION)
    ]


def apply(args):
    """Applies plaster files to brave.

    This function default mode, meaning no arguments were provided when calling
    `plaster apply` will cause a `needs_apply` check to be used before applying
    a plaster, which is a way to make calling plaster inexpensive.

    When `--all` is passed, this causes all plaster files to be reapplied. When
    specific plaster file paths or patch file paths are passed, only those are
    run.

    When `--rev` is passed, only the plaster files that were added or modified
    by the specified commit (or across a rev range, `A..B`) will be reapplied.

    `--commit MSG` commits modified patches to HEAD. `--amend` amends HEAD with
    modified patches. They are mutually exclusive.
    """
    filepaths = getattr(args, 'filepaths', None)
    apply_all = getattr(args, 'all', False)
    rev = getattr(args, 'rev', None)
    if rev:
        filepaths = _plasters_changed_in(rev)
        if not filepaths:
            logging.info('No plaster files added or modified by: %s', rev)
            return 0
    skip_up_to_date = not apply_all and not filepaths

    patches: list[Path] = []
    with terminal.with_status('Applying plaster files'):
        plaster_files = get_plaster_files(filepaths)
        for plaster_file in plaster_files:
            if skip_up_to_date and not plaster_file.needs_apply():
                logging.debug('Up-to-date, skipping: %s', plaster_file.path)
                continue
            logging.info('Applying plaster file: %s', plaster_file.path)
            plaster_file.apply()
            patches.append(
                PlasterTarget.resolve(plaster_file.path).patch.resolve()
            )

    commit_message = getattr(args, 'commit', None)
    amend = getattr(args, 'amend', False)
    if commit_message is not None or amend:
        _commit_patches(patches, commit_message)
    return 0


def _commit_patches(patches: list[Path], message: str | None) -> None:
    """Commits the changes to `patches` with `message`, or amends them into
    HEAD when `message` is None.

    Only `patches` are committed; anything else staged stays staged.
    """
    if patches:
        repository.brave.run_git('add', '--', *patches)
    if not patches or not repository.brave.run_git(
        'diff', '--cached', '--name-only', 'HEAD', '--', *patches
    ):
        logging.info('No patch changes to commit.')
        return
    if message is None:
        repository.brave.run_git(
            'commit', '--amend', '--no-edit', '--no-verify', '--', *patches
        )
    else:
        repository.brave.run_git('commit', '-m', message, '--', *patches)


def check(args):
    """Checks whether plaster files need to be reapplied."""
    plaster_files = get_plaster_files(getattr(args, 'filepaths', None))
    for plaster_file in plaster_files:
        logging.debug('Checking plaster file: %s', plaster_file.path)
        plaster_file.apply(dry_run=True)
    return 0


# The tool's one-line description, shared by the argparse parser and the
# `plaster --help` overview.
_TOOL_DESCRIPTION = (
    '🩹 A tool to generate patches into Chromium using plaster files.'
)

# A command registry: command name -> (its argparse parser, one-line summary).
_CommandRegistry = dict[str, tuple[argparse.ArgumentParser, str]]


class Help(argparse.Action):
    """`plaster --help [topic]`, implemented as the `--help` action."""

    # The colour to be used to highlight each command/rewriter.
    _TOPIC_STYLE = 'bold yellow'

    def __init__(
        self,
        option_strings: list[str],
        dest: str,
        commands: _CommandRegistry,
        **kwargs,
    ):
        super().__init__(
            option_strings,
            dest,
            nargs='?',
            default=argparse.SUPPRESS,
            metavar='TOPIC',
            help='Print help, optionally for a command or rewriter topic.',
            **kwargs,
        )
        self._commands = commands

        # Set from the parser argparse hands to `__call__`.
        self._parser: argparse.ArgumentParser | None = None

    def __call__(
        self,
        parser: argparse.ArgumentParser,
        namespace: argparse.Namespace,
        values: str | None,
        option_string: str | None = None,
    ) -> None:
        del namespace, option_string
        self._parser = parser
        parser.exit(self.render(values))

    def render(self, topic: str | None) -> int:
        """Print the overview, a single category, or a topic's docs.

        With no topic, prints an overview. When called for a specific rewriters
        or command, it prints that topic's own docs. Returns the process exit
        code.

        A rewriter topic may be a bare name (`make_virtual`), which documents
        every namespace that name is in, or one qualified with a namespace
        (`cxx.make_virtual`), which documents just that one.
        """
        if topic is None:
            self._print_overview()
            return 0
        if topic == 'commands':
            self._print_commands()
            return 0
        if topic == 'rewriters':
            self._print_rewriters()
            return 0
        if topic in self._commands:
            self._commands[topic][0].print_help()
            return 0
        if topic in _REWRITERS:
            self._print_rewriter_help(topic)
            return 0
        namespace, dot, name = topic.rpartition('.')
        if dot and name in _REWRITERS:
            return self._print_qualified_rewriter_help(namespace, name)
        console.print(f'[red]Unknown help topic:[/] {topic}', highlight=False)
        console.print('Run "plaster --help" to list commands and rewriters.')
        return 1

    def _print_qualified_rewriter_help(self, namespace: str, name: str) -> int:
        """Print the docs for `name` in `namespace`, or explain it is not one."""
        candidates = _REWRITERS.candidates(name)
        if namespace in candidates:
            self._print_rewriter_help(name, namespace=namespace)
            return 0
        console.print(
            f'[red]No[/] [{self._TOPIC_STYLE}]{name}[/] [red]rewriter in the '
            f'[/][{self._TOPIC_STYLE}]{namespace}[/][red] namespace.[/]',
            highlight=False,
        )
        console.print(
            f'It is available in: {", ".join(sorted(candidates))}.',
            highlight=False,
        )
        return 1

    def _print_overview(self) -> None:
        """Print the full overview: usage, description, categories, options."""
        console.print(self._parser.format_usage().rstrip(), highlight=False)
        console.print()
        console.print(_TOOL_DESCRIPTION, highlight=False)
        console.print()
        self._print_commands()
        console.print()
        self._print_rewriters()
        options = self._option_entries()
        if options:
            console.print()
            self._print_option_index(options)

    def _print_commands(self) -> None:
        """Print the `Commands` category from the command registry."""
        entries = [
            (name, summary) for name, (_, summary) in self._commands.items()
        ]
        self._print_topic_index('Commands', 'command', entries)

    def _print_rewriters(self) -> None:
        """Print the `Rewriters` category, subdivided by namespace."""
        groups = _REWRITERS.by_namespace()
        self._print_index_header('Rewriters', 'rewriter')
        width = max(
            (
                len(rewriter.NAME)
                for _, rewriters in groups
                for rewriter in rewriters
            ),
            default=0,
        )
        for index, (namespace, rewriters) in enumerate(groups):
            if index:
                console.print()
            console.print(f'  {namespace}:', highlight=False)
            self._print_index_rows(
                [(rewriter.NAME, rewriter.SUMMARY) for rewriter in rewriters],
                width=width,
                indent=4,
            )

    def _print_topic_index(
        self, title: str, kind: str, entries: list[tuple[str, str]]
    ) -> None:
        """Print one flat help category: a header plus `name summary` rows.

        `kind` is the noun used in the "type ... for more details" hint (e.g.
        "command"). `entries` are `(name, summary)` pairs listed in order.
        """
        self._print_index_header(title, kind)
        self._print_index_rows(
            entries, width=max((len(name) for name, _ in entries), default=0)
        )

    @staticmethod
    def _print_index_header(title: str, kind: str) -> None:
        """Print a help category's header line and its `--help <kind>` hint."""
        console.print(
            f'{title} [dim](type "plaster --help <{kind}>" for more '
            f'details)[/]:',
            highlight=False,
        )

    def _print_index_rows(
        self, entries: list[tuple[str, str]], *, width: int, indent: int = 2
    ) -> None:
        """Print colourised `name summary` rows, names padded to `width`."""
        for name, summary in entries:
            console.print(
                f'{"":<{indent}}[{self._TOPIC_STYLE}]{name:<{width}}[/]  '
                f'{summary}',
                highlight=False,
            )

    @staticmethod
    def _print_option_index(entries: list[tuple[str, str]]) -> None:
        """Print the global `Options` block: `flags summary` rows."""
        console.print('Options:', highlight=False)
        width = max((len(flags) for flags, _ in entries), default=0)
        for flags, summary in entries:
            console.print(f'  {flags:<{width}}  {summary}', highlight=False)

    def _print_rewriter_help(
        self, name: str, *, namespace: str | None = None
    ) -> None:
        """Print the full docs for the rewriter(s) registered under `name`.

        A name shared across namespaces has a rewriter per namespace, each
        its own with its own docs, so by default each prints in full, labelled
        by namespace to tell them apart, with a hint on how to ask for one.
        `namespace` narrows that to the single rewriter it names.
        """
        candidates = _REWRITERS.candidates(name)
        if namespace is not None:
            selected = [candidates[namespace]]
        else:
            selected = sorted(
                candidates.values(),
                key=lambda cls: (
                    cls.namespace() == _GLOBAL_NAMESPACE,
                    cls.namespace(),
                ),
            )
        # A lone rewriter needs no namespace label: there is nothing to tell
        # it apart from, and the label would just be noise.
        labelled = len(selected) > 1
        for index, rewriter in enumerate(selected):
            if index:
                console.print()
            label = f' [dim]({rewriter.namespace()})[/]' if labelled else ''
            console.print(
                f'[{self._TOPIC_STYLE}]{name}[/]{label} — {rewriter.SUMMARY}',
                highlight=False,
            )
            console.print()
            # Rewriter help is authored in Markdown; render it with rich so
            # inline code and the YAML example code block display nicely.
            console.print(Markdown(rewriter.help_text()))
        if labelled:
            console.print(
                f'[dim](type "plaster --help <namespace>.{name}" for just '
                f'one of these)[/]',
                highlight=False,
            )

    def _option_entries(self) -> list[tuple[str, str]]:
        """`(flags, help)` rows for the active parser's global optionals.

        Reads the parser's own actions so the list stays in step with whatever
        `main` registers.
        """
        entries = []
        for action in self._parser._actions:  # pylint: disable=protected-access
            if not action.option_strings or action.help == argparse.SUPPRESS:
                continue
            flags = ', '.join(action.option_strings)
            if action.metavar:
                flags += f' {action.metavar}'
            entries.append((flags, action.help or ''))
        return entries


def main():
    # `add_help=False`: we install our own `--help` below so it can take an
    # optional topic (`plaster --help regex`).
    parser = argparse.ArgumentParser(
        description=_TOOL_DESCRIPTION, add_help=False
    )
    parser.add_argument(
        '--verbose', action='store_true', help='Enable verbose logging'
    )
    quiet_help = (
        'Report only warnings and errors (the default under an AI agent).'
    )
    parser.add_argument(
        '-q',
        '--quiet',
        action=argparse.BooleanOptionalAction,
        default=None,
        help=quiet_help,
    )
    parser.add_argument(
        '--infra-mode', action='store_true', help='Enable infra mode'
    )
    subparsers = parser.add_subparsers(dest='command', required=True)

    # Also accepts `--quiet` after the command name. `SUPPRESS` keeps the
    # subcommand from resetting a `--quiet` given ahead of it.
    common_parser = argparse.ArgumentParser(add_help=False)
    common_parser.add_argument(
        '-q',
        '--quiet',
        action=argparse.BooleanOptionalAction,
        default=argparse.SUPPRESS,
        help=quiet_help,
    )

    commands: dict[str, tuple[argparse.ArgumentParser, str]] = {}

    def add_command(
        name: str, summary: str, **kwargs
    ) -> argparse.ArgumentParser:
        command_parser = subparsers.add_parser(
            name, help=summary, parents=[common_parser], **kwargs
        )
        commands[name] = (command_parser, summary)
        return command_parser

    # Add the 'apply' subparser
    apply_parser = add_command(
        'apply', 'Apply all plaster files to the sources in brave-core.'
    )
    apply_parser.add_argument(
        '--all',
        action='store_true',
        help='Re-apply every plaster file unconditionally, even if the '
        'patchinfo indicates it is already up-to-date.',
    )
    apply_parser.add_argument(
        '--rev',
        metavar='REF_OR_RANGE',
        help='Apply the plaster files added or modified by commit REF, or '
        'from A to B for a range A..B.',
    )
    commit_group = apply_parser.add_mutually_exclusive_group()
    commit_group.add_argument(
        '--commit',
        metavar='MSG',
        help='Commit the changed patches to HEAD with MSG as the message.',
    )
    commit_group.add_argument(
        '--amend',
        action='store_true',
        help='Amend the changed patches into HEAD.',
    )
    apply_parser.add_argument('filepaths', nargs='*', help='Filepaths to apply')
    apply_parser.set_defaults(func=apply)

    # Add the 'check' subparser
    check_parser = add_command(
        'check',
        'Check that plaster files are applied to sources.',
        fromfile_prefix_chars='@',
    )
    check_parser.add_argument(
        'filepaths',
        nargs='*',
        help='Filepaths to check. `@file` reads them from a file, one per '
        'line.',
    )
    check_parser.set_defaults(func=check)

    # Our custom `--help` renderer.
    parser.add_argument('-h', '--help', action=Help, commands=commands)

    args = parser.parse_args()
    if getattr(args, 'rev', None) and (args.all or args.filepaths):
        apply_parser.error('--rev cannot be combined with --all or file paths')

    if hasattr(args, 'infra_mode') and args.infra_mode:
        terminal.set_infra_mode()

    quiet = args.quiet
    agent_env_vars = []
    if quiet is None and not is_verbose():
        # Imported here so that tools importing this module are unaffected.
        sys.path.append(
            str(Path(__file__).resolve().parents[2] / 'vendor' / 'depot_tools')
        )
        import gclient_utils  # pylint: disable=import-outside-toplevel,import-error

        agent_env_vars = gclient_utils.GetAiAgentEnvVars()
        quiet = bool(agent_env_vars)
    if quiet:
        level = logging.WARNING
    elif is_verbose():
        level = logging.DEBUG
    else:
        level = logging.INFO
    logging.basicConfig(
        level=level,
        format='%(message)s',
        handlers=[IncendiaryErrorHandler()],
        force=True,
    )
    if agent_env_vars:
        logging.warning(
            'Detected AI agent env (%s). Defaulting to --quiet to reduce '
            'context pollution. User-supplied --verbose or --no-quiet take '
            'precedence.',
            ', '.join(agent_env_vars),
        )

    try:
        return args.func(args)
    except PlasterError as e:
        print(e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
