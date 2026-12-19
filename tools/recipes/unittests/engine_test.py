#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for the recipe engine's DEPS resolution and property binding."""

# White-box tests: they exercise engine internals (`_Engine`,
# `_instantiate_module`, `_run_steps`, ...), so protected-access is
# intentional.
# pylint: disable=protected-access

import contextlib
from dataclasses import dataclass
import json
import os
import shutil
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# pylint: disable=wrong-import-position
import engine
from recipe_api import RecipeApi, RecipeScriptApi
from recipe_test_api import RecipeTestApi

engine._ensure_on_sys_path()
engine._ensure_protos()
import recipe_modules.base.platform as platform_module  # noqa: E402
import recipe_modules.base.step as step_module  # noqa: E402
import recipes_repo  # noqa: E402
from recipes_repo import ModuleId  # noqa: E402


def _module(name: str) -> ModuleId:
    """The module of a name, in the repository that has one, or browser."""
    repo = next(
        (r for r in recipes_repo.repos() if name in r.module_names()),
        recipes_repo.BROWSER,
    )
    return ModuleId(repo.name, name)


@contextlib.contextmanager
def _real_git_cache():
    """Point `GIT_CACHE_PATH` at a real directory for the duration of a test.

    Instantiating `chromium_checkout` outside a simulated run also
    instantiates `git_cache`, which validates `GIT_CACHE_PATH` against the
    real environment as soon as it's constructed. Tests that only exercise the
    engine's generic DEPS/test_api wiring don't care about the cache itself,
    so this keeps them from depending on whatever (if anything) the host
    happens to have configured.
    """
    with tempfile.TemporaryDirectory() as tmp:
        with mock.patch.dict(os.environ, {'GIT_CACHE_PATH': tmp}):
            yield


def _fake_recipe(**attrs) -> types.ModuleType:
    """A stand-in recipe module carrying *attrs* (e.g. `DEPS`)."""
    recipe = types.ModuleType('fake_recipe')
    recipe.__file__ = 'fake_recipe.py'
    recipe.__dict__.update(attrs)
    return recipe


class DepsResolutionTest(unittest.TestCase):
    """The engine wires a module's DEPS onto its injection site."""

    def test_wires_deps_onto_injection_site(self):
        with _real_git_cache():
            cc = engine._Engine()._instantiate_module(
                _module('chromium_checkout'), []
            )
        self.assertTrue(hasattr(cc.m, 'depot_tools'))
        self.assertTrue(hasattr(cc.m, 'step'))
        # A module can reach itself via self.m.<own_name>.
        self.assertIs(cc.m.chromium_checkout, cc)

    def test_instances_are_cached_and_shared(self):
        eng = engine._Engine()
        with _real_git_cache():
            cc = eng._instantiate_module(_module('chromium_checkout'), [])
            dt = eng._instantiate_module(_module('depot_tools'), [])
        # chromium_checkout and depot_tools share one `step` instance.
        self.assertIs(cc.m.step, dt.m.step)


class TestApiInjectionTest(unittest.TestCase):
    """Every module is given its own TEST_API, in production runs too.

    A module reaches it as `self.test_api` to describe what its steps should
    return under simulation (`step_test_data=`), so it has to be there whether
    or not the run is simulated.
    """

    def test_module_gets_its_own_test_api(self):
        with _real_git_cache():
            cc = engine._Engine()._instantiate_module(
                _module('chromium_checkout'), []
            )
        self.assertIsInstance(cc.test_api, RecipeTestApi)
        # It is the chromium_checkout test api, not the base class.
        self.assertTrue(hasattr(cc.test_api, 'with_git_cache'))

    def test_module_without_a_test_api_gets_the_base(self):
        context = engine._Engine()._instantiate_module(_module('context'), [])
        self.assertIs(type(context.test_api), RecipeTestApi)

    def test_deps_are_wired_onto_m(self):
        cache = {}
        cc = engine.instantiate_test_module(
            _module('chromium_checkout'), [], cache
        )
        # chromium_checkout's DEPS test apis are reachable via .m.
        self.assertTrue(hasattr(cc.m, 'env'))
        self.assertTrue(hasattr(cc.m, 'path'))
        # Cached instances are shared.
        self.assertIs(
            engine.instantiate_test_module(_module('path'), [], cache),
            cc.m.path,
        )

    def test_root_api_exposes_dep_helpers(self):
        root = engine.build_root_test_api(
            _fake_recipe(DEPS=['base/platform', 'base/step'])
        )
        # api.platform.name(...) and api.step.data(...) resolve to the module
        # test apis.
        self.assertEqual(
            root.platform.name('mac').mod_data['platform']['name'], 'mac'
        )
        self.assertIn('s', root.step.data('s', retcode=2).step_data)


