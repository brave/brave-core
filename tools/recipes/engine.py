#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""A very small recipe engine for Brave.

Loads a recipe, resolves its `DEPS` (recursively, with caching and cycle
detection), instantiates each recipe module's `RecipeApi`, wires dependencies
onto each module's `.m` injection site, and finally calls the recipe's
`RunSteps(api, properties)`.

Run a recipe directly (recipe names are `/`-separated paths under recipes/).
`--workspace` sets the root the job runs in; recipe paths are derived from it:

    python3 engine.py toolchains/rust/package_rust \\
        --properties '{"chromium_ref": "refs/tags/151.0.7917.1",
                       "brave_subrevision": 1}'

`--properties-file` reads the properties from a file instead. `--output`
writes the final build (status, summary and output properties), and
`--output-result-json` the legacy result; the exit code is 0 only when the
recipe succeeded.
"""

from __future__ import annotations

import argparse
from collections.abc import Mapping, Sequence
import dataclasses
import importlib
import inspect
import json
import logging
import os
from pathlib import Path
import sys
import tempfile
import types
import typing

from google.protobuf import json_format as jsonpb
from google.protobuf import text_format as textpb

from engine_types import MAX_SUMMARY_MARKDOWN_SIZE
import proto_support
from recipe_api import RecipeApi, RecipeScriptApi, StepFailure
from recipe_test_api import RecipeTestApi
import recipes_repo
from recipes_repo import ModuleId
from step_stack import StepStack

if typing.TYPE_CHECKING:
    from PB.recipe_engine import result as result_pb
    from step_data import StepData

# The variables a job's temp dir is given in, as luciexe's `TempDirEnvVars`:
# Python reads `TMPDIR`, `TEMP` and `TMP`; Windows' `GetTempPath()` reads `TMP`
# then `TEMP`; Chromium on Mac reads `MAC_CHROMIUM_TMPDIR`.
TEMP_DIR_ENV_VARS = ('MAC_CHROMIUM_TMPDIR', 'TEMP', 'TEMPDIR', 'TMP', 'TMPDIR')

# Set for every step, so Brave's build tooling can tell a recipe from other CI.
RECIPES_ENGINE_ENV_VAR = 'BRAVE_RECIPES_ENGINE'


def _ensure_on_sys_path() -> None:
    """Make the engine's modules importable, and the recipes repositories'.

    The engine's own modules (`recipe_api`, `config_types`, ...) are top-level
    modules in its directory. Recipe modules and recipes import as
    `recipe_modules.<repo>.<module>` and `recipes.<repo>.<recipe>`.
    """
    root = str(recipes_repo.ENGINE_ROOT)
    if root not in sys.path:
        sys.path.insert(0, root)
    recipes_repo.install()


# Set once the `PB` proto package has been compiled and put on `sys.path`.
_protos_ready = False


def _ensure_protos() -> None:
    """Compile the repo's `.proto` files and make the `PB` package importable.

    Recipes import their typed `PROPERTIES`/`ENV_PROPERTIES` messages from `PB`
    (e.g. `from PB.recipes.browser... import InputProperties`), so this must run
    before any recipe is imported. Idempotent: the compile is a no-op fast path
    when nothing changed, and `PB` is added to `sys.path` exactly once.
    """
    global _protos_ready
    if _protos_ready:
        return
    proto_support.append_to_syspath(proto_support.ensure_compiled())
    _protos_ready = True


def _find_api_class(
    api_module: types.ModuleType, module_name: str
) -> type[RecipeApi]:
    """Return the single `RecipeApi` subclass defined in *api_module*."""
    classes = [
        value
        for value in vars(api_module).values()
        if isinstance(value, type)
        and issubclass(value, RecipeApi)
        and value is not RecipeApi
        and value.__module__ == api_module.__name__
    ]
    if len(classes) != 1:
        raise RuntimeError(
            f"recipe module '{module_name}' must define exactly one RecipeApi "
            f'subclass in api.py; found {len(classes)}'
        )
    return classes[0]


def _find_test_api_class(
    test_module: types.ModuleType, module_name: str
) -> type[RecipeTestApi]:
    """Return the single `RecipeTestApi` subclass in *test_module*, if any."""
    classes = [
        value
        for value in vars(test_module).values()
        if isinstance(value, type)
        and issubclass(value, RecipeTestApi)
        and value is not RecipeTestApi
        and value.__module__ == test_module.__name__
    ]
    if len(classes) > 1:
        raise RuntimeError(
            f"recipe module '{module_name}' defines {len(classes)} "
            'RecipeTestApi subclasses in test_api.py; expected at most one'
        )
    return classes[0] if classes else RecipeTestApi


def _module_api_class(
    package: types.ModuleType, module_id: ModuleId
) -> type[RecipeApi]:
    """Return a module's `RecipeApi` subclass.

    Prefers the `API` its `__init__.py` exports, falling back to finding the one
    `RecipeApi` subclass defined in its `api.py`.
    """
    api_class = getattr(package, 'API', None)
    if api_class is not None:
        if not (
            isinstance(api_class, type) and issubclass(api_class, RecipeApi)
        ):
            raise RuntimeError(
                f"recipe module '{module_id.name}' exports API which is not a "
                'subclass of RecipeApi'
            )
        return api_class
    api_module = importlib.import_module(f'{module_id.package}.api')
    return _find_api_class(api_module, module_id.name)


def _module_test_api_class(
    package: types.ModuleType, module_id: ModuleId
) -> type[RecipeTestApi]:
    """Return a module's `RecipeTestApi` subclass, or the base class.

    Prefers the `TEST_API` its `__init__.py` exports, falling back to finding
    the (optional) `RecipeTestApi` subclass defined in its `test_api.py`.
    """
    test_api_class = getattr(package, 'TEST_API', None)
    if test_api_class is not None:
        if not (
            isinstance(test_api_class, type)
            and issubclass(test_api_class, RecipeTestApi)
        ):
            raise RuntimeError(
                f"recipe module '{module_id.name}' exports TEST_API which is "
                'not a subclass of RecipeTestApi'
            )
        return test_api_class
    module_dir = recipes_repo.get(module_id.repo).modules_dir / module_id.name
    if not (module_dir / 'test_api.py').exists():
        # Modules without a test_api.py contribute the base api (no helpers).
        return RecipeTestApi
    test_module = importlib.import_module(f'{module_id.package}.test_api')
    return _find_test_api_class(test_module, module_id.name)


# Field names from the base api classes, which are not DEPS.
_BASE_API_FIELDS: frozenset[str] = frozenset(
    set(typing.get_type_hints(RecipeScriptApi))
    | set(typing.get_type_hints(RecipeTestApi))
)


def check_module_property_keys(properties: Mapping[str, object]) -> None:
    """Rejects a module's properties keyed by its bare name.

    A module's block is `$<repo>/<module>`, so one keyed `$<module>` would be
    read by no module, and the module would run on its defaults.

    Args:
        properties: The run's input properties.

    Raises:
        ValueError: A key is the bare name of a module of a known repository.
    """
    bare = [k for k in properties if k.startswith('$') and '/' not in k]
    if not bare:
        return
    for key in bare:
        qualified = [
            f'${repo.name}/{key[1:]}'
            for repo in recipes_repo.repos()
            if key[1:] in repo.module_names()
        ]
        if qualified:
            raise ValueError(
                f'use {" or ".join(f"`{q}`" for q in qualified)}, not `{key}`'
            )


def parse_deps_spec(
    deps_spec: object, *, source: str, repo: str
) -> dict[str, ModuleId]:
    """Normalise a `DEPS` (or `TEST_DEPS`) specification.

    Two forms are accepted:

        DEPS = ['module', 'repo/other_module']

        @dataclass
        class DEPS(RecipeScriptApi):
            module: module.API
            other_name: other_module.API

    A module is named `module` in the repository the recipe or module is in,
    and `repo/module` in another. Either way its local name is `module`. A
    module of another repository may only be used if the recipe's or module's
    repository depends on that one.

    Args:
      deps_spec: The deps specification.
      source: Source file where the specification lives, for errors.
      repo: The repository the recipe or module is in.

    Returns `{local_name: module}`.

    Raises:
      recipes_repo.UndeclaredDependencyError: A module is of a repository
        `repo` does not depend on.
    """
    if dataclasses.is_dataclass(deps_spec):
        deps = _parse_deps_class(deps_spec, source)
    elif not deps_spec:
        deps = {}
    elif isinstance(deps_spec, Sequence) and not isinstance(deps_spec, str):
        deps = {}
        for spec in deps_spec:
            module_id = ModuleId.parse(spec, repo)
            if module_id.name in deps:
                raise ValueError(
                    f'You specified two dependencies with the name '
                    f'{module_id.name} in {source}'
                )
            deps[module_id.name] = module_id
    else:
        raise TypeError(
            f'DEPS in {source} must be a list of module names or a dataclass; '
            f'got {deps_spec!r}'
        )
    declaring = recipes_repo.get(repo)
    for module_id in deps.values():
        if not declaring.may_use(module_id.repo):
            raise recipes_repo.UndeclaredDependencyError(
                f'{source} uses {module_id}, but the {repo} repository does '
                f'not depend on {module_id.repo}'
            )
    return deps


def _parse_deps_class(deps_spec: type, source: str) -> dict[str, ModuleId]:
    """Validate a `DEPS`/`TEST_DEPS` dataclass and return its deps.

    Each field's annotation must be a class from a recipe module (normally
    `<module>.API` or `<module>.TEST_API`); the module it was defined in names
    the dependency, and the field name is its local name.
    """
    for name, member in vars(deps_spec).items():
        if name.startswith('__') and name.endswith('__'):
            continue
        if inspect.isfunction(member) or isinstance(
            member, (classmethod, staticmethod, property)
        ):
            raise ValueError(
                f"Cannot define custom method '{name}' on "
                f'{deps_spec.__name__} in {source}. {deps_spec.__name__} is '
                'only used for type hinting and custom methods will not be '
                'available at runtime.'
            )

    deps = {}
    # No `globalns`: each class's annotations resolve against its own module,
    # which holds a recipe's imports since recipes are imported normally.
    for field_name, ann in typing.get_type_hints(deps_spec).items():
        if field_name in _BASE_API_FIELDS:
            continue
        module_id = ModuleId.from_package(getattr(ann, '__module__', ''))
        if module_id is None:
            raise ValueError(
                f"Cannot infer DEPS path from {ann!r} in field '{field_name}' "
                f'of {deps_spec.__name__} in {source}'
            )
        deps[field_name] = module_id
    return deps


def _repo_of(module: types.ModuleType) -> str:
    """The name of the repository a recipe or recipe module is in.

    Modules that are in none, such as a test's stand-ins, are in the main
    repository.
    """
    parts = module.__name__.split('.')
    if len(parts) >= 3 and parts[0] in (
        recipes_repo.MODULES_PKG,
        recipes_repo.RECIPES_PKG,
    ):
        return parts[1]
    return recipes_repo.BROWSER.name


def _module_deps(package: types.ModuleType) -> dict[str, ModuleId]:
    """A recipe module's normalised `DEPS`."""
    return parse_deps_spec(
        getattr(package, 'DEPS', ()),
        source=str(package.__file__),
        repo=_repo_of(package),
    )


