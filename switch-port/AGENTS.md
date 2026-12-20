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
