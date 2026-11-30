// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace xbox360ps5::memexport_diag {
// Report the first occurrence per format, then count subsequent occurrences.
// The draw thread does not format or write the repeated warning.
class FormatCounter {
 public:
  bool Record(unsigned format) {
    if(format>=counts_.size())return true;
    counts_[format].fetch_add(1,std::memory_order_relaxed);
    const uint64_t mask=uint64_t(1)<<format;
    return !(seen_.fetch_or(mask,std::memory_order_relaxed)&mask);
  }
  uint64_t Take(unsigned format) {
    return format<counts_.size()?counts_[format].exchange(0,std::memory_order_relaxed):0;
  }
 private:
  std::atomic<uint64_t> seen_{0};
  std::array<std::atomic<uint64_t>,64> counts_{};
};
inline FormatCounter formats;
}