def recipe_test_deps(recipe: types.ModuleType) -> dict[str, ModuleId]:
    """A recipe's normalised `TEST_DEPS`, falling back to its `DEPS`."""
    spec = getattr(recipe, 'TEST_DEPS', None) or getattr(recipe, 'DEPS', ())
    return parse_deps_spec(
        spec, source=str(recipe.__file__), repo=_repo_of(recipe)
    )


def instantiate_test_module(
    module_id: ModuleId,
    chain: list[ModuleId],
    cache: dict[ModuleId, RecipeTestApi],
) -> RecipeTestApi:
    """Instantiate a module's TEST_API, wiring its DEPS onto `.m` (cached).

    Every run builds these, not just simulated ones: a module reaches its own
    test api as `self.test_api` to describe what its steps should return under
    simulation (`step_test_data=`), so the attribute has to be there in
    production too.
    """
    if module_id in cache:
        return cache[module_id]
    if module_id in chain:
        cycle = ' -> '.join(str(m) for m in [*chain, module_id])
        raise RuntimeError(f'cyclical DEPS detected: {cycle}')

    _ensure_protos()
    package = importlib.import_module(module_id.package)
    inst = _module_test_api_class(package, module_id)(module=module_id.name)
    for local_name, dep_id in _module_deps(package).items():
        setattr(
            inst.m,
            local_name,
            instantiate_test_module(dep_id, [*chain, module_id], cache),
        )
    setattr(inst.m, module_id.name, inst)
    cache[module_id] = inst
    return inst


