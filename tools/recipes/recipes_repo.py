# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Recipes repositories, and how their modules and recipes are imported.

A repository holds `recipe_modules/<module>/` and `recipes/<recipe>.py`. A
module is identified by its repository and name, and imported as
`recipe_modules.<repo>.<module>`; a recipe as `recipes.<repo>.<recipe>`. The
repository is in the name only, not in the directory layout, so a repository
can be moved or checked out anywhere.

A repository may only use the modules of the repositories it depends on, as
declared by `deps`, and its own.

brave-core's own repositories, `base` and `browser`, are always known. Any
other is declared by a `recipes.cfg` at its root, given to the engine with
`--recipes-repo`:

    {
      "api_version": 2,
      "repo_name": "great_infra",
      "recipes_path": "infra/recipes",
      "deps": ["base", "browser"]
    }

`recipes_path`, relative to the repository's root, is where its
`recipe_modules/` and `recipes/` are, and is the root by default. `deps` names
repositories the engine knows, which no revision pins, as the engine and the
repositories it brings are one checkout of brave-core.
"""

from __future__ import annotations

from collections.abc import Iterable, Sequence
import dataclasses
import importlib.abc
import importlib.machinery
import json
from pathlib import Path
import re
import sys
import types

MODULES_PKG = 'recipe_modules'
RECIPES_PKG = 'recipes'


class UnknownRepoError(ModuleNotFoundError):
    """A recipe or module names a repository the engine does not know."""


class UndeclaredDependencyError(ValueError):
    """A recipe or module uses a repository its own does not depend on."""


class BadRepoError(ValueError):
    """A repository's `recipes.cfg`, or the set of repositories, is invalid."""


# The file at a repository's root that declares it.
CONFIG_FILE = 'recipes.cfg'

_API_VERSION = 2
_REPO_NAME = re.compile(r'[a-z][a-z0-9_]*')
_CONFIG_KEYS = {'api_version', 'repo_name', 'recipes_path', 'deps'}


@dataclasses.dataclass(frozen=True)
class RecipesRepo:
    """A repository of recipes and recipe modules."""

    name: str
    # Its checkout, which holds its `recipes.cfg` if it has one.
    root: Path
    # The repositories whose modules its recipes and modules may use.
    deps: tuple[str, ...] = ()
    # Where its `recipe_modules/` and `recipes/` are, relative to `root`.
    recipes_path: str = '.'

    def may_use(self, repo: str) -> bool:
        """Returns whether its recipes and modules may use a repository's
        modules."""
        return repo == self.name or repo in self.deps

    @property
    def source_root(self) -> Path:
        """The directory its `recipe_modules/` and `recipes/` are in."""
        return self.root / self.recipes_path

    @property
    def modules_dir(self) -> Path:
        """Where its recipe modules are."""
        return self.source_root / MODULES_PKG

    @property
    def recipes_dir(self) -> Path:
        """Where its recipes are."""
        return self.source_root / RECIPES_PKG

    def module_names(self) -> set[str]:
        """The names of its recipe modules."""
        if not self.modules_dir.is_dir():
            return set()
        return {
            entry.name
            for entry in self.modules_dir.iterdir()
            if entry.is_dir() and (entry / '__init__.py').exists()
        }


@dataclasses.dataclass(frozen=True, order=True)
class ModuleId:
    """A recipe module, by its repository and name."""

    repo: str
    name: str

    @classmethod
    def parse(cls, spec: str, default_repo: str) -> ModuleId:
        """Reads a `DEPS` entry: `module`, or `repo/module` for another repo.

        Args:
            spec: The entry.
            default_repo: The repository `module` alone is in.

        Raises:
            ValueError: The entry is not one or two non-empty names.
        """
        parts = spec.split('/')
        if len(parts) > 2 or not all(parts):
            raise ValueError(
                f'{spec!r} must be a module name, or `repo/module`'
            )
        if len(parts) == 2:
            return cls(*parts)
        return cls(default_repo, spec)

    @classmethod
    def from_package(cls, package: str) -> ModuleId | None:
        """Returns the module a dotted package name is in, if it is in one.

        Args:
            package: A name such as `recipe_modules.base.step.api`.
        """
        parts = package.split('.')
        if len(parts) >= 3 and parts[0] == MODULES_PKG:
            return cls(parts[1], parts[2])
        return None

    @property
    def package(self) -> str:
        """The name it is imported as."""
        return f'{MODULES_PKG}.{self.repo}.{self.name}'

    def __str__(self) -> str:
        return f'{self.repo}/{self.name}'


# Where the engine is.
ENGINE_ROOT = Path(__file__).resolve().parent

# Recipe modules with uses outside brave-core. It depends on no other
# repository.
BASE = RecipesRepo('base', ENGINE_ROOT / 'base')

# Brave's own recipes and recipe modules, which live beside the engine.
BROWSER = RecipesRepo('browser', ENGINE_ROOT, deps=(BASE.name,))

# The repositories that come with the engine.
BUILT_IN = (BASE, BROWSER)

_repos: dict[str, RecipesRepo] = {repo.name: repo for repo in BUILT_IN}


def repos() -> Sequence[RecipesRepo]:
    """Returns every known repository."""
    return tuple(_repos.values())


