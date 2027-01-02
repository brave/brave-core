#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests of recipes repositories that live outside the engine's checkout."""

import importlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import textwrap
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# pylint: disable=wrong-import-position
import engine
import engine_bootstrap
import proto_support
import recipes_repo

recipes_repo.install()

_ENGINE = Path(engine.__file__).resolve()


def _write(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(textwrap.dedent(content).lstrip(), encoding='utf-8')


def make_repo(
    root: Path,
    name: str = 'fixture',
    deps: tuple[str, ...] = ('base',),
    recipes_path: str = 'infra',
) -> Path:
    """Writes a repository: a module with an example, and a recipe with a
    proto, under `recipes_path`."""
    root.mkdir(parents=True, exist_ok=True)
    _write(
        root / 'recipes.cfg',
        json.dumps(
            {
                'api_version': 2,
                'repo_name': name,
                'recipes_path': recipes_path,
                'deps': list(deps),
            }
        ),
    )
    source = root / recipes_path
    module = source / 'recipe_modules' / 'greeter'
    _write(
        module / '__init__.py',
        """
        from dataclasses import dataclass

        from recipe_api import RecipeScriptApi
        from recipe_modules.base import step

        from .api import GreeterApi as API


        @dataclass
        class DEPS(RecipeScriptApi):
            step: step.API
        """,
    )
    _write(
        module / 'api.py',
        """
        from recipe_api import RecipeApi


        class GreeterApi(RecipeApi):
            def greet(self, name):
                self.m.step('greet', ['echo', f'hello {name}'])
        """,
    )
    _write(module / 'examples' / '__init__.py', '')
    _write(
        module / 'examples' / 'full.py',
        f"""
        from dataclasses import dataclass

        from recipe_api import RecipeScriptApi
        from recipe_modules.{name} import greeter
        from recipe_test_api import RecipeTestApi


        @dataclass
        class DEPS(RecipeScriptApi):
            greeter: greeter.API


        @dataclass
        class TEST_DEPS(RecipeTestApi):
            pass


        def RunSteps(api: DEPS):
            api.greeter.greet('world')


        def GenTests(api: TEST_DEPS):
            yield api.test('basic')
        """,
    )
    _write(
        source / 'recipes' / 'hello.proto',
        f"""
        syntax = "proto3";
        package recipes.{name}.hello;

        message InputProperties {{
          string name = 1;
        }}
        """,
    )
    _write(
        source / 'recipes' / 'hello.py',
        f"""
        from dataclasses import dataclass

        from PB.recipes.{name}.hello import InputProperties
        from recipe_api import RecipeScriptApi
        from recipe_modules.{name} import greeter
        from recipe_test_api import RecipeTestApi


        @dataclass
        class DEPS(RecipeScriptApi):
            greeter: greeter.API


        @dataclass
        class TEST_DEPS(RecipeTestApi):
            pass


        PROPERTIES = InputProperties


        def RunSteps(api: DEPS, properties: InputProperties):
            api.greeter.greet(properties.name or 'nobody')


        def GenTests(api: TEST_DEPS):
            yield api.test('basic', api.properties(name='there'))
        """,
    )
    return root


def _engine(*args: str, cwd: Path | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(_ENGINE), *args],
        capture_output=True,
        text=True,
        check=False,
        cwd=cwd,
    )


class _TempRepos(unittest.TestCase):
    """A test with a temp directory and the registry as it was."""

    def setUp(self):
        # Removed by addCleanup, which outlives this method.
        # pylint: disable-next=consider-using-with
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.tmp = Path(temporary.name).resolve()
        patcher = mock.patch.object(
            recipes_repo, '_repos', dict(recipes_repo._repos)
        )
        patcher.start()
        self.addCleanup(patcher.stop)

    def forget_imports(self, name: str) -> None:
        for module in list(sys.modules):
            if module.split('.')[1:2] == [name] and module.startswith(
                ('recipe_modules.', 'recipes.')
            ):
                self.addCleanup(sys.modules.pop, module, None)
        for package in ('recipe_modules', 'recipes'):
            self.addCleanup(sys.modules.pop, f'{package}.{name}', None)


