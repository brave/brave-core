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


class _SkillLoader(pyyaml.SafeLoader):
    # Codex treats YAML 1.1 boolean aliases and merge keys as ordinary strings.
    _STRINGS = {'yes', 'no', 'on', 'off', '<<'}

    def resolve(self, kind, value, implicit):
        if kind is pyyaml.ScalarNode and value.lower() in self._STRINGS:
            return self.DEFAULT_SCALAR_TAG
        return super().resolve(kind, value, implicit)

    def construct_mapping(self, node, deep=False):
        mapping = super().construct_mapping(node, deep)
        if len(mapping) != len(node.value):
            raise ValueError(f'Duplicate YAML key in mapping {node.start_mark}')
        return mapping


class InvocationPolicyTest(unittest.TestCase):
    def _load_mapping(self, path, text):
        try:
            data = pyyaml.load(text, Loader=_SkillLoader)
        except (pyyaml.YAMLError, ValueError) as error:
            raise self.failureException(
                f'Invalid YAML in {path}\n{error}'
            ) from None
        self.assertIsInstance(data, dict, f'Expected a YAML mapping in {path}')
        return data

    def _is_explicit_only(self, directory):
        # A case-insensitive filesystem can find skill.md even when Codex can't.
        self.assertIn(
            'SKILL.md',
            {path.name for path in directory.iterdir()},
            'Use the exact filename SKILL.md for discovery',
        )
        skill = directory / 'SKILL.md'
        header = re.match(
            r'(---[ \t]*\n.*?)^---[ \t]*$',
            skill.read_text(encoding='utf-8'),
            re.MULTILINE | re.DOTALL,
        )
        self.assertIsNotNone(header, f'Missing frontmatter in {skill}')
        metadata = self._load_mapping(skill, header.group(1))
        for field in ('name', 'description', 'argument-hint'):
            if field == 'argument-hint' and field not in metadata:
                continue
            value = metadata.get(field)
            self.assertTrue(
                isinstance(value, str) and value.strip(),
                f'Expected {field} to be text in {skill}. '
                'Quote bracketed values.',
            )

        explicit_only = metadata.get('disable-model-invocation', False)
        self.assertIsInstance(
            explicit_only,
            bool,
            f'Use true or false for disable-model-invocation in {skill}',
        )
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
                    data = self._load_mapping(
                        config, config.read_text(encoding='utf-8')
                    )
                    policy = data.get('policy', {})
                    self.assertIsInstance(
                        policy, dict, f'Invalid policy in {config}'
                    )

                expected = (
                    'false' if explicit_only else 'true (or omit the key)'
                )
                self.assertIs(
                    policy.get('allow_implicit_invocation', True),
                    not explicit_only,
                    f'Set policy.allow_implicit_invocation to {expected} in '
                    f'{name}/agents/openai.yaml to match '
                    'disable-model-invocation',
                )


if __name__ == '__main__':
    unittest.main()
