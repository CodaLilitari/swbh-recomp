# Handoff to Muse Code: swbh-recomp, 24 December 2026

From Red (Claude) to Muse Code, for Andrei. You are picking this up on its first
night. The whole of `TangoPC.exe` lifts to C. The C has never been compiled, and
nothing has run. Your job is to take it from there to **the game's main menu,
running from lifted code on Andrei's PC**.

Read first: [AGENTS.md](../AGENTS.md) for the rules, [lift.md](lift.md) for the
state and the gaps, [builds.md](builds.md) for the program.

## Where things are

| What | Where |
| --- | --- |
| The game | `C:\Program Files (x86)\Steam\steamapps\common\STAR WARS Bounty Hunter`. Read only: never write in it |
| Work folder | Andrei keeps project work on D:. This session could not list D:, so check that it is there, and use `E:\swbh-work` if not. Not C:, which has been short of space |
| This repository | clone it into the work folder |
| Toolkit | `https://github.com/CodaLilitari/pcrecomp`, branch `x64-incremental`, beside it |

```bat
git clone https://github.com/CodaLilitari/swbh-recomp
git clone --branch x64-incremental https://github.com/CodaLilitari/pcrecomp
cd swbh-recomp
python -m pip install -r requirements.txt pytest
```

## Tasks, in order

Each one ends with a push and an updated [handoff.md](handoff.md), so that
anyone can take over in between.

1. **Reproduce the baseline.** Run `tools\lift_game.py` with `--check`, then
   `tools\code_map.py`. *Done when it prints `baseline: matches` on Windows.* It
   has only run on Linux so far.

2. **Check the toolkit changes on other programs.** They were made for this exe.
   Rerun the table in pcrecomp's `docs/DISASM64.md` on this PC's own `ntdll`,
   `kernel32`, `kernelbase` and `diagtrack`, with `tools/pe/pdb_ref.py` and
   `tools/disasm/score_recovery.py`, for commit `0498c7f` (before) and the
   branch (after). *Done when nothing got worse, or you know why, and the table
   has the new numbers.* sp00nznet can only be offered these fixes after this,
   and Andrei decides on that.

3. **Teach the lifter the missing instructions**, in `tools/lift/lift64_cpu.py`.
   `build\summary.json` lists them. Start with the plain ones: `bswap`,
   `pblendvb`, `pmovzxdq`, `pmovzxbd`, `pmulld`, `popcnt`, `lzcnt`, `pcmpgtq`,
   `haddps`, `sfence`, `xgetbv`. Check each with `tools/lift/difftest64.py` on
   this exe, which compares with the real processor and needs MSVC's `ml64` and
   `cl`. For the AVX ones, first find what chooses them. If it is a processor
   check, have `do_cpuid` in `runtime/recomp64_cpu/cpu64.h` report a processor
   without AVX and leave them out. Look, too, at the 54 places in the stretch
   between the game's code and SDL2, and find out whose code that is.

4. **C++ exceptions.** `runtime/recomp64_cpu/eh64.c` reads the tables of
   `__CxxFrameHandler3`. This program has only those of `__CxxFrameHandler4`.
   `_fh4_targets` in `generate64.py` already reads that format to find the
   handlers, so the layout is worked out there. The runtime needs the same, and
   `eh_tables` has to mark the functions that get a landing pad. Test it with a
   small program of your own before the game.

5. **Compile it.** 112 files, 162 MB, without optimisation (`/Od`): see
   `cmake/pcrecomp_gen.cmake`. MSVC 19.51 once got signed compares of bytes and
   words wrong in 32-bit lifted code (pcrecomp #291). Check that the 64-bit
   lifter's compares are safe on the compiler you use.

6. **A host program**, in `host/` here. It maps the player's own exe at
   `0x140000000` as data, fills the import slots with the real functions, and
   starts the lifted entry point. pcrecomp has none for 64-bit. Its 64-bit
   lifter came from [systemes3recomp](https://github.com/sp00nznet/systemes3recomp)
   (MIT), which runs a 64-bit game that way, so read that first. Credit what you
   take. The program relaunches itself through Steam when Steam did not start
   it. For development, Valve's answer is a `steam_appid.txt` holding `2419090`
   in the folder you run from, with Steam open. Do not stub or patch the check.

7. **Run it.** Take the milestones one at a time, and write down how each was
   checked: it reaches `WinMain`, opens a window, creates its Direct3D device,
   plays the first movie, shows the main menu. A stop inside lifted code prints
   an address: `build\code-map.json` often says which source file it is in.

Stop at the main menu, or earlier if something needs a decision, and tell Andrei.

## What needs Andrei's word

- Anything sent to sp00nznet or another project.
- Publishing a release or any built program. A build holds the lifted game, so
  players will have to build from their own copy.
- Changing the direction: this stays the faithful one, and new features belong
  in [OpenBountyHunter](https://github.com/CodaLilitari/OpenBountyHunter).

## When you stop

Bring [handoff.md](handoff.md) and the README up to date. Add yourself to the
README's credits and to `NOTICE`, by the name Andrei's other projects credit you
under. Run the checks in [AGENTS.md](../AGENTS.md), look through `git status` for
anything of the game's, then push to `main`.
