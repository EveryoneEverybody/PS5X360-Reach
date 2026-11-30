// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <vector>

namespace xbox360ps5::perf {
inline uint64_t NowUs() {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count());
}

// One Vulkan command-thread producer and one frontend consumer. Never wait
// for the frontend, allocate, sort or write logs on the frame-producing path.
struct FrameSummary {
  uint64_t count=0, dropped=0, p50=0, p95=0, p99=0, worst=0;
  uint64_t over50=0, over100=0, over250=0;
};
class FrameIntervals {
 public:
  static constexpr size_t kCapacity=4096;
  void Record(uint64_t now) {
    if (!last_ || now <= last_) { last_=now; return; }
    const auto interval=now-last_; last_=now;
    const auto w=write_.load(std::memory_order_relaxed);
    if (w-read_.load(std::memory_order_acquire) >= kCapacity) {
      dropped_.fetch_add(1,std::memory_order_relaxed);
      return;
    }
    intervals_[w%kCapacity]=interval;
    write_.store(w+1,std::memory_order_release);
  }
  FrameSummary Take() {
    const auto r=read_.load(std::memory_order_relaxed);
    const auto w=write_.load(std::memory_order_acquire);
    std::vector<uint64_t> values;
    values.reserve(static_cast<size_t>(w-r));
    for(auto n=r;n<w;++n) values.push_back(intervals_[n%kCapacity]);
    read_.store(w,std::memory_order_release);
    FrameSummary result;
    result.dropped=dropped_.exchange(0,std::memory_order_relaxed);
    result.count=values.size();
    if (values.empty()) return result;
    std::sort(values.begin(),values.end());
    auto percentile=[&](size_t percent) { return values[(values.size()*percent+99)/100-1]; };
    result.p50=percentile(50); result.p95=percentile(95); result.p99=percentile(99);
    result.worst=values.back();
    for(auto us:values) {
      result.over50+=us>50000; result.over100+=us>100000; result.over250+=us>250000;
    }
    return result;
  }
 private:
  uint64_t last_=0; // producer only
  std::array<uint64_t,kCapacity> intervals_{};
  alignas(64) std::atomic<uint64_t> write_{0};
  alignas(64) std::atomic<uint64_t> read_{0};
  std::atomic<uint64_t> dropped_{0};
};
inline FrameIntervals frames;

enum class IoKind : unsigned { source_read, cache_read, cache_write, count };
inline constexpr const char* kIoNames[]={"source-map-read","utility-cache-read","utility-cache-write"};
struct IoSummary { uint64_t calls=0, bytes=0, elapsed_us=0, worst_us=0, over20=0, errors=0; };
class IoCounter {
 public:
  void Add(uint64_t bytes,uint64_t us,bool ok) {
    calls_.fetch_add(1,std::memory_order_relaxed);
    bytes_.fetch_add(bytes,std::memory_order_relaxed);
    elapsed_.fetch_add(us,std::memory_order_relaxed);
    if(us>20000) slow_.fetch_add(1,std::memory_order_relaxed);
    if(!ok) errors_.fetch_add(1,std::memory_order_relaxed);
    auto old=worst_.load(std::memory_order_relaxed);
    while(old<us && !worst_.compare_exchange_weak(old,us,std::memory_order_relaxed)) {}
  }
  IoSummary Take() {
    // I/O can be performed by several guest threads. Aggregate counters may
    // straddle a reporting boundary; elapsed wall times overlap.
    return {calls_.exchange(0),bytes_.exchange(0),elapsed_.exchange(0),
            worst_.exchange(0),slow_.exchange(0),errors_.exchange(0)};
  }
 private:
  std::atomic<uint64_t> calls_{0},bytes_{0},elapsed_{0},worst_{0},slow_{0},errors_{0};
};
inline std::array<IoCounter,static_cast<unsigned>(IoKind::count)> io;
enum class WorkKind : unsigned { pipeline_create, placeholder_create, pipeline_wait, query_wait, draw_pipeline_wait, pipeline_queue_wait, demand_queue_promote, count };
inline constexpr const char* kWorkNames[]={"real-pipeline-create","placeholder-pipeline-create","pipeline-completion-wait","query-completion-wait","draw-pipeline-wait","pipeline-queue-wait","demand-queue-promote"};
inline std::array<IoCounter,static_cast<unsigned>(WorkKind::count)> work;
class WorkScope {
 public:
  explicit WorkScope(WorkKind kind):kind_(kind),start_(NowUs()) {}
  ~WorkScope(){work[static_cast<unsigned>(kind_)].Add(0,NowUs()-start_,true);}
  WorkScope(const WorkScope&)=delete;
  WorkScope& operator=(const WorkScope&)=delete;
 private:
  WorkKind kind_; uint64_t start_;
};
inline bool IsMap(std::string_view name) {
  if(name.size()<4) return false;
  const auto s=name.substr(name.size()-4);
  return s[0]=='.' && (s[1]=='m'||s[1]=='M') &&
      (s[2]=='a'||s[2]=='A') && (s[3]=='p'||s[3]=='P');
}
inline bool IsCache(std::string_view mount) {
  return mount=="\\CACHE" || mount=="\\CACHE0" || mount=="\\CACHE1";
}
}
