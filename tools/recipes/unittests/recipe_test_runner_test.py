#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""Tests for the test runner's recipe discovery.

TEST_API discovery and injection live in `engine` (every run builds them, not
just simulated ones), and are tested in `engine_test.py`.
"""

# White-box tests exercising runner internals; protected access is intentional.
# pylint: disable=protected-access

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# pylint: disable=wrong-import-position
import recipe_test_runner as runner
import recipes_repo


class DiscoveryTest(unittest.TestCase):
    def test_iter_recipe_ids_includes_recipes_and_examples(self):
        ids = {
            recipe_id: repo.name
            for recipe_id, repo in runner._iter_recipe_ids(
                recipes_repo.BUILT_IN
            )
        }
        self.assertEqual(ids['toolchains/rust/package_rust'], 'browser')
        self.assertEqual(ids['platform/examples/full'], 'base')
        self.assertEqual(ids['cas/examples/full'], 'browser')

    def test_testable_recipes_have_gentests(self):
        recipes = dict(runner._testable_recipes(recipes_repo.BUILT_IN))
        self.assertIn('tools/node/package_node', recipes)
        for recipe in recipes.values():
            self.assertTrue(hasattr(recipe, 'GenTests'))


if __name__ == '__main__':
    unittest.main()