def build_root_test_api(recipe: types.ModuleType) -> RecipeTestApi:
    """Build the `api` passed to a recipe's `GenTests`.

    Each of the recipe's `TEST_DEPS` (or, absent those, `DEPS`) is injected
    under its local name. A dataclass `TEST_DEPS` is instantiated with them.
    """
    cache: dict[ModuleId, RecipeTestApi] = {}
    deps = {
        local_name: instantiate_test_module(dep_name, [], cache)
        for local_name, dep_name in recipe_test_deps(recipe).items()
    }
    test_deps_cls = getattr(recipe, 'TEST_DEPS', None)
    if dataclasses.is_dataclass(test_deps_cls):
        return test_deps_cls(**deps)
    root = RecipeTestApi(module=None)
    for local_name, dep in deps.items():
        setattr(root, local_name, dep)
    return root


def _load_config_ctx(module_id: ModuleId):
    """Return the `ConfigContext` from a module's `config.py`, or None.

    A module opts into the config system by defining a `config.py` that assigns
    exactly one `config_item_context(...)` result at module scope (the module's
    CONFIG_CTX). Modules without a `config.py` return None (they have no
    config). See the "Configs" section of README.md.
    """
    repo = recipes_repo.get(module_id.repo)
    config_path = repo.modules_dir / module_id.name / 'config.py'
    if not config_path.exists():
        return None
    _ensure_protos()
    from config import ConfigContext

    config_module = importlib.import_module(f'{module_id.package}.config')
    contexts = [
        value
        for value in vars(config_module).values()
        if isinstance(value, ConfigContext)
    ]
    if len(contexts) != 1:
        raise RuntimeError(
            f"recipe module '{module_id.name}' has a config.py but defines "
            f'{len(contexts)} config contexts; expected exactly one '
            '(from config_item_context(...))'
        )
    return contexts[0]


