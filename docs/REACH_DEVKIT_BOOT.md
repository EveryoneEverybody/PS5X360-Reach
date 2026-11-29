# PS5-REACH-07A — Development profile before kernel initialization

Pinned Canary: b083312b8b18e07e6e410b82104191f126722794.

In `src/xenia/emulator.cc`, `Emulator::Setup` registers XBDM only when `cvars::console_type >= 0`. The definition in `src/xenia/kernel/xbdm/xbdm_misc.cc` assigns -1 to retail, 0 to development kit and 1 to test kit. Setting this after Setup cannot retroactively register a kernel module.

The native launcher now reads the clear, bounded XEX2 header and requires both the Reach title ID (4D53085B) and an actual nonempty xbdm.xex import-library record. It requests console_type=0 before Setup for such a direct launch. Ordinary retail executables, other titles, packages/ISOs, and malformed or unsupported headers do not request this profile. For a shelf selection requiring a different profile, the existing launch-once restart is used. For guest title switching, the host path is peeked from the pinned Canary launch_data.bin format before Setup without consuming it; XamModule still owns loader data. If that selection changes after Setup, the launch is rejected and the shelf is reopened rather than fabricating guest launch data or running under the wrong kernel.

This tranche does not enable game-relative writes, override retail global defaults, force-mount DEVKIT, or pretend to implement missing XBDM exports. The pinned DmMapDevkitDrive implementation creates a writable HostPathDevice at relative host path devkit and registers DEVKIT: and e:. Its force_mount_devkit=true branch returns without mapping the device itself. Do not set that flag until an independently verified mapping exists. The current VFS write isolation, larger devkit memory and the complete debug-monitor implementation remain separate tasks.

## Verification

`tools/check-reach-devkit.cpp` builds without emulator dependencies:

```bash
clang++ -std=c++20 -Wall -Wextra -Werror -Iinclude tools/check-reach-devkit.cpp -o /tmp/check-reach-devkit
/tmp/check-reach-devkit
```

It accepts optional pairs of expected profile (`dev` or `retail`) and a local XEX filename. No proprietary test data is included.

MSVC C++20 /W4 /WX: 15/15 debug and 15/15 optimized synthetic tests, including malformed headers, record bounds, unrelated titles, unused XBDM string, and non-consuming loader path peek. The optimized executable classified 11 authorized local original Reach XEX2 executables against the independent Python header audit: 7 require development mode and 4 retain retail mode. Cache Debug has 70 XBDM import records (not necessarily 70 distinct exports).

This is host-side classifier evidence and static integration review. The native PS5 application has not been compiled or executed with this change. XEX decryption, actual kernel registration, guest boot, title switches, debug-monitor behavior and gameplay require additional runtime qualification.