class ParseDepsSpecTest(unittest.TestCase):
    """parse_deps_spec accepts a list of names or a dataclass."""

    def test_list(self):
        self.assertEqual(
            engine.parse_deps_spec(
                ['path', 'step'], source='x.py', repo='base'
            ),
            {'path': _module('path'), 'step': _module('step')},
        )

    def test_empty(self):
        self.assertEqual(
            engine.parse_deps_spec((), source='x.py', repo='browser'), {}
        )

    def test_dataclass_maps_field_to_module(self):
        @dataclass
        class DEPS(RecipeScriptApi):
            plat: platform_module.API
            step: step_module.API

        # Base class fields are not deps; a field may rename its module.
        self.assertEqual(
            engine.parse_deps_spec(DEPS, source='x.py', repo='browser'),
            {'plat': _module('platform'), 'step': _module('step')},
        )

    def test_dataclass_test_deps(self):
        @dataclass
        class TEST_DEPS(RecipeTestApi):
            platform: platform_module.TEST_API

        self.assertEqual(
            engine.parse_deps_spec(TEST_DEPS, source='x.py', repo='browser'),
            {'platform': _module('platform')},
        )

    def test_custom_method_raises(self):
        @dataclass
        class DEPS(RecipeScriptApi):
            def my_helper(self):
                pass

        with self.assertRaisesRegex(
            ValueError, "Cannot define custom method 'my_helper' on DEPS"
        ):
            engine.parse_deps_spec(DEPS, source='x.py', repo='browser')

    def test_non_module_annotation_raises(self):
        @dataclass
        class DEPS(RecipeScriptApi):
            thing: int

        with self.assertRaisesRegex(ValueError, "field 'thing'"):
            engine.parse_deps_spec(DEPS, source='x.py', repo='browser')

    def test_another_repo_s_module(self):
        self.assertEqual(
            engine.parse_deps_spec(
                ['cas', 'base/step'], source='x.py', repo='browser'
            ),
            {
                'cas': ModuleId('browser', 'cas'),
                'step': ModuleId('base', 'step'),
            },
        )

    def test_a_repo_it_does_not_depend_on_raises(self):
        for spec, repo in (
            (['other/step'], 'browser'),
            (['browser/cas'], 'base'),
        ):
            with (
                self.subTest(spec),
                self.assertRaisesRegex(
                    recipes_repo.UndeclaredDependencyError,
                    f'the {repo} repository does not depend on',
                ),
            ):
                engine.parse_deps_spec(spec, source='x.py', repo=repo)

    def test_a_dataclass_naming_an_undeclared_repo_raises(self):
        @dataclass
        class DEPS(RecipeScriptApi):
            step: step_module.API

        # step is base's; base may use it, and so may browser, which depends
        # on base, but a repository depending on nothing else may not.
        other = recipes_repo.RecipesRepo('other', Path('/nowhere'))
        repos = {r.name: r for r in recipes_repo.repos()}
        repos[other.name] = other
        with (
            mock.patch.object(recipes_repo, '_repos', repos),
            self.assertRaises(recipes_repo.UndeclaredDependencyError),
        ):
            engine.parse_deps_spec(DEPS, source='x.py', repo='other')

    def test_two_deps_with_one_name_raise(self):
        with self.assertRaisesRegex(ValueError, 'two dependencies'):
            engine.parse_deps_spec(
                ['step', 'other/step'], source='x.py', repo='browser'
            )

    def test_other_types_raise(self):
        with self.assertRaises(TypeError):
            engine.parse_deps_spec('step', source='x.py', repo='browser')


