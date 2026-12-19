# Notes for AI agents: the Switch port

Read [README.md](README.md). The repo-wide [../AGENTS.md](../AGENTS.md) (changelog rule) applies too.

- Never edit the PC port. All Switch work stays in `switch-port/`, guarded with `__SWITCH__`.
- Minimal on purpose: no online, no launcher pages, no JavaScript. A new setting is one row in `minimal/src/host/minimal.c`.
- No game data in the repo (ISOs, saves, anything made from a disc).
- Test on a real Switch; Citron is a smoke test.
