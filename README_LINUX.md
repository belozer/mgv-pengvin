# MGV Voice Hook — native PengVIn/Linux port (work in progress)

This is the first native Linux porting pass. It is **not yet a release-ready mod**.

## What is included

- PengVIn Native Mod ABI 1.5 entry point (`pengvin_mod_entry`).
- Game identity and `WavePlayer` vtable/code validation using `title_base`, `title_image_size`, `title_timestamp`, and `memory.read`.
- Staged replacement of `WavePlayer` vtable slot 27 through `hooks.stage_patch`.
- The original voice index/PAK lookup, Opus decoding, decoder worker and PCM mixing implementation are retained in `mixer.cpp`.
- Two volume controls (Russian dubbing and original English voice) are registered with the PengVIn Config API and mirrored into the game Audio settings menu.
- Config API values provide defaults and host-managed persistence; changes made in the game Audio menu are sent back to the registered settings.
- A Linux/POSIX compatibility layer for the mixer file I/O, allocation, worker thread and condition-variable operations.
- Microsoft x64 ABI retained for the game-facing `WavePlayer` callback and original function call.

## Deliberately not ported in this pass

Windows proxy DLL (`winmm`), loading-screen hook, VFS patch, and Windows performance diagnostics. The original `vfs_patch.cpp` is not part of the current build script and is unrelated to the core voice mixer path.

## Build

Dependencies: CMake >= 3.20, GCC/Clang with x86-64 `ms_abi` support, pthreads, and Opus development headers/library (`pkg-config` package `opus`).

```bash
sudo pacman -S --needed base-devel cmake pkgconf opus
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The output is `build/libmgv_voice.so`. Install it in a PengVIn mod directory with `mod.toml` and the voice assets (`voices.idx`, `voices.pak`, optional patch PAKs).

## Important validation still required

1. Confirm the target PengVIn nightly accepts the `stage_patch` on the vtable data slot and applies it before the game calls it.
2. Confirm `host->mod_dir` points to the directory containing the voice PAK files in the installed mod layout. If not, adjust the data path convention.
3. Test the ABI at runtime: the replacement callback is `ms_abi`; the original function pointer is also called with `ms_abi`.
4. Check mapping/worker lifetime and shutdown behavior under the actual host.
5. Verify the two injected Audio-menu sliders, live gain changes while dragging, and persistence through PengVIn Config API across game restarts.
6. Run in-game tests. The code is not claimed to be runtime-verified yet.