class _Engine:
    """Resolves DEPS and instantiates module APIs, caching by module."""

    def __init__(
        self, workspace: str | Path | None = None, test: object | None = None
    ) -> None:
        _ensure_on_sys_path()
        # Simulation context, or None in production. When set, the engine runs
        # in test mode: it seeds this onto every module (so the seam modules
        # simulate I/O) and does not touch the real cwd.
        self._test = test

        # Root directory the job runs in. Recipe paths (b/src, out, ...) are
        # derived from it by the `path` module. In test mode this value is
        # never actually read: `PathApi`'s properties branch on `self._test`
        # directly and return a `[WORKSPACE]`-rooted `config_types.Path`
        # instead.
        if self._test is not None:
            self._workspace = Path.cwd()
        elif workspace:
            self._workspace = Path(workspace).expanduser().resolve()
            self._workspace.mkdir(parents=True, exist_ok=True)
            # Run from the workspace so every subprocess the recipes launch
            # inherits it as their cwd.
            os.chdir(self._workspace)
        else:
            self._workspace = Path.cwd()
        # The run's input property JSON and environment, seeded by
        # `run_loaded_recipe` before any module is instantiated. A module's
        # `PROPERTIES`/`ENV_PROPERTIES` are bound from these (see
        # `_module_property_args`). Empty defaults let tests instantiate a
        # module directly (without a recipe) -- a module then just sees its
        # proto defaults.
        self._properties: dict[str, object] = {}
        self._environ: Mapping[str, str] = {}
        # The run's stack of open steps, shared by every module so `step` and
        # `futures` reach the same one without depending on each other.
        self._step_stack = StepStack(self._finalise_step)
        # The build's output properties, as exported by the steps closed so
        # far; a later step's value for a key replaces an earlier one's.
        self.output_properties: dict[str, object] = {}
        # module -> instantiated RecipeApi (one instance per run).
        self._cache: dict[ModuleId, RecipeApi] = {}
        # module -> instantiated RecipeTestApi, attached to each module as its
        # `test_api` (see `instantiate_test_module`).
        self._test_api_cache: dict[ModuleId, RecipeTestApi] = {}

    def _finalise_step(
        self, step_data: StepData, properties: dict[str, object]
    ) -> None:
        """Export the output properties of a step that just closed."""
        self.output_properties.update(properties)
        if self._test is not None and properties:
            self._test.step_runner.record_output_properties(
                step_data.name, properties
            )

    def _module_property_args(
        self, module_id: ModuleId, package: types.ModuleType
    ) -> list[object]:
        """Bind a module's declared `PROPERTIES`/`ENV_PROPERTIES` messages.

        Mirrors the recipe-level binding in `_run_steps`, but for a recipe
        module. A module opts in by declaring `PROPERTIES` and/or
        `ENV_PROPERTIES` (protobuf message classes) in its `__init__.py`; the
        engine passes the bound messages positionally to the module's
        `RecipeApi.__init__`, in the same order `RunSteps` receives them:

            neither                 -> API()
            PROPERTIES              -> API(properties)
            PROPERTIES + ENV_PROPS  -> API(properties, env_properties)
            ENV_PROPERTIES          -> API(env_properties)

        A module's `PROPERTIES` are namespaced: they are read from the
        `$<repo>/<module>` block of the input property JSON, so per-module
        input is kept separate from the recipe's own top-level properties.
        `ENV_PROPERTIES` are read from the environment with keys upper-cased.
        Both decode with unknown fields ignored.
        """
        properties_def = getattr(package, 'PROPERTIES', None)
        env_properties_def = getattr(package, 'ENV_PROPERTIES', None)

        args: list[object] = []
        if properties_def is not None:
            if not proto_support.is_message_class(properties_def):
                raise TypeError(
                    f"module '{module_id.name}' PROPERTIES must be a protobuf "
                    f'message class; got {properties_def!r}'
                )
            block = self._properties.get(f'${module_id}', {})
            args.append(
                jsonpb.ParseDict(
                    block, properties_def(), ignore_unknown_fields=True
                )
            )
        if env_properties_def is not None:
            args.append(
                jsonpb.ParseDict(
                    {k.upper(): v for k, v in self._environ.items()},
                    env_properties_def(),
                    ignore_unknown_fields=True,
                )
            )
        return args

    def _instantiate_module(
        self, module_id: ModuleId, chain: list[ModuleId]
    ) -> RecipeApi:
        if module_id in self._cache:
            return self._cache[module_id]
        if module_id in chain:
            cycle = ' -> '.join(str(m) for m in [*chain, module_id])
            raise RuntimeError(f'cyclical DEPS detected: {cycle}')

        # A module's __init__.py/api.py may import its typed PROPERTIES message
        # from `PB`, so the proto package must exist before we import it.
        _ensure_protos()
        package = importlib.import_module(module_id.package)
        api_class = _module_api_class(package, module_id)

        inst = api_class(*self._module_property_args(module_id, package))
        # Seed engine-provided values (workspace, and the
        # module's name and config context) so modules can use them. setattr
        # keeps the engine out of the instance's protected members directly.
        setattr(inst, '_workspace', self._workspace)
        setattr(inst, '_step_stack', self._step_stack)
        setattr(inst, '_module_name', module_id.name)
        setattr(inst, '_module_dir', Path(package.__file__).resolve().parent)
        setattr(inst, '_config_ctx', _load_config_ctx(module_id))
        inst.test_api = instantiate_test_module(
            module_id, [], self._test_api_cache
        )
        for local_name, dep_id in _module_deps(package).items():
            setattr(
                inst.m,
                local_name,
                self._instantiate_module(dep_id, [*chain, module_id]),
            )
        # A module can reach itself via `self.m.<own_name>`.
        setattr(inst.m, module_id.name, inst)

        # Seed the simulation context (test mode only) after DEPS are wired but
        # before initialise(), so a module's initialise() can already use the
        # seam modules (e.g. depot_tools reading api.platform.is_win).
        if self._test is not None:
            setattr(inst, '_test', self._test)

        inst.initialise()
        self._cache[module_id] = inst
        return inst

    def use_temp_dir(self) -> None:
        """Gives the job its own temp dir, the path module's `temp_dir`, as a
        luciexe host does: every step inherits it, and the engine's own
        temporary files go there too."""
        path_id = ModuleId(recipes_repo.BASE.name, 'path')
        temp_dir = Path(self._instantiate_module(path_id, []).temp_dir)
        temp_dir.mkdir(parents=True, exist_ok=True)
        for var in TEMP_DIR_ENV_VARS:
            os.environ[var] = str(temp_dir)
        # `tempfile` caches the temp dir it found first.
        tempfile.tempdir = None

    def mark_environ(self) -> None:
        """Sets `RECIPES_ENGINE_ENV_VAR`, which every step inherits."""
        os.environ[RECIPES_ENGINE_ENV_VAR] = '1'

    def run_recipe(
        self,
        recipe_name: str,
        properties: dict[str, object] | None = None,
        repo: recipes_repo.RecipesRepo = recipes_repo.BROWSER,
    ) -> result_pb.RawResult:
        """Runs a recipe of a repository, the main one unless told otherwise."""
        return self.run_loaded_recipe(
            _import_recipe(recipe_name, repo), recipe_name, properties
        )

    def run_loaded_recipe(
        self,
        recipe: types.ModuleType,
        recipe_name: str,
        properties: dict[str, object] | None = None,
    ) -> result_pb.RawResult:
        """Run an already-imported *recipe* module's `RunSteps`.

        Splits the import from the run so the test runner can import a recipe
        once (from either `recipes/` or a module's `examples/`) and drive it.

        Returns the recipe's result. `RunSteps` returning None is a
        `SUCCESS`, and returning a `RawResult` sets the result directly. A
        `StepFailure` escaping it is a `FAILURE` with the failure's reason as
        the summary; any other exception is an `INFRA_FAILURE`.
        """
        # Late proto import: the `PB` package is compiled on first use.
        from PB.recipe_engine import result as result_pb

        # Seed the run's input before instantiating any module, so a module's
        # PROPERTIES/ENV_PROPERTIES can be bound from it (see
        # `_module_property_args`). In test mode ENV_PROPERTIES is sourced from
        # the simulated environment so expectations don't depend on host env.
        self._properties = properties or {}
        check_module_property_keys(self._properties)
        self._environ = self._test.env if self._test is not None else os.environ

        run_steps = getattr(recipe, 'RunSteps', None)
        if run_steps is None:
            raise RuntimeError(f"recipe '{recipe_name}' is missing RunSteps")

        result = result_pb.RawResult()
        recipe_file = Path(recipe.__file__).resolve()
        resources_dir = recipe_file.parent / f'{recipe_file.stem}.resources'
        deps_spec = getattr(recipe, 'DEPS', ())
        try:
            deps = {
                local_name: self._instantiate_module(dep_id, [])
                for local_name, dep_id in parse_deps_spec(
                    deps_spec, source=str(recipe_file), repo=_repo_of(recipe)
                ).items()
            }
            if dataclasses.is_dataclass(deps_spec):
                api = deps_spec(self._test, recipe_name, resources_dir, **deps)
            else:
                api = RecipeScriptApi(self._test, recipe_name, resources_dir)
                for local_name, dep in deps.items():
                    setattr(api, local_name, dep)
        except Exception as ex:  # pylint: disable=broad-except
            if self._test is None:
                logging.exception('Uncaught exception while loading recipe')
            self._step_stack.unwind()
            result.status = result_pb.INFRA_FAILURE
            result.summary_markdown = 'Uncaught exception: ' + repr(ex)
            return result

        try:
            try:
                raw_result = _run_steps(
                    run_steps,
                    api,
                    self._properties,
                    self._environ,
                    getattr(recipe, 'PROPERTIES', None),
                    getattr(recipe, 'ENV_PROPERTIES', None),
                )
                if raw_result is None:
                    result.status = result_pb.SUCCESS
                # Notify user that they used the wrong recipe return type.
                elif not isinstance(raw_result, result_pb.RawResult):
                    result.status = result_pb.FAILURE
                    result.summary_markdown = (
                        '"%r" is not a valid return type for recipes. Did you '
                        'mean to use "RawResult"?' % (type(raw_result),)
                    )
                elif (
                    len(raw_result.summary_markdown.encode('utf-8'))
                    > MAX_SUMMARY_MARKDOWN_SIZE
                ):
                    result.status = result_pb.FAILURE
                    result.summary_markdown = (
                        'summary_markdown is greater than '
                        f'{MAX_SUMMARY_MARKDOWN_SIZE} bytes '
                        f'({len(raw_result.summary_markdown.encode("utf-8"))}'
                        f' > {MAX_SUMMARY_MARKDOWN_SIZE})'
                    )
                else:
                    result.CopyFrom(raw_result)
            finally:
                # Closes the last step, then the root, which waits for any work
                # the recipe spawned and never collected. A recipe that fails
                # partway unwinds the same way, so nothing is left running.
                self._step_stack.unwind()

        except StepFailure as ex:
            result.status = result_pb.FAILURE
            reason = ex.reason
            max_size = MAX_SUMMARY_MARKDOWN_SIZE - 25
            if len(reason.encode('utf-8')) > max_size:
                reason = reason[: max_size - 15] + '...\n(truncated)'
            result.summary_markdown = reason

        # All other exceptions are reported to the user and are fatal.
        except Exception as ex:  # pylint: disable=broad-except
            if self._test is None:
                logging.exception('Uncaught exception')
            result.status = result_pb.INFRA_FAILURE
            result.summary_markdown = 'Uncaught Exception: ' + repr(ex)

        return result


