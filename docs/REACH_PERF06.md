# PS5-REACH-PERF-06 — Demand pipeline scheduling and native priority probe

Parent c0ae37e63214c6f204a058816f8cd7f6c4d8fa81; pinned Canary b083312b8b18e07e6e410b82104191f126722794. Scope: no guest patch or rendering-policy change.

## Demand scheduling

After PERF03 a draw waits for its own pipeline, but that pending pipeline may still be behind prewarm work. Existing priority was calculated from visible render-target writes, not an actual blocked draw. New core DemandPipelineQueue preserves the existing heap/priority comparator and allocation model. Under the existing creation-request lock, AwaitDrawPipeline searches for the specific matching pipeline, sets its priority to UINT8_MAX and promotes it along its ancestor path. If already at the root it needs no change; if a worker has popped it or it is absent, no duplicate is queued. No worker preemption, extra heap allocation, cache eviction or early handle publication. A demanded job may still wait for an active worker or driver lock. The search is linear in queued jobs, measured separately as demand-queue-promote; heap repair is logarithmic. Existing query/full synchronization gates retained. New pipeline-queue-wait measures actual enqueue-to-worker-pickup wall time; overlapping background queue times are not additive gameplay stall time.

## Native priority qualification

The original physical session logged SCHED_FIFO EINVAL and unchecked Linux-style fallback. Native scePthreadGetprio/Setprio are already used in the upstream sampler, but safe scheduling policy on this console is not yet validated. RunNativePriorityProbe is called at boot only for XBOX360PS5_REACH_TEST_TITLE. A disposable pthread records pthread_getschedparam and native inherited priority. If initial read succeeds and priority is in documented 256..763, it attempts initial+4 (lower priority, never above baseline), reads back, attempts restoration even after a failed set/read, then verifies restored value. It joins before logging REACH-PRIORITY lines using Stage to the boot log. Static result storage avoids a stack lifetime issue even if join fails. A rejected/incorrectly read-back/restoration-failed result is explicitly UNQUALIFIED. No guest priority, affinity, main-thread policy, worker count, or default scheduling policy changes. Actual PS5 launch necessary; a PASS only establishes this small roundtrip, not fairness or safe mapping of arbitrary guest boosts.

## Regression

Focused queue test: requested job first, already-first and not-queued outcomes, uniqueness and normal priority ordering, 8192 randomized promotions/drains PASS. Native probe callback tests: success, unsupported inherited range, failed get/set, incorrect readback and failed restoration PASS (host fixtures, not native calls). Existing heap 2048 case and shader 4096-record plus frame/VFS regressions PASS. Host incremental 13/13, runner SHA256 01a4bb57ccbe01bbb28724b79aeef22a4bad550434d5435b4887235c2d627825. Native incremental 31/31, original verifier 11 mapped sections, 5 disjoint/congruent loadable segments, relocation targets mapped. Candidate version 1.0.2-reach.perf06, eboot.bin SHA256 d10512ba2b18fc17e9c0b1605b41d6063b578600d7b9260ae2efaa40482d32fa, ELF SHA256 3c8dd2e40947e94bc93c6d3af2078fd7d941888ced88bc406cd8c5c9e55b3205. PERF05 native binary unchanged.

Preflight: experimental title installed/closed, only the original 01B Firefight log exists. No physical performance evidence yet. Worker sweep and deployment outcomes below.

## Warm-cache worker sweep

Four sequential 20 s original February XEX 5D54197AF73031D8 runs on llvmpipe (24 logical CPUs), no overlapping compilation, each restored from identical private warm-cache and guest write-state seed. The scratch fixture was removed after the sweep; original caches preserved. All setup/launch 0, 60 shader records, 41 pipeline descriptions, 61 translations needed, 40 real pipeline creates, 601 source reads (44,331,008 B), zero reported I/O errors and zero frame samples dropped. Reported worker counts 2,4,6,18(auto). Worker / swaps / p99 / worst frame ms / worst queue ms / inclusive queue ms / inclusive creation ms:

- 2 / 780 / 71.089 / 210.542 / 282.517 / 5736.437 / 584.767
- 4 / 771 / 83.534 / 714.297 / 128.158 / 2019.667 / 548.778
- 6 / 775 / 84.374 / 730.959 / 78.760 / 1280.171 / 626.514
- 18 / 773 / 85.303 / 128.768 / 34.578 / 396.001 / 1000.968

No actual demand promotion logged in this warm-cache workload (all necessary prewarm work completed before a demanded wait). Focused production queue regression establishes promotion behavior, not a measured game speedup. Background queue residence decreases with more workers, while inclusive compilation time and output pacing vary; one sample per configuration, no PS5 timing or statistically established optimum. No default worker count change. Driver cache still header-only llvmpipe. Physical same-map test remains required.

## Deployment and remaining gates

Deployed 1.0.2-reach.perf06 to closed PPSA50012 only; prior/staged/installed/backup ELF headers and mapped/dynamic segments verified. Original PPSA50011 before/after unchanged. Rollback eboot.bin.perf05-backup retained. No game files, saves, settings, caches or affinity policy changed. Native runtime NOT TESTED; no new physical session after 01B at preflight. Next launch: inspect /data/homebrew/PPSA50012/logs/boot.log for REACH-PRIORITY records, then use same Firefight map twice and capture REACH-PERF frame intervals, queue residence, demanded promotions, actual pipeline waits, query waits, storage I/O and driver checkpoint cost. No physical performance claim. Private evidence N:\HaloRE\Outputs\PS5-REACH-02A\firefight-live\perf06; native build /work/PS5X360-Reach/build/canary-game-reach-perf06. No game assets or raw logs tracked.