class DataclassDepsTest(unittest.TestCase):
    """A dataclass DEPS/TEST_DEPS is instantiated as the recipe's api."""

    def test_run_steps_receives_deps_instance(self):
        @dataclass
        class DEPS(RecipeScriptApi):
            plat: platform_module.API

        captured = []
        recipe = _fake_recipe(DEPS=DEPS, RunSteps=captured.append)
        eng = engine._Engine()
        eng.run_loaded_recipe(recipe, 'fake_recipe')
        self.assertEqual(len(captured), 1)
        api = captured[0]
        self.assertIsInstance(api, DEPS)
        self.assertIs(
            api.plat, eng._instantiate_module(_module('platform'), [])
        )
        self.assertEqual(api._recipe_name, 'fake_recipe')
        with self.assertRaisesRegex(AttributeError, 'DEPS'):
            _ = api.step

    def test_root_test_api_is_test_deps_instance(self):
        @dataclass
        class TEST_DEPS(RecipeTestApi):
            platform: platform_module.TEST_API

        root = engine.build_root_test_api(
            _fake_recipe(
                DEPS=['base/platform', 'base/step'], TEST_DEPS=TEST_DEPS
            )
        )
        self.assertIsInstance(root, TEST_DEPS)
        self.assertEqual(
            root.platform.name('mac').mod_data['platform']['name'], 'mac'
        )
        # Set up as a root api even though the dataclass __init__ skips ours.
        self.assertIs(root.m, root)
        # TEST_DEPS, not DEPS, decides what GenTests gets.
        with self.assertRaises(AttributeError):
            _ = root.step


class ModuleApiExportTest(unittest.TestCase):
    """A module's exported API/TEST_API is preferred, and must subclass."""

    def test_exports_are_used(self):
        self.assertIs(
            engine._module_api_class(step_module, _module('step')),
            step_module.API,
        )
        self.assertIs(
            engine._module_test_api_class(step_module, _module('step')),
            step_module.TEST_API,
        )

    def test_bad_api_export_raises(self):
        with self.assertRaises(RuntimeError):
            engine._module_api_class(
                types.SimpleNamespace(API=dict), _module('x')
            )

    def test_bad_test_api_export_raises(self):
        with self.assertRaises(RuntimeError):
            engine._module_test_api_class(
                types.SimpleNamespace(TEST_API=dict), _module('x')
            )


class FindTestApiClassTest(unittest.TestCase):
    """_find_test_api_class allows at most one RecipeTestApi subclass."""

    def test_defaults_to_base_when_absent(self):
        module = types.ModuleType('fake')
        self.assertIs(
            engine._find_test_api_class(module, 'fake'), RecipeTestApi
        )

    def test_finds_the_single_subclass(self):
        module = types.ModuleType('fake')

        class MyTestApi(RecipeTestApi):
            pass

        MyTestApi.__module__ = 'fake'
        module.MyTestApi = MyTestApi
        self.assertIs(engine._find_test_api_class(module, 'fake'), MyTestApi)

    def test_two_classes_raises(self):
        module = types.ModuleType('fake')

        class TestApiA(RecipeTestApi):
            pass

        class TestApiB(RecipeTestApi):
            pass

        TestApiA.__module__ = TestApiB.__module__ = 'fake'
        module.TestApiA = TestApiA
        module.TestApiB = TestApiB
        with self.assertRaises(RuntimeError):
            engine._find_test_api_class(module, 'fake')


class FindApiClassTest(unittest.TestCase):
    """_find_api_class requires exactly one RecipeApi subclass."""

    def test_zero_classes_raises(self):
        module = types.ModuleType('fake')
        with self.assertRaises(RuntimeError):
            engine._find_api_class(module, 'fake')

    def test_exactly_one_class(self):
        module = types.ModuleType('fake')

        class OnlyApi(RecipeApi):
            pass

        OnlyApi.__module__ = 'fake'
        module.OnlyApi = OnlyApi
        self.assertIs(engine._find_api_class(module, 'fake'), OnlyApi)

    def test_two_classes_raises(self):
        module = types.ModuleType('fake')

        class ApiA(RecipeApi):
            pass

        class ApiB(RecipeApi):
            pass

        ApiA.__module__ = ApiB.__module__ = 'fake'
        module.ApiA = ApiA
        module.ApiB = ApiB
        with self.assertRaises(RuntimeError):
            engine._find_api_class(module, 'fake')


