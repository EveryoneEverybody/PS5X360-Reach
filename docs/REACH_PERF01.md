# PS5-REACH-PERF-01 — Cache persistence and performance telemetry

Status: host tests, real guest cache reuse, native compile/link and independent PS5 deployment PASS. Physical perf01 execution and Firefight acceleration NOT TESTED. Parent b3b9b6d0f20f5416f471c4a6d4103b20c9e835c9; Canary b083312b8b18e07e6e410b82104191f126722794. No new upstream commits or guest binary patches.

## Physical 01B evidence

Original retail Firefight session exhibited intermittent stalls with 30 FPS normal output. Readback off; asynchronous stand-in shader draws present. After SIGPIPE crash, the console's four nonempty utility map-cache files total 1,454,940,160 bytes. Shareable shader file 4D53085B.xsh 65,536 bytes, fbo.vk.xpso 0 bytes, no local binary pipeline cache observed. This is a post-crash snapshot, not proof of what caused loading or stuttering. No cache or save deletion.

## Source changes

- ShaderStorageWriter (shader_storage.h): explicit seek to start before reading append-mode streams; check seek/truncate and initial header flush, fail on I/O errors instead of pretending cache preparation succeeded. Writer thread batches dirty flushes around a 250 ms interval even when idle, preserves existing record formats and hashes, drains pending records on orderly shutdown. Not a hard real-time guarantee or fsync/cross-file transaction. Platform-specific append stream initial position not verified on PS5 itself.
- VulkanCommandProcessor successful guest output refresh: record monotonic frame intervals into bounded 4096-entry SPSC queue. No per-frame logging/heap allocation. Frontend computes exact nearest-rank percentiles for retained samples, counts dropped samples and >50/100/250 ms gaps; no physical flip timing. A gap that never recovers won't yield a completed interval; existing watchdog remains.
- HostPathFile::ReadSync/WriteSync: measure actual .map host reads and utility cache reads/writes. Inclusive wall time can overlap among threads; per-counter exchanges can straddle report boundaries. Does not cover ISO reads, mapped memory, or all guest file operations.
- PS5 frontend logs every five one-second observations. Host runner emits end-of-run report and --check-reach-perf. Wrapper CMake enables instrumentation on Vulkan/VFS targets; underlying core still builds without wrapper trace definition.

## Qualification

38/38 host incremental build, native 56/56. Actual production ShaderStorageWriter test persisted initial headers, flushed idle queued data, drained and reopened all 4096 records with a real Shader microcode fixture, recovered a torn trailing record and appended another. Exact frame percentile/overflow test and actual VFS source/cache read/write accounting passed. No claim this synthetic fixture validates guest shader translation.

Actual original February 19 XEX hash 5D54197AF73031D8 with verified matching local assets; separate 25 s Linux llvmpipe runs, same scratch root. Cold: 771 output refreshes, 770 intervals, 0 dropped, p50 18.186 ms, p95 35.412 ms, p99 70.399 ms, worst 160.686 ms. Warm: 778 refreshes, 777 intervals, 0 dropped, p50 17.925 ms, p95 35.672 ms, p99 72.330 ms, worst 141.841 ms. Both 601 source map reads, 44,331,008 bytes, no errors, worst cold 3.171 ms/warm 5.950 ms. Cold persisted 812 B XSH / 342 B XPSO; warm loaded 7 shaders and 5 descriptions. Host concurrency, software Vulkan and startup sequence make this a persistence/telemetry witness only, not a speed benchmark or campaign/Firefight qualification. No statistically established performance gain.

Native verifier: 11 mapped sections, five congruent/disjoint load segments, relocation targets mapped. eboot.bin SHA256 0a1091a84d925b2cd06007e1b4332d5043263045a0e2725b84d02731ef3b8b18; eboot.elf aa1a1da5aeb05849ef7cc0fdc49f94065ff4935a2ddfcf82161c70017f6e4d79. Candidate 1.0.2-reach.perf01 deployed to PPSA50012 only when closed. Previous/staged/installed/rollback mapped bytes verified; original PPSA50011 binary and param.json unchanged. Rollback eboot.bin.02a1-backup; earlier 01B backup retained. SIGPIPE fix remains present. No settings, game content, save or cache modifications. Original hardware runtime still pending.

## Next physical test

Start PS5X360-Reach, load same Firefight mission twice, report map name and time-to-player-control; compare REACH-PERF output windows between loads and gameplay. Preserve current cache. Do not change global render settings or clear caches. Collect read-only FTP session logs rather than probing diagnostic socket. If slow intervals overlap utility writes or pipeline activity, isolate by controlled A/B test; do not assume scheduler EINVAL is the cause. Vulkan binary cache persistence on abrupt exit, actual display timing and full mapped I/O accounting remain separate gaps.

Private evidence: N:\HaloRE\Outputs\PS5-REACH-02A\firefight-live (perf01-build.log, perf01-native.log, perf01-witness.log, perf01-deployment.json). Reuse existing build/reach-host and build/canary-ps5; native candidate build/canary-game-reach-perf01.
