// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/perf_trace.hpp"
#include "xbox360ps5/kernel_io_trace.hpp"
#include "xenia/base/logging.h"

namespace xbox360ps5::perf {
inline void Discard() {
  frames.Take();
  for(auto& counter:io) counter.Take();
  for(auto& counter:work) counter.Take();
  for(auto& counter:kernel_io) counter.Take();
}
inline void Report() {
  const auto f=frames.Take();
  // Successful guest output refresh intervals, not GPU timings or TV flips.
  if(f.count || f.dropped) {
    XELOGW("REACH-PERF frame-intervals: {} samples, {} dropped; p50 {:.3f} ms p95 {:.3f} ms p99 {:.3f} ms worst {:.3f} ms; >50 ms {} >100 ms {} >250 ms {}",
      f.count,f.dropped,double(f.p50)/1000,double(f.p95)/1000,
      double(f.p99)/1000,double(f.worst)/1000,f.over50,f.over100,f.over250);
  }
  for(size_t i=0;i<io.size();++i) {
    const auto r=io[i].Take();
    if(!r.calls && !r.bytes && !r.elapsed_us && !r.errors) continue;
    XELOGW("REACH-PERF {}: {} calls {} bytes, inclusive {:.3f} ms, worst {:.3f} ms, >20 ms {}, errors {}",
      kIoNames[i],r.calls,r.bytes,double(r.elapsed_us)/1000,
      double(r.worst_us)/1000,r.over20,r.errors);
  }
  for(size_t i=0;i<kernel_io.size();++i) {
    const auto r=kernel_io[i].Take();
    if(!r.calls && !r.bytes && !r.elapsed_us && !r.errors) continue;
    XELOGW("REACH-PERF {}: {} calls {} bytes, inclusive {:.3f} ms, worst {:.3f} ms, >20 ms {}, errors {}",
      kKernelIoNames[i],r.calls,r.bytes,double(r.elapsed_us)/1000,
      double(r.worst_us)/1000,r.over20,r.errors);
  }
  for(size_t i=0;i<work.size();++i) {
    const auto r=work[i].Take();
    if(!r.calls && !r.elapsed_us && !r.errors) continue;
    XELOGW("REACH-PERF {}: {} calls, inclusive {:.3f} ms, worst {:.3f} ms, >20 ms {}, errors {}",
      kWorkNames[i],r.calls,double(r.elapsed_us)/1000,
      double(r.worst_us)/1000,r.over20,r.errors);
  }
}
}
