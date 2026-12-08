# The native Linux build

The same `src/` and engine as the Windows x64 build, compiled with clang for x86-64 Linux. No Wine at run time.
What Windows and its middleware provide is replaced by:

| path | stands in for | on |
|---|---|---|
| `compat/` | the Microsoft compiler's keywords and C runtime names; `<windows.h>` is Wine's SDK headers (headers only) | glibc |
| `../src/platform/SdlHost.*` | the window, the event loop, keys, mouse cursor, monitors (user32): the game calls SDL here itself | SDL3 |
| `winshim/` | the kernel32 / shell32 / winmm calls the game and engine make (files, threads, timers); the program's entry | SDL3 |
| `d3dx/` | D3DX 9 (`d3dx9_43.dll`) | Wine's d3dx9 sources built natively, vkd3d-shader for HLSL |
| `miles/` | Miles Sound System (`mss64.dll`): the 52 calls the game makes | a software mixer on an SDL3 audio stream |
| `bink/` | Bink (`binkw64.dll`): the 10 calls the game makes | FFmpeg's Bink decoder |
| DXVK, built natively | Direct3D 9 (`d3d9x64.dll`) | Vulkan 1.4 |

## Building

Needs docker, Python 3.11 and git. Everything else is in the image.

    docker build -t pirates64-linux-build linux/docker       # once: clang 20, SDL3, DXVK, vkd3d, FFmpeg
    python3 tools/gamebryo/port.py prepare                    # once: the engine working copy, build/gamebryo/src
    python3 linux/tools/enginepatch.py apply                  # once: the engine's Linux changes on top
    python3 linux/tools/gensources.py                         # the source lists, from the Visual Studio projects
    docker run --rm -u $(id -u):$(id -g) -v $PWD:$PWD -w $PWD pirates64-linux-build \
        python3 linux/tools/casefix.py /usr/include/wine/wine/windows    # headers included in another letter case
    linux/build.sh                                            # -> build/linux/pirates64
    linux/package/build-appimage.sh [--bundle-game DIR]       # -> release/Pirates64-<build>-x86_64.AppImage

`CMAKE_ARGS=-DPIRATES_ASAN=ON BUILD_DIR=build/linux-asan linux/build.sh` builds with AddressSanitizer.

## Running what you built

The game runs from the current directory (or `PIRATES_GAME_DIR`), which must hold the original's `Assets` and
`custom`, plus `pirates64_assets` and `KeyMap_WASD.ini` from `dist/` (links will do), and be writable (`Config.ini`).
It needs `libSDL3.so.0` and `libdxvk_d3d9.so.0` from the image's `/opt/deps/lib` in `build/linux/lib`.
Saves are in `$PIRATES64_DOCUMENTS/My Games/<folder name>/` (default `~/.local/share/pirates64/Documents`).
`PIRATES64_DEBUG=1` sends the game's debug output to stderr. `/headlesstest /script=<file>` works as on Windows.

Controllers are read through SDL on both platforms; what each button does, the options and their `Config.ini` keys
are in `docs/features/gamepad.md` and `dist/README.txt`. Linux-only: a Steam Deck (or a pad Steam Input presents)
gets the Deck's glyphs, and at a name field the game asks Steam for its on-screen keyboard (`SteamKeyboard = 0` in
`[Modern]` turns that off). Setting up the AppImage on a Deck is in `README-steamdeck.md`, which the AppImage also
prints with `--steamdeck`.

## What differs from the Windows build

- Source changes are under `#ifdef PIRATES_LINUX`: the window, the message loops and the monitors in
  `platform/Application.cpp` and `WinMain.cpp` are written on SDL there, and each user32 call elsewhere (key
  state, cursor, window geometry) has its `platform/SdlHost.h` counterpart beside it (`linux/tools/sdlcalls.py`
  did the single-call sites). The game's input vocabulary stays Windows' (WM_ message numbers, VK_ key codes:
  `KeyMap.ini` is written in them); SdlHost turns SDL's events into it. The rest are a handful: records through
  `...` in the text formatter, the image bounds in `IsStaticSceneModel`, SDL's shutdown in `Gamepad.cpp` or are plain portability fixes that compile the same on Windows (`va_copy`, `LONG` for an
  interlocked counter, two missing includes, an `i64` suffix).
- A few things SDL has no call for stay on POSIX inside `winshim/`, each marked there: truncating a file, creating one
  exclusively, mapping the archives (`mmap`), the single-instance lock file, `chdir`, and `/proc/self/exe`.
- `cpu_gate.cpp` and `CrashHandler.cpp` are not built: a crash prints a stack to stderr, there is no hang watchdog
  and no minidump.
- No Steam presence, no file type registration, no shortcuts (the Windows shell's).
- 3D sound is this project's stereo panner, not Miles's; movies' sound is a voice of the same mixer.
- The number pad is always digits (Num Lock is not consulted), and the animated wait cursor is the system's.
