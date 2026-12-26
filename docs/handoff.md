# Where the work stands

## Win29, Pit Fight Arena, 26 December 2026, Coda

**Paused at Andrei's request.** The latest gameplay checkpoint is Win29.
The subsequent Win30 timing experiment ended during the loading sequence.
Its instrumentation remains local. The older entries below record earlier
goals and results.

### What ran

The translated 1280 x 720 process used the October 2024 Steam executable,
the real Steam library and an isolated test profile. Steam ran in the
background. The host SHA-256 was
`1fa066b0c9f4ad6f1e385c13acc781087a114500952bee750789c46b330d5d22`.
The working [PCRecomp source](https://github.com/CodaLilitari/pcrecomp/commit/be3d03d5a9b5fddbcbab9bd8744616e1087ca1cf)
is on the matching branch. The baseline files still describe the original
lift. Win29 reused the existing local translation and recompiled the unit
that reads the stack limit with the updated forced include. The lookup
check passed for 44,977 entries and 634 imports. The earlier full fixture
results below predate the Win29 changes.

### Observations

- Play Game led to the opening movie. Escape skipped it. Chapter 1
  finished loading, and the arena introduction led to live gameplay.
- The level, characters, health and weapon display, and Fire and Lock On
  tutorial rendered. The view moved with the mouse. The Borhek knocked
  Jango down and his health fell. Escape opened the mission objectives.
  Resume Game returned to the fight.
- The process's Windows audio session showed nonzero output during the
  fight. Audio quality and synchronization remain unverified.
- The game advanced very slowly. Short input trials did not establish
  reliable movement, jumping, firing or lock-on. The message log measures
  calls into Windows and cannot establish a frame rate. The cause of the
  slowdown is open. No level completion, save reload or GOG run was tested.
- Win29 ran for 484 seconds in total. The coordinator forced both Win29
  and Win30 closed. The regular saves, settings and installation log
  matched their pre-run checks. A clean exit from gameplay remains open.

Private evidence stays outside Git under `worker/reports/windows/win29`.
The run receipt, input observations, audio meter and images document this
session. The [host notes](../host/README.md) describe stack and input
handling. The remaining question for a future session is where the arena
spends its frame time and whether held inputs produce repeatable actions.

## Win21, 26 December 2026, Coda

Andrei authorized Steam in the background for this test, superseding
the Steam-free constraint in the older entries. At 08:13 EST the local
translated process displayed the main menu. Down changed Play Game to
Options, then Up returned to Play Game. No item was opened. The process
exited with code 0 after a window close. The engine logged an archive
still holding open files during shutdown. Normal saves, settings and
installation log were unchanged. New files stayed in the test profile.

The PC input was the original 10 October 2024 Steam build. The working
host SHA-256 is
`6d1699ff9efdad6f4f6186c4aebf5196b3a00056e0ab9aa604793afa38723bed`.
The Steam library and ownership check are unchanged. Use the staged
input, a fresh isolated profile and the local test runner. Click once
on the warning, then press Down at Press Any Key. Allow the menu to
load. The message trace shows a 6.937-second gap during this transition.
Avoid repeated input. Verify the window owner before testing the highlight.

The [host notes](../host/README.md) cover the callback and import changes.
Nine Python tests, six native-versus-translated programs, the bridge,
lookup and callback pool checks passed locally. Win21 reused the existing
115 translation objects. No fresh lift or public baseline update was made.
Private evidence is in `worker/reports/windows/win21` outside the repository.
Gameplay and save loading remain untested. Muse remains paused.

## Win15, 26 December 2026, Coda

Andrei asked for the real main menu without Steam. The live installation,
staged test copy and original backup all match the same Steam executable
in `data/known-builds.json`. Win14 remains unchanged on disk. No game
or Steam session was launched in this pass.

The new [standalone build path](../host/README.md) passed an end-to-end
check using a message-only Windows program. Its 503 lifted functions
belong to the fixture. Native and translated results matched. Missing and
wrong input paths were rejected. The code map now checks the translation's
input and catalog hashes. Pre-receipt outputs should be left intact and
given a separate fresh translation if a new code map is needed.

To continue, obtain a separately supplied standalone Windows build with
its matching files. Confirm the edition before using its own translation
and new isolated profile. Check dependencies before launch. A working
menu still requires a visible selection change in the translated process.
Stop at that point. There is no GOG compatibility or menu result yet.

## 26 December 2026, Coda

The Windows work is local. Keep Muse paused, keep generated files outside
the repositories, and keep this pass entirely Steam-free. Do not publish
the build. The separate OpenBountyHunter project is unchanged.

- Muse Code built the host and worked through win09. Coda verified an
  opening logo at win10 and introduced isolated test profiles at win11.
  Win12 hit the old limit of 1,024 callbacks. Win13 raised the capacity
  to 8,192. The win13 log records graphics initialization and resource
  loading. The window stopped responding during observation. The run
  ended after a coordinator stop at 363.787 seconds with exit code 0.
  The cause of the pause and the state of the menu remain unknown.
- Win14 reuses the step8 lift and the existing generated objects. There
  are 44,977 lifted functions, 634 imports, 113 function translation
  units and zero lift errors. The original pinned counts below remain
  historical. No new toolkit pin or release was made.
- Win14 indexes the sorted function table and skips binary searches
  outside the sorted import range. The lookup regression checked every
  entry, its neighbours and high-bit variants. Timings measure lookup
  work alone. No game load time or frame rate was measured.
- The [standalone tests](../host/README.md) cover the Windows bridge,
  native versus translated results, nested message handling, an induced
  pause, and concurrent callback registration. They use invented inputs.
  The win14 game host linked but was not run against game data.

The next unverified milestone is a responsive main menu. If a later pass
allows normal ownership checks, use the isolated working copy and a new
test profile. Enable `SWBH_TRACE_PUMP=1` and check whether message processing
resumes during loading. Confirm the translated process owns the window and
that a menu selection can change. Stop there without entering gameplay.
Until then, use the standalone suite. The installation and user saves
must stay untouched.

## Original handoff

**24 December 2026, Red (Claude).** Paused after the first night at Andrei's
request, and handed to Muse Code.

- Done: the survey of the program, the full lift, four fixes in the toolkit with
  a test, the tools here, a baseline to check against.
- Not started: compiling the C, a host program, running anything.
- Next, in order: [the handoff to Muse Code](handoff-muse-2026-12-24.md).

Nothing is half-finished: what was made is pushed, here and on the toolkit's
`x64-incremental` branch.