def _import_recipe(
    recipe_name: str, repo: recipes_repo.RecipesRepo = recipes_repo.BROWSER
) -> types.ModuleType:
    """Import a recipe by its `/`-separated id, from a repository.

    Ids whose first segment is a recipe module (e.g. `step/examples/full`) load
    from `recipe_modules/`; all others load from `recipes/` (e.g.
    `toolchains/rust/package_rust`). The ids on the command line are the main
    repository's.
    """
    _ensure_on_sys_path()
    # Recipes import their PROPERTIES/ENV_PROPERTIES messages from `PB`, so the
    # proto package must exist before the recipe module is imported.
    _ensure_protos()
    module_path = recipe_name.replace('/', '.')
    first = recipe_name.split('/', 1)[0]
    pkg = (
        recipes_repo.MODULES_PKG
        if first in repo.module_names()
        else recipes_repo.RECIPES_PKG
    )
    return importlib.import_module(f'{pkg}.{repo.name}.{module_path}')


def _run_steps(
    run_steps: object,
    api: object,
    properties: dict[str, object],
    environ: Mapping[str, str],
    properties_def: type | None,
    env_properties_def: type | None,
) -> object:
    """Bind input into typed messages and invoke a recipe's `RunSteps`.

    `PROPERTIES` and `ENV_PROPERTIES` are protobuf message classes, and the
    arguments passed after `api` are determined by which are declared:

        neither                 -> RunSteps(api)
        PROPERTIES              -> RunSteps(api, properties)
        PROPERTIES + ENV_PROPS  -> RunSteps(api, properties, env_properties)
        ENV_PROPERTIES          -> RunSteps(api, env_properties)

    `PROPERTIES` is decoded from the input property JSON with reserved
    (`$`-prefixed) keys removed; `ENV_PROPERTIES` is decoded from the
    environment with keys upper-cased. Both use JSONPB with unknown fields
    ignored, so extra input (e.g. every unrelated env var) is dropped.
    """
    if properties_def is not None and not proto_support.is_message_class(
        properties_def
    ):
        raise TypeError(
            'PROPERTIES must be a protobuf message class; got '
            f'{properties_def!r}'
        )

    args = [api]
    if proto_support.is_message_class(properties_def):
        properties_without_reserved = {
            k: v for k, v in properties.items() if not k.startswith('$')
        }
        args.append(
            jsonpb.ParseDict(
                properties_without_reserved,
                properties_def(),
                ignore_unknown_fields=True,
            )
        )
    if env_properties_def is not None:
        args.append(
            jsonpb.ParseDict(
                {k.upper(): v for k, v in environ.items()},
                env_properties_def(),
                ignore_unknown_fields=True,
            )
        )
    return run_steps(*args)


