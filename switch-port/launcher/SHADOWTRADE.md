# Shadowtrade on the Switch (C, new files only)

The PC launcher's Shadowtrade (`src/shadowtrade.js`, `shadow-entries.js`, `shadow-convert.js`, `trade-convert.js`, and the Shadowtrade rules of `save-pokemon.js`) in C, byte for byte. The card only: the PC's `LiveGame` is left out, because every exit of a game ends the Switch launcher's process.

| File (`src/host/`) | What it is |
|---|---|
| `shadowtrade_pool.{c,h}` | What a save does when a Shadow Pokémon leaves it or comes in: entries, the `.shadows` file and the stamp, `sh_take` / `sh_give` / `sh_restore` / `sh_outgoing`, `sh_accepts`, `sh_offer_problem` |
| `shadowtrade_convert.{c,h}` | A Pokémon of one game made the other's (`sh_read`, `sh_problems`, `sh_write`, `sh_shadow_for`); `shadowtrade_story.h` is made by `shadow-story-gen.js` |
| `shadowtrade_client.{c,h}` | The trades: journal (`state.json`, the PC's shape), `offer`, `sync`, `cancel`, the server's four calls |
| `shadowtrade_json.{c,h}` | The small JSON tree the journal and the server's answers use |
| `shadowtrade_card.{c,h}` | A game's card (`teambuild.c`'s `TbCard`) as `ShAccess`: the PC's `cardCopies` and `editCard` (copies, forms, extra boxes, the `.shadows` file and its stamp, the write) |

## Where it is wired (the Pokémon page, `pokepage.h`, section "Shadowtrade")

- **Button** "Shadowtrade" beside Online/Import (`I_PK_TRADE`, arg 60 and up), the page (journal rows with Cancel, "Send a Shadow Pokémon", "Check again"), and the list of the save's Shadow Pokémon (the ones that can go first, then why the others can't).
- **The card:** `shadowtrade_card.c` over `teambuild.c`'s `TbCard`; `teambuild.c`/`.h` only gained a few accessors (`tb_card_ncopy`, `tb_card_plain`, `tb_card_bank`, `tb_card_mark`, `tb_card_dir`, `tb_card_is_xd`, `tb_xd_section_at`, `tb_mon_form`, marked `[Shadowtrade]`); they add no dependency, so the existing teambuild tests link as before.
- **The server:** `swonline.c` gained `colo_online_server_url` and `colo_post_json` (one POST over the rooms' own https connection: `tls_open`, certificate and host name checked against `ca_roots.h`). `shadowtrade_client.c` refuses any url that isn't `https://` before it asks the transport, and a failed check is a failed call, so the trade is called off and the Pokémon comes back. The url is `COLO_TELEMETRY_URL` or the default room server, as on the PC.
- **Build:** `launcher/orre/build.sh` compiles the five `shadowtrade_*.c` and links them.
- **One game at a time:** a game's trades are finished while that game's page is open; the other game's wait in the journal (`ORRE_DIR/shadowtrade/state.json`, shared). The server is told the other game takes no Generation 4-7 Pokémon until then. The settings read are the chosen game's.
- **Files are replaced, not renamed over:** `fs_replace` (fsutil.c) steps the old file aside as `.old` (Horizon's `rename()` doesn't replace a file); a replace that stopped half way is taken back at the next read (`fs_recover`). Used for `state.json` and `.shadows`; the card itself is written by `tb_card_commit`.

## Tests (all against the PC's code, on copies of real saves, ASan and UBSan)

- `test/shadowtrade-pool-test.sh <save folder> <colosseum|xd>`: offers, takes, gives until the card is full (962 gives on Colosseum), the entries past the save's tables, the `.shadows` file written, rotated past 6 slots and read back, a damaged file.
- `test/shadowtrade-convert-test.sh <Colosseum save> <XD save>`: 4200 trades with 6 receiver settings and 714 Shadows made both ways, the refusals, the story table up to date.
- `test/shadowtrade-card-test.sh <save folder> <colosseum|xd>`: the card layer against `editCard` itself: a Shadow Pokémon taken out and given back, 60 more given until the entries pass the save's tables into `.shadows`, traded-in ones taken out; the written save, boxes and `.shadows` files are byte for byte the PC's (needs the checkout whose `teambuild.c` has `TbCard`).
- `test/shadowtrade-client-test.sh <Colosseum save> <XD save>`: 17 trades against a pretend server (match, match at once, refusal, no connection, 404, wrong id, cancel, ack fails, Generation 4, full save, XD both ways, write fails): the same requests, journal and saves; and a url that isn't https is never spoken to.

Not covered: the page itself and the real TLS connection (they need the console; the page compiles in the build container), the card layer's taking of an entry from the file beside the save (see below), and `entries` (no free entry) as a refusal, which a real save can't reach before the card is full.

## Known differences from the PC (two bugs there)

`shadowtrade.js` (`offer`, line 362) reads an XD Pokémon's record from the pack at `darkPokemon + shadowId * 0x48`. For a traded-in Pokémon on an entry from `0x100` up (the 45th one on), the record is in the file beside the save, so the PC sends other bytes. The C client reads the record by `sh_record` (the file for those ids), which is right, and the tests don't reach that case. The PC should use `entries.xdRecordAt(ctx, id)`.

`save-pokemon.js editCard` decides whether the entries beside the save changed by comparing `usedSide` before and after the change. Both are views of the same memory, so an entry cleared or written in place inside the existing length (taking a traded-in Pokémon out, or giving one that reuses a freed entry) looks unchanged: the file isn't written and the stamp stays, so a Pokémon given onto a freed entry keeps no entry data in the file. The C card layer compares copies, so it writes the file then; the test compares the files up to the first such take for that reason. The fix on the PC is to copy `sideBefore` (`Buffer.from(...)`).
