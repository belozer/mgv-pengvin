# MGV Voice Hook — native PengVIn/Linux port

This directory contains the native Linux implementation of MGV Voice Hook for PengVIn. It loads as a PengVIn Native mod (`libmgv_voice.so`); it does not use the Windows `winmm.dll` proxy or the Proton/ASI loading path.

The port has been built and exercised in-game on the target PengVIn setup. The hook is guarded by checks for the supported game image and the expected `WavePlayer` vtable/code signatures. This is a build-specific integration, not a guarantee of compatibility with other game builds or PengVIn versions.

## Features

### Voice playback

- PengVIn Native Mod ABI 1.5 entry point (`pengvin_mod_entry`) and staged `WavePlayer` vtable slot 27 patch.
- Runtime validation of the game image and `WavePlayer` function signatures before installing the hook.
- Original voice index/PAK lookup and Opus decoding/mixing path, adapted to Linux/POSIX file I/O, memory mapping, allocation, synchronization and worker threads.
- Index lookup paths using an in-RAM index when available, an `mmap`-backed index fallback, and a Bloom filter to reject most misses before binary search.
- Peak limiting for the main dubbed-voice mixer and the TV/Bink voice mixer.
- RAGE voice-slot virtualization protection while dubbed audio is active.

### Cutscene synchronization

- Tracks future cutscene audio blocks exposed by `WavePlayer` preloading and switches when playback reaches the corresponding position, rather than switching as soon as a future block is observed.
- Supports cutscene segment/absolute-timeline transitions and follows indexed continuation links when a later block was not observed in advance.
- Tracks virtualized `WavePlayer` slots and can hand off an existing decoder slot when RAGE changes the `WavePlayer`, avoiding unnecessary decoder restarts.
- Recovers preloaded blocks that were first observed before their voice-index entry became available, and prioritizes active/multichannel audio when the voice-slot pool is under pressure.
- Fast-seeks the Opus decoder across large playback gaps with a short pre-roll.

### Mixer settings and TV/Bink audio

- Russian dubbing and original English voice volume controls are available both through PengVIn's Config API and in the game's Audio settings menu.
- PengVIn owns persistence for the two registered volume settings; in-game slider changes are written back to the Config API and applied live.
- The TV/Bink hook loads `tv_patch_NNN.pak` archives, validates the expected game signatures, stages the native hook through PengVIn, and decodes/mixes matching TV voice audio.

### Performance diagnostics

Performance diagnostics are enabled by the current CMake configuration (`MGV_PERF_DIAG=1`). A detached sampler writes `[PERF 5s]` log groups at five-second intervals. On Linux these include process and selected-thread CPU time, working-set estimate, page-fault deltas, mixer callback timing and tick gaps, decoder activity and I/O, TV/Bink activity, and Audio-menu slider overhead.

## Requirements

- PengVIn Native Mod ABI 1.5 host.
- The game image matching the build-specific identity/signature checks in `src/native_main.cpp` and `src/mixer.cpp`.
- CMake 3.20 or newer.
- GCC or Clang with x86-64 Microsoft ABI (`ms_abi`) support.
- pthreads and Opus development headers/library discoverable through `pkg-config` (`opus`).

On Arch Linux / CachyOS:

```sh
sudo pacman -S --needed base-devel cmake pkgconf opus
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The shared library is produced at `build/libmgv_voice.so`.

## Installation and voice assets

1. Build the project and place `libmgv_voice.so` together with `mod.toml` in its own PengVIn mod directory.
2. Keep the voice data in the game's `mgv_voice` directory. The Linux port reads the root `game` path from `~/.config/PengVIn/config.toml` and resolves the data directory as `<game>/mgv_voice`; it does **not** load the voice archives from `host->mod_dir`.
3. Make sure `voices.idx` and `voices.pak` are present in that directory. Supplementary voice archives are loaded when present: `voices_patch.pak` and `voices_patch_NNN.pak`.
4. TV/Bink voice archives, when used, are named `tv_patch_NNN.pak` and are read from the same `mgv_voice` directory.

The main voice data path is rejected if `voices.idx` is missing or unreadable. Check the PengVIn log for the `voice_dir:` messages if the assets are not found.

## Scope and known limitations

- The Windows proxy DLL (`winmm.dll`), Windows/ASI bootstrap path, and loading-screen hook are not part of this native Linux build.
- The VFS/loading patch is intentionally excluded. `src/vfs_patch.cpp` is not included in the Linux CMake target and is not required for the voice mixer path.
- The decoder and diagnostics workers are process-lifetime threads. The current shutdown callback logs the shutdown request; it does not stop and join those workers. This follows the current port's lifetime model and should be revisited before supporting host-side unload/reload of the mod within a running game process.
- The hook is signature- and game-image-specific. A game update that changes the guarded image identity or relevant code/vtable layout will cause validation to fail or require a reviewed update to the offsets/signatures.

## Troubleshooting

- **No voice data found:** verify that `game` in `~/.config/PengVIn/config.toml` points to the game directory and that `<game>/mgv_voice/voices.idx` and `voices.pak` exist and are readable.
- **Hook not installed:** inspect the PengVIn log for the unsupported image, signature mismatch, or staged-patch failure messages. Do not bypass the image/signature checks for an unknown game build.
- **TV/Bink voices missing:** verify the `tv_patch_NNN.pak` files and look for `tv_hook:` messages in the log.
- **Performance investigation:** collect the `[PERF 5s]`, `[PERF vt27]`, `[PERF dec+tv]`, and `[PERF sliders]` log lines around the affected gameplay interval.
