# Native port status

Current pass includes the ABI entry point, title/version guard, vtable-slot patch staging, POSIX mixer support shims, and the original mixer/Opus path. The Windows proxy and loading-screen hook are excluded. The mixer controls are now registered through the PengVIn Config API, and the two Audio-menu sliders are ported for the current Xbox game image; runtime validation is still required.

The local build environment used for this porting pass did not have the Opus development package installed, so a real link/build against libopus could not be completed here. C++ syntax was checked against temporary declarations for the Opus API; this is not a substitute for a real compile/link or in-game validation.

Before runtime testing, verify the `stage_patch` behavior for a vtable data slot in the exact PengVIn nightly, verify the Audio-menu slider injection and live gain updates in-game, confirm that Config API values persist across restarts, and verify that the mod directory is the correct location for `voices.idx` and the PAK files. Worker teardown is not implemented yet; the decoder worker is process-lifetime, matching the original module's behavior.
