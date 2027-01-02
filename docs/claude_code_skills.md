# Claude Code Skills

Claude Code skills are slash commands that automate common development tasks in
`brave-core`. Skills are defined under `agents/skills/` (the checked-in source
of truth) and linked into the generated `.claude/skills/` discovery dir by
`agents/skills/setup.py` on every sync; best practices live in
`docs/best-practices/`. The same sync also links them into `.agents/skills/` for
agent tools that discover skills under `.agents/skills/` (e.g. Codex).

## Available Skills

| Skill                       | Description                                                                       |
| --------------------------- | --------------------------------------------------------------------------------- |
| `/add-best-practice`        | Add a new best practice entry to the docs                                         |
| `/fix-bp-docs`              | Audit and fix stale references, duplicates, and formatting in best practices docs |
| `/check-milestones`         | Check/fix milestones on PRs and issues                                            |
| `/check-upstream-flake`     | Check LUCI Analysis for confirmed upstream test flakes                            |
| `/clean-branches`           | Delete local branches whose PRs are merged (Experimental)                         |
| `/commit`                   | Create atomic git commits                                                         |
| `/create-contributor-prs`   | Dispatch the rebase-from-fork workflow so CI runs on contributor PRs              |
| `/force-push-downstream`    | Force-push branch + all downstream branches                                       |
| `/impl-review`              | Implement PR review feedback                                                      |
| `/implement-backlog`        | Implement a bounded issue search in one PR with reviewed, validated issue commits |
| `/make-ci-green`            | Re-run failed CI jobs (Experimental)                                              |
| `/modularize-brave-browser` | Carries out modularisation for browser components                                 |
| `/plaster-from-patch`       | Convert an existing Chromium `.patch` into a Plaster (`rewrite/*.yaml`) config    |
| `/pr`                       | Create a pull request for the current branch                                      |
| `/preflight`                | Run all preflight checks (format, build, test)                                    |
| `/rebase-downstream`        | Rebase a tree of dependent branches                                               |
| `/review`                   | Code review (PR or local changes)                                                 |
| `/test-quality`             | Audit tests for weak assertions and best-practice violations, and file issues     |
| `/top-crashers`             | Query Backtrace for top crash data (Experimental)                                 |
| `/uplift`                   | Cherry-pick fixes to beta/release branches                                        |

## Environment Variables

Some skills require API keys to be set (e.g., in your `.envrc`):

### `/top-crashers`

| Variable            | Description                                           |
| ------------------- | ----------------------------------------------------- |
| `BACKTRACE_API_KEY` | Backtrace API token with `query:post` capability      |
| `BACKTRACE_PROJECT` | Backtrace project name (or pass `--project` argument) |

### `/make-ci-green` (Experimental)

| Variable           | Description                                               |
| ------------------ | --------------------------------------------------------- |
| `JENKINS_BASE_URL` | Jenkins CI server base URL                                |
| `JENKINS_USER`     | Jenkins username                                          |
| `JENKINS_TOKEN`    | Jenkins API token (from `$JENKINS_BASE_URL/me/configure`) |
