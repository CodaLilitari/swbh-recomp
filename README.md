# swbh-recomp

A static recompilation of **Star Wars: Bounty Hunter** (LucasArts, 2002; the
2024 PC release), built with [sp00nznet's pcrecomp](https://github.com/sp00nznet/pcrecomp):
the game's own program, translated to C, so that it can be built, read, changed
and compared against.

**Not playable yet.** The whole program lifts to C. Nobody has compiled that C
or run it.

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

You need the game: *STAR WARS: Bounty Hunter* on Steam. This repository holds
tools, notes and counts. It never holds the game's files, or the C the tools
make out of them, which is the game's code in another form.

## Try it

Python 3.10 or newer, and Git:

```sh
git clone https://github.com/CodaLilitari/swbh-recomp
git clone --branch x64-incremental https://github.com/CodaLilitari/pcrecomp
cd swbh-recomp
python -m pip install -r requirements.txt
python tools/lift_game.py --exe "<game folder>/TangoPC.exe" --pcrecomp ../pcrecomp --check
python tools/code_map.py --exe "<game folder>/TangoPC.exe" --pcrecomp ../pcrecomp
```

The first command takes about a minute and writes 162 MB of C to `build/`. It
ends with `baseline: matches` when your result is the same as ours.

## Documents

- [docs/handoff.md](docs/handoff.md): where the work stands and what comes next
- [docs/lift.md](docs/lift.md): the lift, measured, and its known gaps
- [docs/builds.md](docs/builds.md): the program itself
- [AGENTS.md](AGENTS.md): the rules for working here, for people and AI alike

## Credits

- **Andrei Kiralv**: the project and its direction
- **Red** (Claude, by Anthropic): the first survey and lift, the pcrecomp fixes behind them, these tools and notes
- **[sp00nznet](https://github.com/sp00nznet)**: pcrecomp, which does the lifting

Licensed under the [Apache License 2.0](LICENSE) with an
[AI attribution addendum](LICENSE-ADDENDUM.md); [NOTICE](NOTICE) holds the
credits it protects. Not affiliated with or endorsed by Lucasfilm, LucasArts,
Aspyr or General Arcade.
