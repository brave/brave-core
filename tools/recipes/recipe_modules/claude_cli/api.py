# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.
"""The `claude_cli` module API: run Claude Code headless, as a step.

The step runs `claude --print` through `resources/run_claude.py`, which keeps
Claude's whole `stream-json` output in a log and prints a readable digest of it
to the console, along with the `*.log` files the run writes as they grow.
"""

from __future__ import annotations

from collections.abc import Iterable
import json
from pathlib import Path
from typing import TYPE_CHECKING, Literal

import config_types
from PB.recipe_modules.browser.claude_cli.properties import EnvProperties
from recipe_api import RecipeApi
from step_data import StepData

if TYPE_CHECKING:
    from recipe_modules.browser import claude_cli

# Where `run` keeps Claude's whole stream, in the run's log directory.
STREAM_LOG = 'claude.jsonl'


def _auto_mode_settings(directories: Iterable[object]) -> str:
    """The `--settings` JSON telling auto mode that *directories* are the
    job's own.

    Auto mode trusts the working directory and what it finds in the
    environment's description, so without this a shell command touching a file
    outside the cwd (an upstream source next to the repo Claude starts in) is
    judged as destructive, and its retries as getting around that.
    """
    trees = ', '.join(f'`{directory}`' for directory in directories)
    return json.dumps(
        {
            'autoMode': {
                'environment': [
                    '$defaults',
                    f'{trees}: directories this CI job created for the run '
                    'and throws away after it. The run works on everything '
                    'in them, repositories and upstream sources included.',
                ],
                'allow': [
                    '$defaults',
                    f'Creating, editing, moving or deleting any file under '
                    f'{trees}, untracked files and upstream sources '
                    'included, with shell commands, wherever it is relative '
                    'to the working directory.',
                ],
            }
        }
    )


class ClaudeCliApi(RecipeApi):
    """Runs Claude Code unattended, in auto permission mode.

    The `opus` and `sonnet` aliases resolve to the models the environment's
    `ANTHROPIC_DEFAULT_OPUS_MODEL` and `ANTHROPIC_DEFAULT_SONNET_MODEL` name,
    for the main agent and for the subagents it starts with either alias.
    """

    m: claude_cli.DEPS

    def __init__(self, env_properties: EnvProperties) -> None:
        super().__init__()
        # What the model aliases resolve to, kept in the machine's environment
        # rather than committed here.
        self._models = {
            'opus': env_properties.ANTHROPIC_DEFAULT_OPUS_MODEL,
            'sonnet': env_properties.ANTHROPIC_DEFAULT_SONNET_MODEL,
        }

    def run(
        self,
        name: str,
        prompt: str,
        *,
        log_dir: Path | config_types.Path,
        add_dirs: Iterable[str | Path | config_types.Path] = (),
        allowed_tools: Iterable[str] = (),
        must_read: Iterable[str | Path | config_types.Path] = (),
        report: Path | config_types.Path | None = None,
        model: Literal['opus', 'sonnet'] = 'opus',
    ) -> StepData:
        """Run Claude on *prompt* as the step named *name*, until it finishes.

        The step fails if Claude does, or ends with an error result. Claude
        keeps its own temporary files in the job's temp dir, and may write
        there too, so nothing it does lands in the system's temp dir.

        Args:
            name: The step name.
            prompt: What Claude is asked to do.
            log_dir: Where Claude's stream is kept (`claude.jsonl`), and whose
                `*.log` files are followed on the console as they are written.
            add_dirs: Directories Claude may work in, beyond its cwd, and
                whose whole trees auto mode is told are the job's own: shell
                commands that create, edit, move or delete files there, outside
                the cwd too, are expected.
            allowed_tools: Tool permission rules that skip auto mode's review,
                e.g. `Edit(/<dir>/**)`.
            must_read: Files the prompt asks Claude to read in full; those it
                didn't read all of itself are named at the end, and in
                *report*.
            report: Where to name them.
            model: The alias of the model the main agent runs on.

        Returns:
            The step's `StepData`.
        """
        cmd = [
            self.m.depot_tools.vpython3(),
            self.resource('run_claude.py'),
            '--log',
            log_dir / STREAM_LOG,
            '--logs',
            log_dir,
        ]
        for path in must_read:
            cmd += ['--must-read', path]
        if report is not None:
            cmd += ['--report', report]
        cmd += [
            '--',
            'claude',
            '--model',
            model,
            '--print',
            prompt,
            '--permission-mode',
            'auto',
            '--output-format',
            'stream-json',
            '--verbose',
        ]
        temp_dir = self.m.path.temp_dir
        work_dirs = [*add_dirs, temp_dir]
        for directory in work_dirs:
            cmd += ['--add-dir', directory]
        cmd += ['--settings', _auto_mode_settings(work_dirs)]
        cmd += [
            '--allowedTools',
            *allowed_tools,
            f'Edit(/{temp_dir}/**)',
            f'Write(/{temp_dir}/**)',
        ]
        env = {
            # Claude Code's own temporary files (background commands'
            # output, its sandbox's `TMPDIR`) go here rather than to the
            # system's temp dir, which `TMPDIR` alone doesn't change for it.
            'CLAUDE_CODE_TMPDIR': str(temp_dir),
            # `--print` otherwise stops subagents and background commands
            # still running 10 minutes after Claude's last turn, and reports
            # success.
            'CLAUDE_CODE_PRINT_BG_WAIT_CEILING_MS': '0',
            # Each Bash command starts in the step's cwd: a `cd` doesn't carry
            # over to commands that assume they run there.
            'CLAUDE_BASH_MAINTAIN_PROJECT_WORKING_DIR': '1',
        }
        for alias, resolved in self._models.items():
            if resolved:
                env[f'ANTHROPIC_DEFAULT_{alias.upper()}_MODEL'] = resolved
        with self.m.context(env=env):
            return self.m.step(name, cmd)
