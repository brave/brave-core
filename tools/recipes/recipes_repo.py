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
"""

from __future__ import annotations

from collections.abc import Sequence
import dataclasses
import importlib.abc
import importlib.machinery
from pathlib import Path
import sys
import types

MODULES_PKG = 'recipe_modules'
RECIPES_PKG = 'recipes'


class UnknownRepoError(ModuleNotFoundError):
    """A recipe or module names a repository the engine does not know."""


class UndeclaredDependencyError(ValueError):
    """A recipe or module uses a repository its own does not depend on."""


@dataclasses.dataclass(frozen=True)
class RecipesRepo:
    """A repository of recipes and recipe modules."""

    name: str
    root: Path
    # The repositories whose modules its recipes and modules may use.
    deps: tuple[str, ...] = ()

    def may_use(self, repo: str) -> bool:
        """Returns whether its recipes and modules may use a repository's
        modules."""
        return repo == self.name or repo in self.deps

    @property
    def modules_dir(self) -> Path:
        """Where its recipe modules are."""
        return self.root / MODULES_PKG

    @property
    def recipes_dir(self) -> Path:
        """Where its recipes are."""
        return self.root / RECIPES_PKG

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

_repos: dict[str, RecipesRepo] = {BASE.name: BASE, BROWSER.name: BROWSER}


def repos() -> Sequence[RecipesRepo]:
    """Returns every known repository."""
    return tuple(_repos.values())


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
