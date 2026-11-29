# PS5-REACH-PERF-03 — Draw-specific pipeline completion

Status: focused completion regression, host build, actual February and retail startup witnesses, native compile/link PASS. Physical PS5 performance remains unqualified. Parent b48ee1e9e97e595c5599fbea9f9f15fecd6217c6, pinned Canary b083312b8b18e07e6e410b82104191f126722794. No new upstream commits imported.

## Root cause and scope

VulkanCommandProcessor::IssueDraw called VulkanPipelineCache::EndSubmission when the required handle was null. That method waits until all queued and busy compilation workers finish outside startup loading. A readback-sensitive draw with a placeholder also called AwaitPipelineCompletion, again waiting on the entire queue. Startup loading could return prematurely for an unavailable prewarm handle. CreationThread cleared is_placeholder after failed real-pipeline creation despite retaining the placeholder handle. startup_loading_ was also written by worker callbacks and read by the command processor without atomic synchronization.

## Implementation

- New core pipeline_completion.h: shared mutex/CV with per-pipeline atomic idle/pending/ready/failed/cancelled state. Both asynchronous placeholder replacement and prewarm enqueue publish pending before making work visible. Worker completion publishes explicit outcome after handle publication; shutdown cancels queued work. Wait predicates depend on the required pipeline, not an empty global queue. No per-pipeline mutex allocation.
- VulkanPipelineCache::AwaitDrawPipeline waits only for required real completion and verifies a nonnull, non-placeholder handle. EndSubmission(false) maintains cache flushes and retires deferred resources only at an already idle worker boundary. Existing full synchronization for query resolution and cache replacement retained.
- IssueDraw uses scoped completion on missing handles and readback-sensitive placeholder draws. Failed real replacements retain their actual placeholder classification; readback-sensitive draw returns failure rather than silently using a placeholder. Non-readback policy unchanged. startup_loading_ is atomic.
- New draw-pipeline-wait timing category, separate from remaining queue-wide waits. No scheduler, worker count, readback setting, render quality, simulation timing, or game content changes.
- Existing queue priority ordering is unchanged; a needed job can still be queued behind another. No claim that all dependency-aware synchronization or placeholder lifetime races are solved.

## Qualification

Production completion primitive regression: unrelated completion cannot release the required waiter; required completion releases it while unrelated work remains pending; failure/cancellation and early publication preserved; 200 publish/wait races passed. Prior real ShaderStorageWriter 4096-record regression, frame interval/overflow and VFS accounting pass. Linux incremental build 13/13, runner SHA256 f5312d6d57da3fbe0321f3687d600fd3aa95c3189d8a82b93dcb25541ab824b0. Native incremental 31/31; 11 sections, 5 load segments, relocation coverage verified.

Original February XEX 5D54197AF73031D8, bounded 35 s Linux llvmpipe run, reused existing warm host cache: 780 refreshes and swaps, 779 intervals, zero drops. p50 17.601 ms, p95 36.168 ms, p99 70.615 ms, worst 4407.825 ms. Ten draw-specific waits total 201.702 ms, worst 111.759 ms; 40 real creates total 938.692 ms, ten placeholder creates 21.695 ms. Eighteen logged full readback guest-view matches, no logged mismatch (not an independent pixel oracle). 604 source map reads, 44,429,312 bytes, no errors. Native compilation overlapped this run; 4.4 s gap unexplained. Not a controlled A/B benchmark or gameplay qualification.

Original retail ISO, bounded 20 s host startup: setup and launch returned zero; 85 refreshes/swaps; nine real creates, worst 2545.043 ms; seven placeholder creates. p50 266.226 ms, p95 283.728 ms, p99/worst 315.594 ms. Default readback off. Twelve utility-cache reads, 81,920 bytes, zero errors. Host software GPU is not PS5 performance. Neither witness establishes Firefight speedup.

Native candidate 1.0.2-reach.perf03, eboot.bin SHA256 ace4a2b0ad113e53aec408a92caa671526ecef0eb9fe7ff0f2e91fb1169504cc, eboot.elf d6063fa04aa045ba2a8a83f6231c7d1502eae340a61ba8567e580620483ddf55. Physical preflight found no new session after 01B; no perf01/02 hardware trace exists. Deployment uses closed-title check, staged verification, prior executable backup and original-title digest comparison. See local perf03-deployment.json for actual outcome. Preserve game data, caches, saves, and settings. No original proprietary binaries or raw logs committed.

Evidence: N:\HaloRE\Outputs\PS5-REACH-02A\firefight-live\perf03. Build root /work/PS5X360-Reach/build/canary-game-reach-perf03. Next hardware gate: launch same Firefight map twice, compare required-pipeline wait, remaining full/query waits, checkpoint duration and .map I/O; use read-only FTP logs. Scheduler EINVAL, guest heap fragmentation and actual RADV cache payload still open.
