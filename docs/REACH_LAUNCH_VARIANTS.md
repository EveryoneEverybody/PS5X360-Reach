# PS5-REACH-03A — Shared-content XEX selection

The library now uses one shared selection routine for discovery and its change watcher. Normal extracted games still expose default.xex (or their sole XEX); ISO and GOD/STFS handling is unchanged. An optional plain-text file named `ps5x360-executables.txt` beside the game executables explicitly selects alternate entry points without duplicating map and audio data.

For example, in a complete development-build content folder:

```text
# Select only executable entry points, not imported modules.
halo3_cache_debug.xex
halo3_cache_play.xex
halo3_cache_test.xex
```

Names must match actual filenames exactly. Blank lines, comments, surrounding spaces and CRLF are accepted. Duplicate, missing, directory and path-traversal entries are ignored. If no listed file is valid, legacy selection applies. The shelf retains executable filename labels after caching the game's internal name; each entry retains its own path and existing per-path launch metadata. The watcher mixes selected executable paths and sizes.

Host regression: `tools/check-launch-executables.cpp`, compiled with MSVC C++20 /W4 /WX, debug and optimized, 10/10 checks in each configuration. Example Linux command:

```bash
clang++ -std=c++20 -Wall -Wextra -Werror -Iinclude tools/check-launch-executables.cpp -o /tmp/check-launch-executables
/tmp/check-launch-executables
```

This is a launcher selection change, not a qualified PS5 build or a development-kernel implementation. Title-ID settings are still shared, and XBDM imports still need startup configuration and runtime validation. Do not list executables from incompatible builds in one content directory. No game binaries, maps, or machine-local archive locations are included in this change.
