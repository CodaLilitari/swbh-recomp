# The host

## Standalone Windows tests

From the project root in an x64 Visual Studio developer prompt, use
Python with Capstone and the matching local PCRecomp tree.

```bat
python -B tools\check_host.py --pcrecomp ..\pcrecomp --out ..\scratch
```

The runner creates a new `host-check-*` directory outside Git for each
run. It saves each stage's log and a `results.json` report. Only a run
with exit code zero and `complete` set to true passed all checks. Keep
each fixture, its DLLs and its host together in the test directory.
These builds contain only the test programs. No game or Steam installation
is required.

The bridge test checks argument passing. Six programs compare native
and translated output for the message loop, imported function pointers,
COM objects, one-time initialization, file callbacks and sound callbacks.
The initialization fixture also supplies the objects for checking the
lookup table and ten four-thread callback tests.

## Win14 lookup and message timing

At startup the host builds a read-only lookup index for the life of the
process. Each occupied slot names a row in the generated table, and a hit
requires the full 64-bit address to match. The 44,977-entry build uses
512 KiB for this index. Allocation failure leaves binary search available.
`check_lookup.c` compares both paths, including addresses next to every
entry. Its timings use synthetic queries and invented import addresses.

Set `SWBH_TRACE_PUMP=1` in the test process to log per-thread entries
into PeekMessageW, GetMessageW and DispatchMessageW. The first call to
each API, a gap of at least two seconds, or five seconds of continued
traffic produces a line. The log contains counts and timing only.
It reports gaps when the next call arrives, so an absent line alone
cannot establish a hang. A blocking GetMessageW can also produce a gap.
The message-only test checks that tracing is off by default, then
introduces a 2.1-second delay and verifies the reported gap and output.

## Standalone Windows builds

