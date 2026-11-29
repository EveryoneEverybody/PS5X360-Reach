# PS5-REACH-PERF-04 — Inclusive guest heap ranges and allocation-failure attribution

Status: production allocator negative/positive tests, Linux compile, actual retail and February startup witnesses PASS; native build/deployment evidence recorded separately below. Parent 4188572f2f9e3ac78d5a6e9028d8109d1e0f591e; pinned Canary b083312b8b18e07e6e410b82104191f126722794. No upstream commit imports.

## Source defect

BaseHeap::AllocRange converted inclusive byte bounds to an exclusive page ceiling but clamped the result to page_table_.size()-1, losing the final page. Top-down additionally aligned the ceiling down before subtracting page_count, discarding valid placements. The unchanged PERF03 allocator failed the actual reserve-only full-heap fixture (exit 1, logged page count too big). Existing heap tests explicitly expected the inaccessible top page.

## Correction

BaseHeap::AllocRange now intersects the inclusive request and heap byte range in 64-bit arithmetic; converts to full-page exclusive bounds (including 0x100000000); rejects zero-sized, reversed and disjoint requests; aligns the candidate base after accounting for requested size; searches the existing coalesced free-block tracker in the requested direction. No guest capacity increase, fabricated allocation, compaction or page-protection changes. Failure-only diagnostic reports request window, size, alignment, free bytes within window and largest aligned free run under the heap lock. The host-side protection/commit path and alias translation are unchanged. Existing top-down test expectations corrected to include the final page; the whole upstream Catch suite was not run. A comment in memory.h required a wider recompilation; future narrowly scoped changes should avoid needless header churn.

## Real source regression and runtime evidence

New --check-heap-ranges in canary_runner.cpp calls heap_range_check.hpp against the actual VirtualHeap/PhysicalHeap implementation, reserve-only to avoid needing a mapped host region. Negative before patch: exact full-heap request rejected. Positive after patch: full heap and release, last page, top-down non-multiple size/alignment, incomplete-page ceiling, reversed and outside range, zero size, 32-bit max address, final 64 KiB physical alias and parent/alias accounting; 2048/2048 randomized bitmap oracle cases check admission, exact selected address, accounting and release. Prior PERF01 storage/frame/VFS regressions also PASS. Linux incremental 200/200; runner SHA256 a60345e6555e640c290183beab2152c476f28bf067b756ea55bc28bc374c58fc.

Physical 01B log: seven near-capacity allocation failures at startup (lines 16,19,22,25,28,31,34). Parent free 126122/131072 4 KiB pages = 516,595,712 bytes (492.6640625 MiB). Same seven reproduced in actual retail ISO startup on corrected Linux runner; largest aligned run equals window free in all seven. Requests / eligible contiguous bytes / shortfall bytes:

- 516030464 / 515899392 / 131072
- 515964928 / 515899392 / 65536
- 520093696 / 516595712 / 3497984
- 517996544 / 516595712 / 1400832
- 516947968 / 516595712 / 352256
- 516685824 / 516595712 / 90112
- 516620288 / 516595712 / 24576

All requests are genuinely too large for their respective eligible windows, even though the first two are smaller than total free capacity. No fragmentation at this reproduced host boundary. The defect is real but is not the cause of these seven failures. No claim that every physical allocation problem or Firefight loading stall is resolved.

Actual retail XEX 17887E84979FCCC7 (20s, Linux llvmpipe): setup/launch 0, 52 refreshed/submitted swaps, 51 intervals, zero drops; p50 349.834 ms, p95 383.901 ms, p99/worst 723.169 ms; 12 utility cache reads, 81920 bytes, zero errors. Nine real pipeline creations, worst 2232.437 ms; one draw-specific wait 1776.304 ms. February original XEX 5D54197AF73031D8 (25s, matching assets, warm cache): setup/launch 0, 785 refreshes/swaps, 784 intervals, zero drops; p50 17.998 ms, p95 35.885 ms, p99 66.818 ms, worst 809.242 ms; 601 map reads, 44331008 bytes, zero errors. Native compilation overlapped these runs; startup functionality only, not controlled throughput comparisons or campaign qualification.

## Scheduler investigation

20 physical PS5 SCHED_FIFO EINVAL warnings in the old 01B log; 19 occurred early (lines 36-130), one at 544. First performance summary at line 127. The seven allocation failures were before that. Neither is shown to cause periodic gameplay stalls. PosixCondition<Thread>::set_priority passes host 1..32-style values to pthread_setschedparam(SCHED_FIFO), then uses Linux-style setpriority(PRIO_PROCESS, tid_, nice) on failure. PS5 port already calls native scePthreadGetprio/Setprio for its optional thread placement sampler. Existing source records inherited priority 700 and native range 256..767 (lower value higher priority) on firmware 13.60, not independently confirmed on this console. Avoid assuming host/guest priorities are interchangeable, avoid pinning spinning guest threads, and validate native scheduler contract separately with real per-thread return/readback evidence. Worker counts and scheduler behavior intentionally unchanged in this allocator tranche.

Next: native/physical qualification; same Firefight map twice, correlate actual frame gaps with shader, query and I/O waits. Separate PS5-native scheduler mapping and guest physical alias reservation/pin-size audit (AllocFixed currently rounds size to alignment; not addressed here). No new hardware session after 01B at preflight.

## Native qualification and deployment

Native incremental build 216/216, ELF verifier 11 mapped sections, five congruent/disjoint loadable segments and all relocation targets mapped. Version 1.0.2-reach.perf04; eboot.bin 32,954,501 bytes SHA256 372502d9658e4fd1ce9b59385595750e0dde86386dfaf99c10511ac3be81269d; eboot.elf SHA256 4f84edb2a5dd4f97f5a128e6057471648de78e18012d3db0b7cc27f6bff00c52. Closed PPSA50012 replacement: prior/staged/installed/backup mapped and dynamic segments verified. Original PPSA50011 binary and metadata unchanged; rollback eboot.bin.perf03-backup. No saves, caches, settings or game content modified. No physical runtime of PERF04 yet. Private evidence: N:\HaloRE\Outputs\PS5-REACH-02A\firefight-live\perf04; native build /work/PS5X360-Reach/build/canary-game-reach-perf04. No proprietary content or raw console logs tracked.