class LoadConfigTest(_TempRepos):
    def test_reads_the_repository_a_config_declares(self):
        root = make_repo(self.tmp / 'r', deps=('base', 'browser'))
        repo = recipes_repo.load_config(root)
        self.assertEqual(repo.name, 'fixture')
        self.assertEqual(repo.deps, ('base', 'browser'))
        self.assertEqual(repo.root, root)
        self.assertEqual(repo.source_root, root / 'infra')
        self.assertEqual(repo.modules_dir, root / 'infra' / 'recipe_modules')
        self.assertEqual(repo.module_names(), {'greeter'})

    def test_the_recipes_path_and_deps_default(self):
        root = self.tmp / 'r'
        (root / 'recipes').mkdir(parents=True)
        _write(
            root / 'recipes.cfg',
            '{"api_version": 2, "repo_name": "plain"}',
        )
        repo = recipes_repo.load_config(root)
        self.assertEqual(repo.deps, ())
        self.assertEqual(repo.source_root, root)

    def test_refuses_what_is_not_a_repository(self):
        root = make_repo(self.tmp / 'r')
        config = root / 'recipes.cfg'
        good = json.loads(config.read_text())
        for name, change, message in (
            ('api version', {'api_version': 1}, 'api_version'),
            ('no name', {'repo_name': None}, 'repo_name'),
            ('upper case', {'repo_name': 'Fixture'}, 'repo_name'),
            ('dashes', {'repo_name': 'a-b'}, 'repo_name'),
            ('absolute path', {'recipes_path': '/etc'}, 'recipes_path'),
            ('escaping path', {'recipes_path': '../x'}, 'recipes_path'),
            ('missing directory', {'recipes_path': 'nowhere'}, 'directory'),
            ('deps not a list', {'deps': 'base'}, 'deps'),
            ('dep twice', {'deps': ['base', 'base']}, 'twice'),
            ('self dep', {'deps': ['fixture']}, 'itself'),
            ('unknown field', {'url': 'x'}, 'unknown fields: url'),
        ):
            bad = {**good, **change}
            bad = {k: v for k, v in bad.items() if v is not None}
            config.write_text(json.dumps(bad))
            with (
                self.subTest(name),
                self.assertRaisesRegex(recipes_repo.BadRepoError, message),
            ):
                recipes_repo.load_config(root)

    def test_refuses_a_missing_or_unreadable_file(self):
        with self.assertRaisesRegex(
            recipes_repo.BadRepoError, 'has no recipes'
        ):
            recipes_repo.load_config(self.tmp)
        _write(self.tmp / 'recipes.cfg', 'not json')
        with self.assertRaisesRegex(
            recipes_repo.BadRepoError, 'cannot be read'
        ):
            recipes_repo.load_config(self.tmp)
        _write(self.tmp / 'recipes.cfg', '[]')
        with self.assertRaisesRegex(recipes_repo.BadRepoError, 'JSON object'):
            recipes_repo.load_config(self.tmp)


class RegisterTest(_TempRepos):
    def _repo(self, name, deps=()):
        return recipes_repo.RecipesRepo(name, self.tmp / name, deps)

    def test_registers_in_the_order_dependencies_need(self):
        recipes_repo.register(
            [
                self._repo('top', ('middle',)),
                self._repo('middle', ('base',)),
            ]
        )
        self.assertEqual(
            [r.name for r in recipes_repo.repos()],
            ['base', 'browser', 'middle', 'top'],
        )

    def test_refuses_a_name_already_known(self):
        for name in ('base', 'browser'):
            with (
                self.subTest(name),
                self.assertRaisesRegex(
                    recipes_repo.BadRepoError, 'already a recipes repository'
                ),
            ):
                recipes_repo.register([self._repo(name)])
        with self.assertRaisesRegex(
            recipes_repo.BadRepoError, 'already a recipes repository'
        ):
            recipes_repo.register([self._repo('a'), self._repo('a')])

    def test_refuses_an_unknown_dependency(self):
        with self.assertRaisesRegex(
            recipes_repo.BadRepoError,
            "a depends on 'nowhere', which is not a known repository",
        ):
            recipes_repo.register([self._repo('a', ('nowhere',))])

    def test_refuses_a_cycle(self):
        with self.assertRaisesRegex(
            recipes_repo.BadRepoError, 'depend on each other: a, b'
        ):
            recipes_repo.register(
                [self._repo('a', ('b',)), self._repo('b', ('a',))]
            )

    def test_registers_all_or_none(self):
        before = list(recipes_repo.repos())
        with self.assertRaises(recipes_repo.BadRepoError):
            recipes_repo.register(
                [self._repo('fine'), self._repo('bad', ('nowhere',))]
            )
        self.assertEqual(list(recipes_repo.repos()), before)