def _repo_root_type(value: str) -> str:
    # Absolute at once, as the engine moves into the workspace later.
    return os.path.abspath(os.path.expanduser(value))


def add_repo_arguments(parser: argparse.ArgumentParser) -> None:
    """Adds `--recipes-repo`, which makes another repository known."""
    parser.add_argument(
        '--recipes-repo',
        action='append',
        default=[],
        type=_repo_root_type,
        metavar='PATH',
        help=(
            'The root of a recipes repository, which has a recipes.cfg; its '
            'recipes and recipe modules can be run and tested, and it may '
            'depend on the repositories the engine has or is given. '
            'Repeatable.'
        ),
    )


def register_repos(parser: argparse.ArgumentParser, roots: list[str]) -> None:
    """Makes the repositories at `--recipes-repo` roots known.

    This must run before anything imports a recipe module or compiles the
    protos, which see the repositories known at the time.

    Args:
        parser: The command line's parser, to report a bad repository with.
        roots: The roots given.
    """
    try:
        recipes_repo.register(
            recipes_repo.load_config(Path(root)) for root in roots
        )
    except recipes_repo.BadRepoError as e:
        parser.error(str(e))


def main(argv: list[str] | None = None) -> int:
    argv = sys.argv[1:] if argv is None else list(argv)
    # `engine.py test run|train|list [...]` dispatches to the simulation-test
    # runner; everything else runs a recipe (the original CLI, unchanged).
    if argv and argv[0] == 'test':
        # Imported via importlib (not a plain `import`) so there is no static
        # engine -> recipe_test_runner import edge: the runner imports engine,
        # and this keeps that dependency one-directional (no import cycle).
        runner = importlib.import_module('recipe_test_runner')
        return runner.main(argv[1:])

    parser = argparse.ArgumentParser(description='Run a Brave recipe.')
    parser.add_argument(
        'recipe',
        help=(
            'Recipe name under recipes/ of the main repository '
            '(e.g. toolchains/rust/package_rust)'
        ),
    )
    prop_group = parser.add_mutually_exclusive_group()
    prop_group.add_argument(
        '--properties-file',
        dest='properties',
        type=_properties_file_type,
        help=(
            'A file containing a json blob of properties. Pass "-" to read '
            'from stdin'
        ),
    )
    prop_group.add_argument(
        '--properties',
        type=_properties_type,
        help='A json string containing the properties',
    )
    parser.add_argument(
        '--output-result-json',
        type=os.path.abspath,
        help='The file to write the JSON serialized result of the recipe to',
    )
    parser.add_argument(
        '--output',
        type=_valid_output,
        help=(
            'Path to write the final build.proto state to. The path extension '
            'MUST be one of (.pb, .json, .textpb). This will decide the '
            'encoding of the final build proto state.'
        ),
    )
    parser.add_argument(
        '--workspace',
        default=None,
        help='Root directory the job runs in; recipe paths '
        '(b/src, out, ...) are relative to it; '
        'created if missing (default: current directory)',
    )
    add_repo_arguments(parser)
    parser.add_argument(
        '--main-repo',
        default=recipes_repo.BROWSER.name,
        metavar='NAME',
        help=(
            'The repository the recipe is in (default: %(default)s), which '
            'may be one given with --recipes-repo'
        ),
    )
    parser.add_argument(
        '--verbose', action='store_true', help='Enable verbose (debug) logging'
    )
    parser.set_defaults(properties={})
    args = parser.parse_args(argv)
    register_repos(parser, args.recipes_repo)
    try:
        main_repo = recipes_repo.get(args.main_repo)
    except recipes_repo.UnknownRepoError as e:
        parser.error(str(e))

    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO)
    job = _Engine(args.workspace)
    job.use_temp_dir()
    job.mark_environ()
    raw_result = job.run_recipe(args.recipe, args.properties, main_repo)
    _write_outputs(args, raw_result, job.output_properties)

    # Late proto import: the `PB` package is compiled on first use.
    from PB.recipe_engine import result as result_pb

    return 0 if raw_result.status == result_pb.SUCCESS else 1


