# The lift

This page records the original 24 December baseline. For the subsequent
Windows host, exception handling and local lift counts, see the
[current handoff](handoff.md).

`tools/lift_game.py` finds the functions of `TangoPC.exe` and translates each to
C. `data/baseline.json` holds the counts, and `--check` compares a run with them.

## What is solid

- **The list of functions.** It starts from the linker's own table and the
  unwind table, so little is guessed. Only 336 functions had to be found by
  following code.
- **Every switch resolves.** 449 of them. The 148 other jumps through a register
  are calls through pointers, by the look of the code before each.
- **No lift errors**, and the same input gives the same counts every time.

## What is not known yet

- Whether the C compiles. Nobody has tried.
- Whether it behaves like the original. Nothing has run, and nothing has been
  compared call by call.
- How exact the list of functions is. There is no debug file for this exe to
  score it against.

## Known gaps

**440 instructions the lifter does not know.** Reaching one stops the program.
`tools/code_map.py` says where they are, by the source paths the exe carries:

| Where | Addresses |
| --- | ---: |
| Between the texture tools (LecTexLib) and Xerces | 306 |
| Between the last function we can pin to the game and SDL2 | 54 |
| Between c_hashmap and Xerces | 54 |
| In or beside other libraries | 26 |
| Inside the three stretches we can pin to the game | 0 |

The second row is open: that stretch has no source paths, so it may hold game
code. Most of the 440 are AVX and SSE4.1. The AVX ones are probably chosen when
the program starts, by what the processor can do. That is a guess until someone
finds the check.

**37 addresses are data read as code**, by their nonsense instructions. Nothing
should reach them.

**148 guards on 128-bit division** only stop the program if a true 128-bit
division comes along.

**C++ exceptions.** The program uses `__CxxFrameHandler4` throughout.
pcrecomp's 64-bit runtime can walk the older `__CxxFrameHandler3` tables only,
so a `catch` in lifted code will not work yet.

**No host program.** For 64-bit games pcrecomp has the CPU header and the
exception code, and nothing that loads the image and starts it.

## What it took

Four general fixes to pcrecomp, on the
[`x64-incremental`](https://github.com/CodaLilitari/pcrecomp/tree/x64-incremental)
branch of our fork, with a test. Its
[DISASM64.md](https://github.com/CodaLilitari/pcrecomp/blob/x64-incremental/docs/DISASM64.md)
explains them. Before them the lifter had to add 7,499 entries on its own, and
now it adds 195.
