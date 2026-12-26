# swbh-recomp

A static recompilation of **Star Wars: Bounty Hunter** (LucasArts, 2002; the
2024 PC release), built with [sp00nznet's pcrecomp](https://github.com/sp00nznet/pcrecomp):
the game's own program, translated to C, so that it can be built, read, changed
and compared against.

## Chapter 1 on Windows

[![Jango faces the Borhek in the Pit Fight Arena with the Fire and Lock On tutorial visible](docs/screenshots/swbh-win29-arena.jpg)](docs/screenshots/swbh-win29-arena.jpg)

*Pit Fight Arena in the recompiled Windows host. All three screenshots
come from the same 1280 × 720 run on 26 December 2026.*

| Main menu | Mission objectives |
| :---: | :---: |
| [![Play Game selected in the translated main menu](docs/screenshots/swbh-win29-menu.jpg)](docs/screenshots/swbh-win29-menu.jpg) | [![The pause menu shows Defeat the Borhek and Resume Game](docs/screenshots/swbh-win29-pause.jpg)](docs/screenshots/swbh-win29-pause.jpg) |

**Win29** reached the arena with Steam running in the background. The
Borhek knocked Jango down and his health dropped. Pausing brought up the
mission objectives, and Resume Game returned to the fight.

The game ran very slowly. Walking, jumping, firing and locking on remain
unconfirmed. Testing is paused. The [handoff](docs/handoff.md) records
what we observed and the remaining questions.

The Windows host uses a 44,977-entry translation built with
[PCRecomp be3d03d](https://github.com/CodaLilitari/pcrecomp/commit/be3d03d5a9b5fddbcbab9bd8744616e1087ca1cf).

## Original lift

| 24 December 2026, Steam build of 10 October 2024 | |
| --- | ---: |
| Functions found | 44,561, of which 19,855 are the linker's jump slots |
| Functions lifted | 44,756 |
| Lift errors | 0 |
| Places with an instruction the lifter does not know | 440 |
| Of those, in code we can pin to the game itself | 0 |

[docs/lift.md](docs/lift.md) has what these numbers do and do not say.

## Next to OpenBountyHunter

[OpenBountyHunter](https://github.com/CodaLilitari/OpenBountyHunter) is the
separate project for an engine of our own, in the spirit of
[OpenJKDF2](https://github.com/shinyquagsire23/OpenJKDF2). This one keeps the
original program's behaviour, so that the engine has something to be checked
against.

## Bring your own copy

The measured game baseline uses the Steam edition. Testing another edition
requires its own executable and matching files. This repository holds
tools, host source, documentation and screenshots. It never holds the game's files, or the C the tools
make out of them, which is the game's code in another form.

## Test the host without Steam

Use the [Win29 toolkit revision](https://github.com/CodaLilitari/pcrecomp/commit/be3d03d5a9b5fddbcbab9bd8744616e1087ca1cf)
with Python and Capstone. From a Visual Studio x64 developer prompt in
this checkout, choose a scratch directory outside all Git repositories.

```bat
python -B tools\check_host.py --pcrecomp ..\pcrecomp --out ..\scratch
python -B tools\check_standalone.py --pcrecomp ..\pcrecomp --out ..\scratch
```

The [Windows checks](host/README.md) build small original programs and
compare their native results to runs of the translations. They never start
the game. The second command uses CMake and Ninja to exercise the standalone
build from source to a Windows message loop. It also checks that a mismatched
input cannot be used. Existing platform requirements remain intact.

## Reproduce the original lift

Python 3.10 or newer, and Git:

```sh
git clone https://github.com/CodaLilitari/swbh-recomp
git clone --branch x64-incremental https://github.com/CodaLilitari/pcrecomp
git -C pcrecomp checkout --detach ec6fec35cc36b411e1401bf9fc3c032a495a6694
cd swbh-recomp
python -m pip install -r requirements.txt
python tools/lift_game.py --exe "<game folder>/TangoPC.exe" --pcrecomp ../pcrecomp --out ../scratch/baseline --check
python tools/code_map.py --exe "<game folder>/TangoPC.exe" --pcrecomp ../pcrecomp --out ../scratch/baseline
```

Use a fresh, empty output directory outside Git. The lift writes about
162 MB of C and a receipt that ties the catalog to the input executable.
The original baseline corresponds to the
toolkit commit in `data/toolkit.json`. The working toolkit has since changed.

## Documents

- [docs/handoff.md](docs/handoff.md): where the work stands and what comes next
- [docs/lift.md](docs/lift.md): the lift, measured, and its known gaps
- [docs/builds.md](docs/builds.md): the program itself
- [AGENTS.md](AGENTS.md): the rules for working here, for people and AI alike

## Credits

- **Andrei Kiralv**: the project and its direction
- **Red** (Claude, by Anthropic): the first survey and lift, the pcrecomp fixes behind them, these tools and notes
- **Muse Code** (Meta) extended the toolkit and runtime, built the Windows host and bridge, and tested through the win09 handoff.
- **Coda** (Codex, by OpenAI) ran Windows tests, extended the host, isolated the test profile and added regression coverage with Codex assistance.
- **[sp00nznet](https://github.com/sp00nznet)**: pcrecomp, which does the lifting

Licensed under the [Apache License 2.0](LICENSE) with an
[AI attribution addendum](LICENSE-ADDENDUM.md); [NOTICE](NOTICE) holds the
credits it protects. Not affiliated with or endorsed by Lucasfilm, LucasArts,
Aspyr or General Arcade.
