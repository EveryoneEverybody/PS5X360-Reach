# PS5-REACH-PERF-05 — Exact physical alias reservation extents

Status: production allocator negative/positive regression and Linux/native compile/link PASS. Guest and console outcomes below. Parent 9384f86d4665ee6a471c67a211d28303a340d47f; pinned Canary b083312b8b18e07e6e410b82104191f126722794. No upstream commits imported.

## Root cause

PhysicalHeap::Alloc/AllocRange round the requested extent to the alias page size, reserve that extent in the parent, then pin the same address via BaseHeap::AllocFixed. AllocFixed previously aligned size to address alignment instead of page size. On the unchanged PERF04 production allocator, a 64 KiB request with 256 KiB address alignment produced parent region 65536 B, alias region 262144 B, parent free 131056 pages and alias free 8188 pages (expected 8191). The focused negative test returned 1. This is a real extent inconsistency; its frequency in Firefight is not established.

## Implementation

BaseHeap::AllocFixed now rounds extent to page count using 64-bit arithmetic, retaining the existing address-alignment assertion. Checks zero size, invalid base and page-count bounds before indexing or mutating the table, including the previously unchecked one-page overrun. PhysicalHeap::AllocRange rejects disjoint/reversed clipped bounds before physical translation. Parent/child translation, host commit/protection, allocation flags, page sizes, physical capacity and guest scheduling unchanged. Existing fixed callers inspected: XEX image mapping, kernel memory, XAM, physical aliases. No change to release callback behavior or commit-on-existing-region semantics. PhysicalHeap's own size/align rounding overflow and fixed-address translation validation are separate follow-ups. Only memory.cc modified in core; avoids another header-wide rebuild.

## Regression and builds

Extended existing --check-heap-ranges in heap_range_check.hpp. After patch same parent/alias report 65536/65536 B; alias free 8191 pages. Adjacent alias allocation succeeds. Also fixed-size page rounding vs larger address alignment, adjacent fixed allocation, release, last page, one-page overrun rejection, zero/overflow size, below/above heap bounds, fixed alias matching extent and disjoint alias ranges, stable accounting. Prior 2048/2048 randomized actual heap comparisons retained; prior real shader-cache 4096 record, frame percentile and VFS I/O tests pass. Reserve-only fixtures do not independently qualify host commit, physical alias release callbacks or GPU coherency. Whole upstream Catch suite not rerun.

Linux incremental build 4/4, SHA256 7f68f945141757970c12b828ffe459da6a262ad6f9fcf5f4f045483e7de20df0. Native incremental 22/22, genuine image verifier 11 mapped sections, five congruent/disjoint load segments, relocation coverage. Native candidate 1.0.2-reach.perf05, eboot.bin 32954501 bytes SHA256 4054e15ec309ab8d775afb130c5ea8b13f11176ae564852151e6c26ad6d620b9, ELF b5989533735add5fc3b024bbe012cf3fc0808384be0cfe9bc4ef4efdf7d0e9e9. Prior PERF04 native executable unchanged.

## CPU priority audit

The current XThread path uses GuestPriorityToHost buckets 1/8/16/24/32 and some creation flags pass raw 1 or 0. PosixCondition::set_priority tries SCHED_FIFO and on failure calls setpriority(PRIO_PROCESS, tid_, nice) without checking return status; priority() similarly converts getpriority using 16-nice, which can misrepresent the actual native thread priority. PS5 already uses scePthreadGetprio/Setprio in the optional sampler, but its priority range and safe fairness behavior on this console have not been independently measured. Do not turn guest boosts into arbitrary real-time priorities or treat a readback failure as success. No scheduler changes in this isolated allocator tranche. Need native per-thread set/readback and restoration evidence on a non-game probe before replacing priority mapping. Existing pipeline worker setting supports auto/2/4/6; no new physical timing evidence to select one.

Preflight: PPSA50012 installed/closed; only old 01B Firefight log (no new physical test). No performance gain asserted. Next physical test same map twice; correlate PERF telemetry; separately qualify native thread priorities. Private evidence N:\HaloRE\Outputs\PS5-REACH-02A\firefight-live\perf05; native candidate /work/PS5X360-Reach/build/canary-game-reach-perf05. No game assets/SDK binaries/raw logs tracked.

## Original guest witnesses and deployment

Actual host llvmpipe startup tests run sequentially after native compile: retail ISO 20 s, setup/launch 0, 72 swaps, 71 intervals, p50 266.369 ms, p95 283.179 ms, p99/worst 505.528 ms; twelve utility-cache reads 81920 bytes no errors. Nine real creates, worst 1496.534 ms, one draw wait 1099.418 ms. February 19 original 25 s, setup/launch 0, 788 swaps, 787 intervals, p50 18.036 ms, p95 35.467 ms, p99 82.876 ms, worst 763.441 ms, 601 source reads 44331008 bytes zero errors. July 24 original debug 12 s, explicit DEVKIT/MU profile, setup/launch 0, 596 swaps, 595 intervals, p50 16.610 ms, p95 17.886 ms, p99 50.000 ms, worst 67.134 ms. All output counters reported zero dropped. These are startup witnesses, not comparable gameplay or performance benchmarks. July debug still uses limited staged companion resources, not full campaign data.

Deployed PERF05 to closed independent title PPSA50012. Prior/staged/installed/backup mapped and dynamic segments verified; original PPSA50011 unchanged; rollback eboot.bin.perf04-backup. No settings, caches, saves or game content altered. Hardware runtime NOT TESTED. No physical Firefight improvement claim. Local deployment receipt perf05-deployment.json. At last N: free check 973635121152 bytes. Reuse existing build roots.
