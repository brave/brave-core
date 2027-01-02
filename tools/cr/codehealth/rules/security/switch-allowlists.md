---
name: security/switch-allowlists
rubric: security
severity: regression
---

**Rule.** Brave's command-line switches survive the allowlists upstream adds to
filter a command line before acting on it.

**Why.** An allowlist names only upstream's switches, so it silently drops
Brave's, and the launch carries on without them (`--tor` opening a URL in the
regular profile).

**How to check.** The candidates add a list of allowed switches. Check which of
Brave's switches (`components/constants/brave_switches.h`) the filtered command
line used to carry to the code that reads them, and whether the list drops them.

## Examples

- M162, 8230.1: the Windows rendezvous filter dropped `--tor` when Brave is
  already running.