def load_config(root: Path) -> RecipesRepo:
    """Reads the repository a `recipes.cfg` declares.

    Args:
        root: The repository's root, which holds the file.

    Raises:
        BadRepoError: The file is missing or invalid.
    """
    path = root / CONFIG_FILE
    try:
        config = json.loads(path.read_text(encoding='utf-8'))
    except FileNotFoundError:
        raise BadRepoError(f'{root} has no {CONFIG_FILE}') from None
    except (OSError, ValueError) as e:
        raise BadRepoError(f'{path} cannot be read: {e}') from None
    if not isinstance(config, dict):
        raise BadRepoError(f'{path} must hold a JSON object')

    unknown = sorted(set(config) - _CONFIG_KEYS)
    if unknown:
        raise BadRepoError(f'{path} has unknown fields: {", ".join(unknown)}')
    if config.get('api_version') != _API_VERSION:
        raise BadRepoError(
            f'{path} must have "api_version": {_API_VERSION}, not '
            f'{config.get("api_version")!r}'
        )
    name = config.get('repo_name')
    if not isinstance(name, str) or not _REPO_NAME.fullmatch(name):
        raise BadRepoError(
            f'{path} "repo_name" must be lower-case letters, digits and '
            f'underscores, starting with a letter, not {name!r}'
        )
    recipes_path = config.get('recipes_path', '.')
    if (
        not isinstance(recipes_path, str)
        or Path(recipes_path).is_absolute()
        or '..' in Path(recipes_path).parts
    ):
        raise BadRepoError(
            f'{path} "recipes_path" must be a path inside the repository, not '
            f'{recipes_path!r}'
        )
    deps = config.get('deps', [])
    if not isinstance(deps, list) or not all(
        isinstance(dep, str) for dep in deps
    ):
        raise BadRepoError(f'{path} "deps" must be a list of repository names')
    if len(set(deps)) != len(deps):
        raise BadRepoError(f'{path} "deps" names a repository twice')
    if name in deps:
        raise BadRepoError(f'{path}: {name} depends on itself')
    repo = RecipesRepo(name, root, tuple(deps), recipes_path)
    if not repo.source_root.is_dir():
        raise BadRepoError(
            f'{path} "recipes_path" {recipes_path!r} is not a directory in '
            f'{root}'
        )
    return repo


def register(new: Iterable[RecipesRepo]) -> None:
    """Makes repositories known, which may depend on each other.

    They are registered all or none, in the order their dependencies need, so
    the order given does not matter.

    Args:
        new: The repositories.

    Raises:
        BadRepoError: One is named like a known repository or another of
            `new`, depends on one that is unknown, or they depend on each
            other in a cycle.
    """
    pending: dict[str, RecipesRepo] = {}
    for repo in new:
        if repo.name in _repos or repo.name in pending:
            raise BadRepoError(
                f'there is already a recipes repository {repo.name!r}'
            )
        pending[repo.name] = repo

    known = dict(_repos)
    while pending:
        ready = [
            repo
            for repo in pending.values()
            if all(dep in known for dep in repo.deps)
        ]
        if not ready:
            for repo in pending.values():
                for dep in repo.deps:
                    if dep not in pending:
                        raise BadRepoError(
                            f'{repo.name} depends on {dep!r}, which is not a '
                            f'known repository; known: {", ".join(known)}'
                        )
            raise BadRepoError(
                'these repositories depend on each other: '
                + ', '.join(sorted(pending))
            )
        for repo in ready:
            known[repo.name] = repo
            del pending[repo.name]
    _repos.clear()
    _repos.update(known)


def get(name: str) -> RecipesRepo:
    """Returns the repository of a name.

    Raises:
        UnknownRepoError: There is none.
    """
    try:
        return _repos[name]
    except KeyError:
        raise UnknownRepoError(
            f'no recipes repository {name!r}; known: {", ".join(_repos)}'
        ) from None


class _Namespace(importlib.abc.Loader):
    """Creates a package that only holds others, with no files of its own."""

    def create_module(self, spec: importlib.machinery.ModuleSpec) -> None:
        return None

    def exec_module(self, module: types.ModuleType) -> None:
        del module


class _Finder(importlib.abc.MetaPathFinder):
    """Finds `recipe_modules.<repo>` and `recipes.<repo>`.

    `recipe_modules` and `recipes` are packages with no directory of their
    own; each repository's name under them is a package whose search path is
    the repository's directory, so its modules and recipes import by their
    usual names below it.
    """

    def find_spec(
        self,
        fullname: str,
        path: Sequence[str] | None,
        target: types.ModuleType | None = None,
    ) -> importlib.machinery.ModuleSpec | None:
        del path, target
        parts = fullname.split('.')
        if parts[0] not in (MODULES_PKG, RECIPES_PKG) or len(parts) > 2:
            return None
        if len(parts) == 1:
            spec = importlib.machinery.ModuleSpec(
                fullname, _Namespace(), is_package=True
            )
            spec.submodule_search_locations = []
            return spec
        repo = get(parts[1])
        directory = (
            repo.modules_dir if parts[0] == MODULES_PKG else repo.recipes_dir
        )
        spec = importlib.machinery.ModuleSpec(
            fullname, _Namespace(), is_package=True
        )
        spec.submodule_search_locations = [str(directory)]
        return spec


_finder = _Finder()


def install() -> None:
    """Makes `recipe_modules.<repo>` and `recipes.<repo>` importable."""
    if _finder not in sys.meta_path:
        sys.meta_path.insert(0, _finder)