def _properties_file_type(filename: str) -> dict[str, object]:
    with (
        sys.stdin if filename == '-' else open(filename, encoding='utf-8')
    ) as fil:
        obj = json.load(fil)
        if not isinstance(obj, dict):
            raise argparse.ArgumentTypeError(
                'must contain a JSON object, i.e. `{}`.'
            )
        return obj


def _properties_type(value: str) -> dict[str, object]:
    obj = json.loads(value)
    if not isinstance(obj, dict):
        raise argparse.ArgumentTypeError(
            'must contain a JSON object, i.e. `{}`.'
        )
    return obj


def _valid_output(output: str) -> str:
    _, ext = os.path.splitext(output)
    allowed_exts = ('.pb', '.json', '.textpb')
    if ext not in allowed_exts:
        raise argparse.ArgumentTypeError(
            'Extension of output path must be one of '
            'one of %s; Got %s' % (allowed_exts, ext)
        )
    # Absolute now, as the engine moves into the workspace before writing it.
    return os.path.abspath(output)


def _write_outputs(
    args: argparse.Namespace,
    raw_result: result_pb.RawResult,
    output_properties: dict[str, object],
) -> None:
    """Write the run's result and final build to the files *args* asked for.

    `--output-result-json` gets the legacy `Result`, and `--output` the final
    `Build`: its status, summary and output properties.
    """
    # Late proto import: the `PB` package is compiled on first use.
    from PB.recipe_engine import build as build_pb
    import legacy

    if args.output_result_json:
        result = legacy.to_legacy_result(raw_result)
        with open(args.output_result_json, 'w', encoding='utf-8') as fil:
            fil.write(
                str(
                    jsonpb.MessageToJson(
                        result, always_print_fields_with_no_presence=True
                    )
                )
            )

    if args.output:
        final_build = build_pb.Build(
            status=raw_result.status,
            summary_markdown=raw_result.summary_markdown,
        )
        final_build.output.properties.update(output_properties)
        if args.output.endswith('.pb'):
            out = final_build.SerializeToString(deterministic=True)
        elif args.output.endswith('.json'):
            out = jsonpb.MessageToJson(
                final_build,
                preserving_proto_field_name=True,
                sort_keys=True,
                indent=2,
            ).encode('utf-8')
        else:
            out = textpb.MessageToString(final_build).encode('utf-8')
        with open(args.output, 'wb') as f:
            f.write(out)


if __name__ == '__main__':
    sys.exit(main())