The standalone path has been exercised with the original message-loop
fixture only. The [GOG edition](https://www.gog.com/en/game/star_wars_bounty_hunter)
has an offline installer. Its compatibility is unknown. Keep every edition
in its own working directory with its matching libraries and data.

From the project root in a Visual Studio x64 prompt, the following check
builds a fresh fixture and runs it without any game installation.

```bat
python -B tools\check_standalone.py --out ..\scratch
```

For a separately supplied standalone edition, use a fresh external output
and create a new translation with `tools/lift_game.py --standalone`. Supply
the exact executable with `--exe` and a new directory with `--out`. Check
the translation report before building. Use the same paths with
`tools/code_map.py` to check the input and catalog against the completed
receipt. An unrecognized build remains unverified. The original reference
counts apply only to the executable listed with that baseline.

Configure CMake with `-DSWBH_STANDALONE=ON` and point `GEN_DIR` at the
fresh translation's `gen` directory. CMake requires a standalone receipt
and compiles its input digest into the host. At startup the standalone host
requires an absolute input path and verifies the bytes before use. The known
Steam build is rejected. The checks cover direct Steam API and client
imports and cannot rule out dependencies requested dynamically.

## Full game host for the original Steam baseline

`swbh-host.exe` runs the lift. It maps your own `TangoPC.exe` as data at
`0x140000000` (never executable, so the original bytes cannot run), puts
the real export addresses in the IAT exactly as the OS loader would, and
starts the lifted entry point. Real addresses are load-bearing: guest code
also reads a slot as a value and may hand it to a native API (the win04
example is a `WNDCLASS` whose `lpfnWndProc` is the imported
`DefWindowProcW`), so a sentinel there gets executed by USER32. Calls made
by lifted code still arrive in `host.c`, because dispatch recognises those
addresses and routes them through the HLE layer; only a slot that fails to
resolve keeps a sentinel, so its failure names the import.
`check_import_pointer.c` is the synthetic regression for that shape.

Guest-implemented COM/WinRT objects get the same treatment in the other
direction. For calls that may take objects, the host scans the integer arguments for
an object whose vtable is a run of guest addresses and rewrites those
entries in place with callback thunks, so native code can call the
methods while the object pointer and layout stay exactly as the guest
made them (win05: an activation factory AddRef-ing the static event
handler objects SDL registers; win06: a heap-allocated text-services
sink whose AdviseSink calls QueryInterface the same way, so the object
may sit anywhere safely readable as long as its vtable is a guest-image
table of guest code). Lifted calls through the same vtable are
routed back by dispatch, which recognises thunk addresses.
`check_com_object.c` is the synthetic regression for that shape.
Imports cross to
the real DLLs in `bridge.asm`; callbacks, guest threads, `_initterm`,
`_CxxThrowException` (routed to pcrecomp's FH3/FH4 guest EH in `eh64.c`),
and CRT exit helpers are wrapped in `host.c` where the native implementation
would call a guest address as machine code. Plain function-pointer
callbacks to known APIs are substituted at that same boundary too;
`check_initonce.c` covers the `InitOnceExecuteOnce` case from win08.

The movie library registers four file callbacks with `BinkSetOSFileCallbacks`.
These use the same callback bridge, so the game can read movies using
its own filesystem. `check_file_callbacks.c` tests the registration with
an isolated synthetic DLL and four functions that return small integers.
Keep the entire fixture in a separate directory outside the checkout,
away from the game and from the regular host.

When creating a sound, the supported FMOD 2.02 Win64 build takes a
224-byte descriptor. The host passes a temporary copy if any callback
is a guest function. It leaves the original descriptor, ordinary data
pointers, nulls and native callbacks alone. See the [FMOD 2.02
binding](https://github.com/fmod/fmod-for-unity/blob/2.02/Assets/Plugins/FMOD/src/fmod.cs)
for the field order. The isolated pair built from
`check_sound_callbacks.cpp` tests no descriptor, data only, four file
callbacks and all nine fields. Its fixture DLL belongs only beside the
synthetic test executable in a separate test directory.

## Callback capacity

The first 1,024 slots filled during startup on win12. The host now keeps
8,192 fixed slots. Reverse lookup verifies the range and the alignment,
then checks the published count under the same lock used for allocation.
Each caller retains its own result before releasing the lock.
`check_thunk_pool.c` tests duplicate registration, reverse lookup,
invalid addresses and four concurrent workers using synthetic data.

## Win21 timing and stack bounds

The host classifies a small set of memory, allocation and string functions
once when resolving imports. The DLL and export must both match. These
functions take no COM interfaces, so they can use the normal native call
directly without querying the pages of potential objects in unused argument
slots. Other imports and dynamic methods retain their original handling.
The lookup fixture covers same-name functions in other libraries.

A callback on a new thread can have less than 1 KiB above its native
return address. The host checks the thread stack limits before copying
the outgoing arguments and zero-fills the unused tail. Fault reporting
walks only the remaining whole words in a known guest stack. The callback
pool test covers a short source, the Win64 home area and both stack ends.

## Win29 stack probes and key messages

A large translated function can query the Windows stack limit through
`rd_gs64(0x10)`. The forced include routes that read to the active guest
stack. Both the normal and callback stack have a reserved page below
their committed storage. Entry also leaves room for the 1 KiB outgoing
argument area copied by the bridge. Rebuild generated units with the
current `host_todo.h` when changing this helper. Relinking only the host
leaves the old probe in the translated code.

With a separate test profile, `SWBH_GAME_SCANCODES=1` fills the scan-code
field of an already delivered control key message when it is missing.
This affects PeekMessageW and GetMessageW in the translated application.
Existing scan codes, extended keys and character messages pass through.
The option is off by default. The lookup fixture checks the stack limits,
reserved pages, entry alignment and representative key messages.

## Isolated Windows testing

Set `SWBH_TEST_DOCUMENTS` in the test process to an existing absolute
directory on a local drive to use a separate game profile. This changes
only the translated program's request for the current user's Documents
folder. Check the host log for `Documents resolved to test profile`.
If unset, the game uses the normal profile and may create save files
even if you exit during the intro. The engine also writes `SWBH.log`
next to its input. For read-only installation tests, pass an absolute
path to an exact working copy of `TangoPC.exe` as argument 1. Keep
its original data files and libraries together there. Leave Steam running.

## Building the host

Build it with the lift beside it, outside any checkout.

```bat
python tools\lift_game.py --exe "<game folder>\TangoPC.exe" --pcrecomp ..\pcrecomp --out <builddir>\lift
cmake -S host -B <builddir>\build -DPCRECOMP=..\pcrecomp -DGEN_DIR=<builddir>\lift\gen
cmake --build <builddir>\build -j2
```

Run it with Steam open and a `steam_appid.txt` holding `2419090` beside the
host executable. The game performs its own Steam check, untouched.
`SWBH_TRACE_HLE=1` logs every import call, `SWBH_TRACE_EH=1` every throw;
both go to stderr and `host.log` beside the executable. A stop inside lifted
code prints a guest address: `build\code-map.json` (from `tools\code_map.py`)
usually says which source file it came from.

Known simplifications, recorded rather than hidden: guest unwind-map
destructor actions are not run for frames a throw passes over (as in
pcrecomp's FH3 path), guest `atexit` destructors are skipped at process
exit, and registration with Steam alone does not establish that any
particular asynchronous callback was delivered. The host passes the
registration to Steam and applies the general vtable handling above.