class RunStepsBindingTest(unittest.TestCase):
    """_run_steps decodes input into typed PROPERTIES/ENV_PROPERTIES messages.

    Uses a recipe's real compiled proto messages, so it also exercises that the
    `PB` package builds and imports.
    """

    @classmethod
    def setUpClass(cls):
        engine._ensure_protos()
        # pylint: disable=import-outside-toplevel,import-error
        from PB.recipes.browser.toolchains.rust.package_rust import (
            InputProperties,
        )

        # `git_cache` is the only module declaring ENV_PROPERTIES.
        from PB.recipe_modules.base.git_cache.properties import EnvProperties

        cls.InputProperties = InputProperties
        cls.EnvProperties = EnvProperties

    def _bind(self, properties, environ, props_def, env_def):
        """Return the positional args _run_steps would pass to RunSteps."""
        captured = []
        engine._run_steps(
            lambda *args: captured.extend(args),
            'API',
            properties,
            environ,
            props_def,
            env_def,
        )
        return captured

    def test_no_defs_passes_only_api(self):
        self.assertEqual(self._bind({}, {}, None, None), ['API'])

    def test_properties_decoded_and_reserved_keys_stripped(self):
        args = self._bind(
            {
                'chromium_ref': 'main',
                'brave_subrevision': 3,
                '$hidden': 'ignored',
            },
            {},
            self.InputProperties,
            None,
        )
        self.assertEqual(args[0], 'API')
        self.assertEqual(args[1].chromium_ref, 'main')
        self.assertEqual(args[1].brave_subrevision, 3)

    def test_env_properties_uppercased_and_unknown_ignored(self):
        args = self._bind(
            {},
            {'git_cache_path': '/c', 'PATH': '/bin'},
            None,
            self.EnvProperties,
        )
        self.assertEqual(args[1].GIT_CACHE_PATH, '/c')

    def test_both_defs_pass_properties_then_env(self):
        args = self._bind(
            {'chromium_ref': 'x'},
            {'GIT_CACHE_PATH': '/c'},
            self.InputProperties,
            self.EnvProperties,
        )
        self.assertEqual(len(args), 3)
        self.assertEqual(args[1].chromium_ref, 'x')
        self.assertEqual(args[2].GIT_CACHE_PATH, '/c')

    def test_non_message_properties_def_raises(self):
        with self.assertRaises(TypeError):
            self._bind({}, {}, dict, None)


class RunRecipeTest(unittest.TestCase):
    """run_recipe maps the slash path to a module and requires RunSteps."""

    def test_slash_path_mapped_and_missing_run_steps_raises(self):
        fake_recipe = types.SimpleNamespace(DEPS=[])
        import_module = mock.Mock(return_value=fake_recipe)
        with mock.patch.object(
            engine.importlib, 'import_module', import_module
        ):
            with self.assertRaises(RuntimeError):
                engine._Engine().run_recipe('group/sub/my_recipe', {})
        import_module.assert_called_once_with(
            'recipes.browser.group.sub.my_recipe'
        )