class ImportTest(_TempRepos):
    def test_a_module_imports_from_its_repository_s_recipes_path(self):
        repo = recipes_repo.load_config(make_repo(self.tmp / 'r'))
        recipes_repo.register([repo])
        self.forget_imports('fixture')
        package = importlib.import_module('recipe_modules.fixture.greeter')
        self.assertEqual(
            Path(package.__file__),
            self.tmp
            / 'r'
            / 'infra'
            / 'recipe_modules'
            / 'greeter'
            / '__init__.py',
        )
        self.assertEqual(
            engine.parse_deps_spec(package.DEPS, source='x', repo='fixture'),
            {'step': recipes_repo.ModuleId('base', 'step')},
        )

    def test_a_repository_uses_the_modules_it_depends_on_only(self):
        recipes_repo.register(
            [
                recipes_repo.load_config(make_repo(self.tmp / 'r')),
                recipes_repo.load_config(
                    make_repo(self.tmp / 's', 'other', deps=('base', 'fixture'))
                ),
            ]
        )
        allowed = (
            (['greeter', 'base/step'], 'fixture'),
            (['base/step', 'fixture/greeter'], 'other'),
        )
        for spec, repo in allowed:
            with self.subTest(spec=spec, repo=repo):
                engine.parse_deps_spec(spec, source='x', repo=repo)
        refused = (
            (['browser/path'], 'fixture'),
            (['other/greeter'], 'fixture'),
            (['fixture/greeter'], 'base'),
            (['fixture/greeter'], 'browser'),
            (['other/greeter'], 'browser'),
        )
        for spec, repo in refused:
            with (
                self.subTest(spec=spec, repo=repo),
                self.assertRaisesRegex(
                    recipes_repo.UndeclaredDependencyError,
                    f'the {repo} repository does not depend on',
                ),
            ):
                engine.parse_deps_spec(spec, source='x', repo=repo)


class ProtoTest(_TempRepos):
    def _register(self, name='fixture'):
        root = make_repo(self.tmp / name, name)
        recipes_repo.register([recipes_repo.load_config(root)])
        return root

    def test_an_external_repository_s_protos_are_named_for_it(self):
        self._register()
        _, files = proto_support._gather_protos()
        dests = {dest for _, dest in files}
        self.assertIn('recipes/fixture/hello.proto', dests)
        self.assertIn(
            'recipes/browser/toolchains/rust/package_rust.proto', dests
        )
        self.assertIn('recipe_modules/base/git_cache/properties.proto', dests)

    def test_a_changed_proto_of_an_external_repository_is_recompiled(self):
        root = self._register()
        digest, _ = proto_support._gather_protos()
        proto = root / 'infra' / 'recipes' / 'hello.proto'
        proto.write_text(proto.read_text().replace('name = 1', 'name = 2'))
        changed, _ = proto_support._gather_protos()
        self.assertNotEqual(digest, changed)

    def test_the_repositories_known_change_the_digest(self):
        before, _ = proto_support._gather_protos()
        self._register()
        after, _ = proto_support._gather_protos()
        self.assertNotEqual(before, after)

    def test_each_set_of_external_repositories_compiles_apart(self):
        self.assertEqual(proto_support._package_dir_name(), '_pb3')
        self._register('one')
        one = proto_support._package_dir_name()
        self.assertRegex(one, r'^_pb3_[0-9a-f]{12}$')
        self.assertEqual(proto_support._package_dir_name(), one)
        self._register('two')
        self.assertNotEqual(proto_support._package_dir_name(), one)


