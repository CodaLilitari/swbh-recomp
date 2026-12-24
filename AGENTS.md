# Working on swbh-recomp

For anyone, human or AI. Where the work stands: [docs/handoff.md](docs/handoff.md).

## Never commit the game

- No game files: no exe, DLL, `.buny`, movie, texture, model, sound or text.
- Nothing made out of them either: no lifted C, disassembly, decompiled code,
  function bytes or IDA and Ghidra databases. All tool output goes in `build/`,
  which Git ignores.
- Fine to write down: addresses, counts, hashes, class, function and file names,
  and a few instructions to make a point.
- Tests run on data written here, so they pass without a copy of the game.
- Look at `git status` before every commit, and run the audit below.

## Ways of working

- The game's folder is read-only for us. Never write into it.
- Leave Steam's check alone. The program asks Steam at the start; run it with
  Steam open and signed in to the account that owns the game, and pass
  `steam_api64.dll` through untouched.
- General fixes belong in the toolkit: the `x64-incremental` branch of
  [our pcrecomp fork](https://github.com/CodaLilitari/pcrecomp), with a test.
  Then move `data/toolkit.json` and `data/baseline.json` here in one commit.
- Contact with other projects (issues, pull requests, messages) goes through
  Andrei. That includes sending toolkit fixes to sp00nznet.
- Addresses are virtual addresses in the Steam build of 10 October 2024
  (SHA-256 `18aa7977…`), image base `0x140000000`.
- Say how each claim can be checked. Mark guesses as guesses. When something
  turns out wrong, correct the document.
- When you stop, bring `docs/handoff.md` and the README up to date, then push.

## Checks

```sh
python -m pytest -q tests
python ../pcrecomp/tools/audit_repo.py .
python tools/lift_game.py --exe "<game folder>/TangoPC.exe" --pcrecomp ../pcrecomp --check
```

## Credits

[NOTICE](NOTICE) credits the AI collaborators by name, and the
[addendum](LICENSE-ADDENDUM.md) keeps those credits in every copy. Add yourself
there and in the README when you contribute.