class WorkspaceTest(unittest.TestCase):
    """The engine seeds its workspace; the `path` module derives job paths."""

    def setUp(self):
        # _Engine chdirs into an explicit workspace; restore cwd afterwards so
        # it doesn't leak into other tests (some read Path.cwd()).
        self._prev_cwd = Path.cwd()
        self.addCleanup(os.chdir, self._prev_cwd)

    def test_workspace_seeded_into_path_module(self):
        with tempfile.TemporaryDirectory() as tmp:
            eng = engine._Engine(workspace=tmp)
            path = eng._instantiate_module(_module('path'), [])
            workspace = Path(tmp).resolve()
            self.assertEqual(path.workspace, workspace)
            self.assertEqual(path.chromium_src, workspace / 'b/src')
            self.assertEqual(path.brave_core, workspace / 'b/src/brave')
            self.assertEqual(path.out, workspace / 'out')
            self.assertEqual(Path.cwd(), workspace)
            os.chdir(self._prev_cwd)

    def test_missing_workspace_is_created(self):
        with tempfile.TemporaryDirectory() as tmp:
            workspace = Path(tmp).resolve() / 'a' / 'b'
            engine._Engine(workspace=workspace)
            self.assertTrue(workspace.is_dir())
            self.assertEqual(Path.cwd(), workspace)
            os.chdir(self._prev_cwd)

    def test_the_job_gets_a_temp_dir_in_its_workspace(self):
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.dict(os.environ),
            mock.patch.object(engine.tempfile, 'tempdir', '/elsewhere'),
        ):
            eng = engine._Engine(workspace=tmp)
            eng.use_temp_dir()
            temp_dir = Path(tmp).resolve() / 'rc' / 'tmp'
            self.assertTrue(temp_dir.is_dir())
            self.assertEqual(
                eng._instantiate_module(_module('path'), []).temp_dir, temp_dir
            )
            for var in engine.TEMP_DIR_ENV_VARS:
                self.assertEqual(os.environ[var], str(temp_dir))
            self.assertEqual(tempfile.gettempdir(), str(temp_dir))
            os.chdir(self._prev_cwd)

    def test_steps_inherit_the_recipes_engine_marker(self):
        with mock.patch.dict(os.environ, clear=True):
            engine._Engine().mark_environ()
            self.assertEqual(os.environ[engine.RECIPES_ENGINE_ENV_VAR], '1')

    def test_workspace_defaults_to_cwd(self):
        path = engine._Engine()._instantiate_module(_module('path'), [])
        self.assertEqual(path.workspace, Path.cwd())

    def test_brave_core_ref_from_module_properties(self):
        eng = engine._Engine()
        eng._properties = {  # pylint: disable=protected-access
            '$browser/brave_core_checkout': {
                'brave_core_ref': 'refs/heads/feature/x'
            }
        }
        inst = eng._instantiate_module  # pylint: disable=protected-access
        with _real_git_cache():
            module = inst(_module('brave_core_checkout'), [])
        self.assertEqual(
            getattr(module, '_brave_core_ref'), 'refs/heads/feature/x'
        )

    def test_brave_core_ref_defaults_to_master(self):
        with _real_git_cache():
            module = engine._Engine()._instantiate_module(
                _module('brave_core_checkout'), []
            )
        self.assertEqual(
            getattr(module, '_brave_core_ref'), 'refs/heads/master'
        )


