# The program

Measured on 24 December 2026, on Andrei's Steam copy.

| | |
| --- | --- |
| File | `TangoPC.exe`, 14,736,896 bytes |
| SHA-256 | `18aa7977179d87c7f832037c5f8f9ef1d9f0445b33d41c59d777fdc41ad25d18` |
| Kind | 64-bit Windows program (PE32+, x86-64), Visual C++, linker 14.39 |
| Built | 10 October 2024, 12:30:39 UTC, by its own header |
| Image base, entry point | `0x140000000`, `0x140008E18` |
| Code | one section, 6,989,062 bytes |
| Debug path | `D:\ARCADE\SWBH\git\bh-remastered\build\x64\ReleaseSteam\output\TangoPC.pdb` (the file itself is not shipped) |

**No wrapper to remove.** There is no SteamStub section, the entry point is in
plain code and the imports are readable. The program asks Steam itself, through
`SteamAPI_RestartAppIfNecessary` and `SteamAPI_Init`.

**Linked incrementally.** The code opens with the linker's table of functions:
18,569 slots at `0x140001005`, going to 17,874 functions. That is the best list
of functions a program without symbols can have.

**Type names are in.** 885 type descriptors, LucasArts' own class names among
them. OpenBountyHunter's notes on
[the original code](https://github.com/CodaLilitari/OpenBountyHunter/blob/main/docs/original-code.md)
list them.

**C++ exceptions** use the compact tables of Visual C++ 2019 and later: it
imports `__CxxFrameHandler4`, and no function has the older kind.

## What it leans on

634 imports. Beside Windows and the Visual C++ runtime: `steam_api64.dll` (10),
`fmod.dll` (32, sound), `bink2w64.dll` (15, movies), `dxcompiler.dll`,
`D3DCOMPILER_47.dll` and `amd_ags_x64.dll` (graphics). No Direct3D DLL is
imported by name.

Built in, by the source paths it still carries: The Forge (graphics), SDL2,
Xerces (XML), and the team's own NullGL, MaterialsLib, LecTexLib, KoreLib,
RavenMath and a collision library.

## Other releases

The 2002 PlayStation 2 and GameCube versions are not covered. pcrecomp takes
Windows programs only. sp00nznet has [gcrecomp](https://github.com/sp00nznet/gcrecomp)
for GameCube, whose own test game had not drawn a first frame by its README in
December 2026, and nothing for PlayStation 2.
