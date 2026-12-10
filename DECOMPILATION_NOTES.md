# HPsMenu v117 — recovered source

This directory contains the recoverable C++ source for the supplied native x64 DLL.

## Evidence

- Input: `HPsMenu_v117_monkey_cosmetic.dll`
- SHA-256: `4E3E10AAE8A83C07A43CA081F8E7B4374B89FAA8830047D480928175287824F8`
- Format: PE32+ / x86-64 native DLL
- No exported functions were present.
- The binary identifies the project as a MinHook + Kiero + Dear ImGui DirectX 11 internal DLL.
- Embedded UI strings match the recovered project, including `HP's Menu v117`, `MONKEY MODE`, and `Monkey mode (cosmetic)`.

## What was recovered

The `hp'sInternal` tree is the matching C++ project found in the workspace, including:

- menu/UI implementation in `src/gui.cpp`
- hooks and module logic in `src/hax.cpp`
- DLL startup in `src/dllmain.cpp`
- configuration and IL2CPP layouts in `hdr/`
- bundled Dear ImGui, Kiero, and MinHook code in `ext/`

## Limitations

This is source recovery, not a byte-for-byte decompilation. Native compilation removes original comments, local variable names, type information, and some control-flow structure. The recovered project is therefore the closest matching source available from the DLL and workspace artifacts; it may need offset or dependency updates before rebuilding against a different game version.

The DLL contains no usable export table, so it should be loaded by the target process in the same way as the original rather than called through a normal exported API.