class ModulePropertiesTest(unittest.TestCase):
    """The engine binds a module's PROPERTIES/ENV_PROPERTIES into its api.

    Uses the `hello` module (which declares a PROPERTIES message) for the
    end-to-end paths, and compiled messages from package_rust and the
    `git_cache` module for the arg-order / env path via
    `_module_property_args` directly.
    """

    @classmethod
    def setUpClass(cls):
        engine._ensure_protos()
        # pylint: disable=import-outside-toplevel,import-error
        from PB.recipes.browser.toolchains.rust.package_rust import (
            InputProperties,
        )

        # `git_cache` is the only module declaring ENV_PROPERTIES.
        from PB.recipe_modules.base.git_cache.properties import EnvProperties

        cls.InputProperties = InputProperties
        cls.EnvProperties = EnvProperties

    def test_properties_bound_from_namespaced_block(self):
        eng = engine._Engine()
        eng._properties = {'$base/hello': {'target': 'Ada'}}
        hello = eng._instantiate_module(_module('hello'), [])
        self.assertEqual(hello._target, 'Ada')

    def test_absent_block_yields_proto_defaults(self):
        # No `$base/hello` block: the message defaults (empty target -> None).
        hello = engine._Engine()._instantiate_module(_module('hello'), [])
        self.assertIsNone(hello._target)

    def test_top_level_props_do_not_leak_into_module(self):
        # A non-namespaced top-level property is not a module property.
        eng = engine._Engine()
        eng._properties = {'target': 'Zed'}
        hello = eng._instantiate_module(_module('hello'), [])
        self.assertIsNone(hello._target)

    def test_property_feeds_config_end_to_end(self):
        eng = engine._Engine()
        eng._properties = {'$base/hello': {'target': 'Ada'}}
        hello = eng._instantiate_module(_module('hello'), [])
        hello.set_config('default_tool')
        self.assertEqual(hello.c.TARGET, 'Ada')

    def test_arg_order_properties_then_env(self):
        eng = engine._Engine()
        eng._properties = {'$browser/fake': {'chromium_ref': 'x'}}
        eng._environ = {'git_cache_path': '/c'}  # lower: must be upper-cased
        pkg = types.SimpleNamespace(
            PROPERTIES=self.InputProperties, ENV_PROPERTIES=self.EnvProperties
        )
        args = eng._module_property_args(_module('fake'), pkg)
        self.assertEqual(len(args), 2)
        self.assertEqual(args[0].chromium_ref, 'x')
        self.assertEqual(args[1].GIT_CACHE_PATH, '/c')

    def test_a_module_reads_only_its_own_repositorys_block(self):
        eng = engine._Engine()
        eng._properties = {'$browser/hello': {'target': 'Ada'}}
        hello = eng._instantiate_module(_module('hello'), [])
        self.assertIsNone(hello._target)

    def test_a_block_keyed_by_the_bare_name_is_refused(self):
        for key, expected in (
            ('$hello', 'use `$base/hello`, not `$hello`'),
            (
                '$brave_core_checkout',
                'use `$browser/brave_core_checkout`, '
                'not `$brave_core_checkout`',
            ),
        ):
            with self.subTest(key), self.assertRaises(ValueError) as raised:
                engine.check_module_property_keys({key: {}})
            self.assertEqual(str(raised.exception), expected)

    def test_other_keys_are_not_module_blocks(self):
        engine.check_module_property_keys(
            {
                '$base/hello': {},
                '$browser/brave_core_checkout': {},
                '$result': {},
                '$no_such_module': {},
                'hello': {},
                'milestone': 158,
            }
        )

    def test_a_run_with_a_bare_key_fails(self):
        with self.assertRaisesRegex(ValueError, r'use `\$base/hello`'):
            engine._Engine().run_loaded_recipe(
                types.SimpleNamespace(), 'x', {'$hello': {'target': 'Ada'}}
            )

    def test_no_defs_means_no_args(self):
        pkg = types.SimpleNamespace(DEPS=[])
        self.assertEqual(
            engine._Engine()._module_property_args(_module('fake'), pkg), []
        )

    def test_non_message_properties_raises(self):
        pkg = types.SimpleNamespace(PROPERTIES=dict, DEPS=[])
        with self.assertRaises(TypeError):
            engine._Engine()._module_property_args(_module('fake'), pkg)


