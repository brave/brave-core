#!/usr/bin/env python3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

import re
import sys
import unittest
from pathlib import Path

import setup

sys.path.append(str(Path(__file__).resolve().parents[3] / 'third_party'))
import pyyaml


class InvocationPolicyTest(unittest.TestCase):
    def _is_explicit_only(self, directory):
        # A case-insensitive filesystem can find skill.md even when Codex can't.
        self.assertIn(
            'SKILL.md',
            {path.name for path in directory.iterdir()},
            'Use the exact filename SKILL.md for discovery',
        )
        skill = directory / 'SKILL.md'
        header = re.match(
            r'---[ \t]*\n(.*?)^---[ \t]*$',
            skill.read_text(encoding='utf-8'),
            re.MULTILINE | re.DOTALL,
        )
        self.assertIsNotNone(header, f'Missing frontmatter in {skill}')
        metadata = pyyaml.safe_load(header.group(1))
        explicit_only = metadata.get('disable-model-invocation', False)
        self.assertIsInstance(explicit_only, bool)
        return explicit_only

    def test_explicit_invocation_matches_skill_frontmatter(self):
        skills = setup.available_skills()
        self.assertTrue(skills)
        for name, directory in skills.items():
            with self.subTest(skill=name):
                explicit_only = self._is_explicit_only(directory)
                config = directory / 'agents' / 'openai.yaml'
                policy = {}
                if config.exists():
                    data = pyyaml.safe_load(config.read_text(encoding='utf-8'))
                    policy = data.get('policy', {})

                expected = (
                    'false' if explicit_only else 'true (or omit the key)'
                )
                self.assertIs(
                    policy.get('allow_implicit_invocation', True),
                    not explicit_only,
                    f'Set policy.allow_implicit_invocation to {expected} in '
                    f'{name}/agents/openai.yaml to match disable-model-invocation',
                )


if __name__ == '__main__':
    unittest.main()
