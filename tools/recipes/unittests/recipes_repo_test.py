#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for `recipes_repo`: module identity and the import hook."""

import importlib
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# pylint: disable=wrong-import-position
import recipes_repo
from recipes_repo import ModuleId

recipes_repo.install()


class ModuleIdTest(unittest.TestCase):
    def test_a_module_is_in_the_repo_asking_unless_it_says_otherwise(self):
        self.assertEqual(
            ModuleId.parse('step', 'browser'), ModuleId('browser', 'step')
        )
        self.assertEqual(
            ModuleId.parse('base/step', 'browser'), ModuleId('base', 'step')
        )

    def test_a_malformed_entry_is_refused(self):
        for spec in ('', 'a/b/c', '/step', 'base/', 'base//step'):
            with (
                self.subTest(spec),
                self.assertRaisesRegex(ValueError, 'must be a module name'),
            ):
                ModuleId.parse(spec, 'browser')

    def test_an_unknown_repo_is_a_missing_module(self):
        with self.assertRaises(ModuleNotFoundError):
            importlib.import_module('recipe_modules.nowhere.step')

    def test_the_package_names_the_repo(self):
        module = ModuleId('base', 'step')
        self.assertEqual(module.package, 'recipe_modules.base.step')
        self.assertEqual(str(module), 'base/step')

    def test_a_module_is_read_from_the_package_it_is_in(self):
        self.assertEqual(
            ModuleId.from_package('recipe_modules.base.step.api'),
            ModuleId('base', 'step'),
        )
        for package in (
            'recipe_modules.browser',
            'recipes.browser.x',
            'os.path',
        ):
            with self.subTest(package):
                self.assertIsNone(ModuleId.from_package(package))


class RepoTest(unittest.TestCase):
    def test_browser_may_use_base_but_not_the_reverse(self):
        self.assertTrue(recipes_repo.BROWSER.may_use('base'))
        self.assertTrue(recipes_repo.BROWSER.may_use('browser'))
        self.assertTrue(recipes_repo.BASE.may_use('base'))
        self.assertFalse(recipes_repo.BASE.may_use('browser'))

    def test_base_holds_modules_and_no_recipes(self):
        self.assertIn('step', recipes_repo.BASE.module_names())
        self.assertNotIn('step', recipes_repo.BROWSER.module_names())
        self.assertFalse(recipes_repo.BASE.recipes_dir.exists())
        package = importlib.import_module('recipes.base')
        self.assertEqual(
            list(package.__path__), [str(recipes_repo.BASE.recipes_dir)]
        )

    def test_a_repo_without_modules_has_none(self):
        empty = recipes_repo.RecipesRepo('empty', Path('/nowhere'))
        self.assertEqual(empty.module_names(), set())


class ImportHookTest(unittest.TestCase):
    def test_a_module_imports_by_its_repo_and_name(self):
        step = importlib.import_module('recipe_modules.base.step')
        self.assertEqual(
            Path(step.__file__).parent,
            recipes_repo.BASE.modules_dir / 'step',
        )

    def test_a_submodule_imports_below_its_module(self):
        module = importlib.import_module('recipe_modules.base.platform.api')
        self.assertEqual(module.__name__, 'recipe_modules.base.platform.api')

    def test_a_repo_s_recipes_are_below_its_name(self):
        package = importlib.import_module('recipes.browser')
        self.assertEqual(
            list(package.__path__), [str(recipes_repo.BROWSER.recipes_dir)]
        )

    def test_an_unknown_repo_says_which_are_known(self):
        with self.assertRaisesRegex(
            recipes_repo.UnknownRepoError, "no recipes repository 'nowhere'"
        ):
            importlib.import_module('recipe_modules.nowhere.step')

    def test_a_module_without_its_repo_is_not_found(self):
        with self.assertRaises(recipes_repo.UnknownRepoError):
            importlib.import_module('recipe_modules.step')

    def test_another_repo_s_modules_import_from_its_directory(self):
        for name in ('recipe_modules.other.thing', 'recipe_modules.other'):
            self.addCleanup(sys.modules.pop, name, None)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'recipe_modules' / 'thing').mkdir(parents=True)
            (root / 'recipe_modules' / 'thing' / '__init__.py').write_text(
                'VALUE = 7\n'
            )
            repos = {
                **{r.name: r for r in recipes_repo.repos()},
                'other': recipes_repo.RecipesRepo('other', root),
            }
            with mock.patch.object(recipes_repo, '_repos', repos):
                thing = importlib.import_module('recipe_modules.other.thing')
                self.assertEqual(thing.VALUE, 7)
                self.assertEqual(
                    recipes_repo.get('other').module_names(), {'thing'}
                )


if __name__ == '__main__':
    unittest.main()
