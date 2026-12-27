# Notes for AI agents: the Switch port

Read [README.md](README.md). This file is the Switch port's own; the repo's other `AGENTS.md` is not used here.

- Never edit the PC port. All Switch work stays in `switch-port/`, guarded with `__SWITCH__`.
- Offline only, on purpose: no rooms, no co-op over the internet, no replays, no trade or download servers, no JavaScript on
  the console. The launcher is C (`launcher/src/host`); its settings come from the PC launcher's (`launcher/gen.js`, `launcher/switch.json`).
- No game data in the repo (ISOs, saves, anything made from a disc).
- Test on a real Switch; Citron is a smoke test.
- One build at a time (`pgrep -af 'setup.sh|build-impl'`); a changed file under `games/port-patches` needs
  `COLO_STRICT_PATCHES=1 ./setup.sh build` to show a patch that no longer fits. The PC port moves on its own: `pins.env`
  holds the commits the Switch port is built on, moved on purpose (`./setup.sh fetch` keeps them).
- Every visible text the port adds goes through the language file (`TR()` in the games, `text()`/`TRF()` in the launcher),
  in `template.txt` and `de.txt`; run `python3 launcher/test/i18n-keys-test.py` and `launcher/test/i18n-ingame-test.sh`. Game
  text (dialogue, Pokémon, moves, items) is the disc's language pack, not ours.
- In-game menu looks come from `games/src/host/orrelook.h`; `games/tests/panels/run.sh` must stay green (it also proves the
  PC build is unchanged by the patches).
- Keep debug switches off by default and out of shipped `settings.txt`; no IP addresses, paths of your machine or names in the
  repo.

## Port patches (`games/port-patches`)

- Names are `<number>[letter]-<part>-<what>.patch`; they apply in number order (`patch_key` in `games/prepare.py` and
  `games/refresh-patches.py`: 58 < 58a < 59 < 100; plain name order would put 100 before 20). A new patch takes the next
  free number; one that must go between two takes the earlier one's number and a letter (`143b-…`). In code and docs a
  patch is named `patch 143`.
- 2026-12-23: the `99b … 99zzzzzzzzzs` names became `100 … 202`, same order; old and new names are in
  `games/port-patches/RENAMED.txt`.
- After a change in this folder: `COLO_STRICT_PATCHES=1 ./setup.sh build` for both games.

### Debug-only patches

Measurement, logs and test aids: nothing a player sees, each off unless its switch is set. Safe to take out when the
later patches of the same files still apply (build both games strict).

| patch | switch | what |
|---|---|---|
| `24-sms-gx-test-aids` | `SMS_GX_TEST_*`, `SMS_GX_GL_DEBUG`, `SMS_GX_GL_TRACE`, `SMS_GX_NO_CLIP` | renderer test modes and GL logging |
| `36-host-task-times` | `COLO_TASK_TIMES` | per-task ms in the log |
| `37-host-profiler-hook` | `COLO_PROFILE` | the sampling profiler's hook |
| `38-host-floor-tour` | `COLO_FLOOR_TOUR` | walks every floor (shader seeds, smoke test) |
| `44-sms-gx-gpu-times` | `SMS_GX_GPU_TIMES` | GPU time per batch and copy |
| `114-host-bottleneck-counter` | `COLO_BOTTLENECK` | which thread holds a frame back |
| `125-sms-gx-gpu-times-copy-info` | `SMS_GX_GPU_TIMES` | size and format of each timed copy |
| `134-sms-gx-switch-test-tev-free` | `SMS_GX_TEST_FLAT=3` | a timing test without the TEV arithmetic |
| `166-sms-gx-switch-gpu-times-heavy-frames` | `SMS_GX_GPU_TIMES_BLENDED` | times the heavy frames, not one in 600 |
| `184-sms-gx-switch-dk-present-times` | `SMS_GX_DK_PRESENT_TIMES` | deko3d present timing |
| `186-host-switch-starters-face-times` | `COLO_STARTERS_LOG` | how long the starter picker's faces take |

Not debug, but experiments that are off by default (kept for the performance work): `181-…-zero-skip`, `182-…-fx-fast`,
`183-…-fx-opaque`, `185-…-fx-lowres`.

Taken out: `99zw-sms-gx-gpu-times-clear-apart` (2026-12-23, kept outside the repo).