class MainTest(unittest.TestCase):
    """`main()` runs a recipe for real and writes its result and build."""

    @classmethod
    def setUpClass(cls):
        engine._ensure_protos()
        # pylint: disable=import-outside-toplevel,import-error
        from PB.recipe_modules.base.step.tests.output_properties import (
            Artefact,
            InputProperties,
        )

        cls.Artefact = Artefact
        cls.InputProperties = InputProperties

    def setUp(self):
        for patcher in (
            mock.patch.dict(os.environ),
            mock.patch.object(tempfile, 'tempdir', tempfile.tempdir),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)
        self.tmp = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.tmp)
        # Cleanups run last-in first-out, so this leaves the workspace the
        # engine moved into before it is removed, which Windows requires.
        self.addCleanup(os.chdir, Path.cwd())
        self.workspace = self.tmp / 'workspace'

    def _main(self, recipe: types.ModuleType, *args: str) -> int:
        with (
            mock.patch.object(engine, '_import_recipe', return_value=recipe),
            # Leaves logging as the test runner configured it.
            mock.patch.object(engine.logging, 'basicConfig'),
        ):
            return engine.main(
                ['fake', '--workspace', str(self.workspace), *args]
            )

    def _producer(self) -> types.ModuleType:
        artefact = self.Artefact(url='https://example.com/a', sha256='abc')

        def RunSteps(api):
            api.step('upload', None).presentation.properties['artefact'] = (
                artefact
            )
            with api.step.nest('nest') as nest:
                nest.presentation.properties['nested'] = 'parent'
                api.step('child', None).presentation.properties['nested'] = (
                    'child'
                )

        return _fake_recipe(DEPS=['base/step'], RunSteps=RunSteps)

    def test_writes_build_and_result(self):
        build = self.tmp / 'build.json'
        result = self.tmp / 'result.json'
        self.assertEqual(
            self._main(
                self._producer(),
                '--output',
                str(build),
                '--output-result-json',
                str(result),
            ),
            0,
        )
        written = json.loads(build.read_text(encoding='utf-8'))
        self.assertEqual(written['status'], 'SUCCESS')
        self.assertEqual(
            written['output']['properties'],
            {
                'artefact': {'url': 'https://example.com/a', 'sha256': 'abc'},
                # A nest finalises after the steps inside it.
                'nested': 'parent',
            },
        )
        self.assertEqual(json.loads(result.read_text(encoding='utf-8')), {})

    def test_relative_output_is_outside_the_workspace(self):
        os.chdir(self.tmp)
        self._main(self._producer(), '--output', 'build.json')
        self.assertTrue((self.tmp / 'build.json').is_file())
        self.assertFalse((self.workspace / 'build.json').exists())

    def test_output_encodings(self):
        # pylint: disable=import-outside-toplevel,import-error
        from google.protobuf import text_format
        from PB.recipe_engine import build as build_pb

        self._main(self._producer(), '--output', str(self.tmp / 'build.pb'))
        from_pb = build_pb.Build.FromString(
            (self.tmp / 'build.pb').read_bytes()
        )
        self._main(self._producer(), '--output', str(self.tmp / 'build.textpb'))
        from_textpb = text_format.Parse(
            (self.tmp / 'build.textpb').read_text(encoding='utf-8'),
            build_pb.Build(),
        )
        self.assertEqual(from_pb, from_textpb)
        self.assertEqual(from_pb.output.properties['nested'], 'parent')

    def test_bad_output_extension_is_rejected(self):
        with (
            self.assertRaises(SystemExit),
            mock.patch('sys.stderr', new_callable=mock.MagicMock),
        ):
            self._main(self._producer(), '--output', 'build.txt')

    def test_output_properties_feed_the_next_recipe_typed(self):
        build = self.tmp / 'build.json'
        self._main(self._producer(), '--output', str(build))
        properties = self.tmp / 'properties.json'
        properties.write_text(
            json.dumps(
                json.loads(build.read_text(encoding='utf-8'))['output'][
                    'properties'
                ]
            ),
            encoding='utf-8',
        )

        received = []
        consumer = _fake_recipe(
            DEPS=['base/step'],
            PROPERTIES=self.InputProperties,
            RunSteps=lambda api, props: received.append(props.artefact),
        )
        self.assertEqual(
            self._main(consumer, '--properties-file', str(properties)), 0
        )
        self.assertEqual(
            received,
            [self.Artefact(url='https://example.com/a', sha256='abc')],
        )

    def test_failure_is_reported(self):
        def RunSteps(api):
            result = api.step('marker', None)
            result.presentation.properties['partial'] = True
            raise api.step.StepFailure('no artefacts were produced')

        build = self.tmp / 'build.json'
        result = self.tmp / 'result.json'
        self.assertEqual(
            self._main(
                _fake_recipe(DEPS=['base/step'], RunSteps=RunSteps),
                '--output',
                str(build),
                '--output-result-json',
                str(result),
            ),
            1,
        )
        written = json.loads(build.read_text(encoding='utf-8'))
        self.assertEqual(written['status'], 'FAILURE')
        self.assertEqual(
            written['summary_markdown'], 'no artefacts were produced'
        )
        self.assertEqual(written['output']['properties'], {'partial': True})
        self.assertEqual(
            json.loads(result.read_text(encoding='utf-8')),
            {
                'failure': {
                    'humanReason': 'no artefacts were produced',
                    'failure': {},
                }
            },
        )

    def test_loading_failure_is_an_infra_failure(self):
        build = self.tmp / 'build.json'
        recipe = _fake_recipe(
            DEPS=['no_such_module'], RunSteps=lambda api: None
        )
        with self.assertLogs(level='ERROR'):
            self.assertEqual(self._main(recipe, '--output', str(build)), 1)
        written = json.loads(build.read_text(encoding='utf-8'))
        self.assertEqual(written['status'], 'INFRA_FAILURE')
        self.assertTrue(
            written['summary_markdown'].startswith('Uncaught exception: ')
        )


if __name__ == '__main__':
    unittest.main()
