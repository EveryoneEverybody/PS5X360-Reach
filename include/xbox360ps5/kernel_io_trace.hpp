// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/perf_trace.hpp"

namespace xbox360ps5::perf {
enum class MapOperation : unsigned { read, scatter, write };
inline constexpr const char* kKernelIoNames[]={
  "kernel-map-read-sync", "kernel-map-read-async",
  "kernel-map-scatter-sync", "kernel-map-scatter-async",
  "kernel-map-write-sync", "kernel-map-write-async"
};
inline std::array<IoCounter,6> kernel_io;

// Measures wall time including the per-handle mutex, transfer and internal
// completion notification. "async" means the guest opened an asynchronous
// handle, not that the emulator performed asynchronous I/O.
class KernelMapIoScope {
 public:
  KernelMapIoScope(MapOperation op, bool synchronous, std::string_view name)
      : index_(static_cast<unsigned>(op)*2+!synchronous),
        active_(IsMap(name)), start_(active_?NowUs():0) {}
  void Finish(uint64_t bytes,bool ok) const {
    if(active_) kernel_io[index_].Add(bytes,NowUs()-start_,ok);
  }
 private:
  unsigned index_;
  bool active_;
  uint64_t start_;
};
}