class CommandLineTest(_TempRepos):
    def setUp(self):
        super().setUp()
        self.repo = make_repo(self.tmp / 'r')
        self.workspace = self.tmp / 'ws'

    def test_tests_an_external_repository_by_name(self):
        listed = _engine(
            'test',
            'list',
            '--recipes-repo',
            str(self.repo),
            '--repo',
            'fixture',
        )
        self.assertEqual(listed.returncode, 0, listed.stderr)
        self.assertEqual(
            listed.stdout.split('\n')[:-1],
            ['hello.basic', 'greeter/examples/full.basic'],
        )

        trained = _engine(
            'test',
            'train',
            '--recipes-repo',
            str(self.repo),
            '--repo',
            'fixture',
        )
        self.assertEqual(trained.returncode, 0, trained.stdout + trained.stderr)
        self.assertIn('2 written', trained.stdout)
        expectation = (
            self.repo / 'infra' / 'recipes' / 'hello.expected' / 'basic.json'
        )
        steps = json.loads(expectation.read_text())
        self.assertEqual(steps[0]['cmd'], ['echo', 'hello there'])
        self.assertTrue(
            (
                self.repo
                / 'infra'
                / 'recipe_modules'
                / 'greeter'
                / 'examples'
                / 'full.expected'
                / 'basic.json'
            ).is_file()
        )

        ran = _engine(
            'test', 'run', '--recipes-repo', str(self.repo), '--repo', 'fixture'
        )
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        self.assertIn('recipe tests: 2 passed, 0 failed', ran.stdout)

    def test_a_changed_expectation_fails_the_run(self):
        args = ['--recipes-repo', str(self.repo), '--repo', 'fixture']
        _engine('test', 'train', *args)
        expectation = (
            self.repo / 'infra' / 'recipes' / 'hello.expected' / 'basic.json'
        )
        expectation.write_text('[]\n')
        ran = _engine('test', 'run', *args)
        self.assertEqual(ran.returncode, 1)
        self.assertIn('FAIL (diff) - hello.basic', ran.stdout)

    def test_the_default_leaves_the_external_repository_out(self):
        listed = _engine('test', 'list', '--recipes-repo', str(self.repo))
        self.assertEqual(listed.returncode, 0, listed.stderr)
        self.assertNotIn('hello.basic', listed.stdout)
        self.assertNotIn('greeter', listed.stdout)
        self.assertIn('step/examples/full', listed.stdout)

    def test_repos_tested_together_share_no_module_name(self):
        other = make_repo(self.tmp / 's', 'other')
        listed = _engine(
            'test',
            'list',
            '--recipes-repo',
            str(self.repo),
            '--recipes-repo',
            str(other),
            '--repo',
            'fixture',
            '--repo',
            'other',
        )
        self.assertNotEqual(listed.returncode, 0)
        self.assertIn(
            "recipe module 'greeter' is in both the fixture and other",
            listed.stderr,
        )

    def test_runs_a_recipe_of_the_main_repository(self):
        ran = _engine(
            'hello',
            '--recipes-repo',
            str(self.repo),
            '--main-repo',
            'fixture',
            '--workspace',
            str(self.workspace),
            '--properties',
            '{"name": "you"}',
        )
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        self.assertIn('hello you', ran.stdout + ran.stderr)

    def test_a_relative_repository_root_is_the_callers(self):
        ran = _engine(
            'hello',
            '--recipes-repo',
            'r',
            '--main-repo',
            'fixture',
            '--workspace',
            str(self.workspace),
            cwd=self.tmp,
        )
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
        self.assertIn('hello nobody', ran.stdout + ran.stderr)

    def test_recipes_are_looked_up_in_the_main_repository(self):
        ran = _engine(
            'hello',
            '--recipes-repo',
            str(self.repo),
            '--workspace',
            str(self.workspace),
        )
        self.assertNotEqual(ran.returncode, 0)
        self.assertIn("No module named 'recipes.browser.hello'", ran.stderr)

    def test_reports_a_bad_repository_or_main_repo(self):
        cases = (
            (['--recipes-repo', str(self.tmp)], 'has no recipes.cfg'),
            (['--main-repo', 'nowhere'], "no recipes repository 'nowhere'"),
        )
        for args, message in cases:
            ran = _engine('hello', *args)
            with self.subTest(args=args):
                self.assertEqual(ran.returncode, 2)
                self.assertIn(message, ran.stderr)
        listed = _engine('test', 'list', '--repo', 'nowhere')
        self.assertEqual(listed.returncode, 2)
        self.assertIn("no recipes repository 'nowhere'", listed.stderr)


class BootstrapTest(unittest.TestCase):
    def test_repository_roots_are_made_absolute(self):
        resolved = engine_bootstrap._absolute_repo_roots(
            ['hello', '--recipes-repo', '.', '--recipes-repo=sub', '--verbose']
        )
        here = Path('.').resolve()
        self.assertEqual(
            resolved,
            [
                'hello',
                '--recipes-repo',
                str(here),
                f'--recipes-repo={here / "sub"}',
                '--verbose',
            ],
        )


if __name__ == '__main__':
    unittest.main()
