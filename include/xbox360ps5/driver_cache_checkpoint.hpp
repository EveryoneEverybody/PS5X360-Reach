// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/cache_io.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

namespace xbox360ps5 {
// Bound allocations on the console; a rejected or incomplete snapshot
// leaves the previous file untouched. Vulkan version-one header is 32 bytes.
inline constexpr size_t kDriverCheckpointLimit = 64u * 1024u * 1024u;
struct DriverCacheIdentity {
  uint32_t vendor=0, device=0;
  std::array<uint8_t,16> uuid{};
  bool Matches(std::span<const uint8_t> bytes) const {
    if (bytes.size()<32 || bytes.size()>kDriverCheckpointLimit) return false;
    uint32_t header[4];
    std::memcpy(header,bytes.data(),sizeof(header));
    return header[0]>=32 && header[0]<=bytes.size() && header[1]==1 &&
           header[2]==vendor && header[3]==device &&
           !std::memcmp(bytes.data()+16,uuid.data(),uuid.size());
  }
};
inline std::vector<uint8_t> ReadDriverCache(const std::filesystem::path& path,
                                             const DriverCacheIdentity& identity) {
  std::error_code ec;
  const auto size=std::filesystem::file_size(path,ec);
  if(ec || size<32 || size>kDriverCheckpointLimit) return {};
  try {
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    FILE* f=std::fopen(path.c_str(),"rb");
    if(!f) return {};
    const bool complete=std::fread(bytes.data(),1,bytes.size(),f)==bytes.size() &&
                        std::fgetc(f)==EOF && !std::ferror(f);
    std::fclose(f);
    if(complete && identity.Matches(bytes)) return bytes;
  } catch (...) {}
  return {};
}

// Lifetime: Start/RequestIfDue/Stop are owner-thread operations. MarkDirty
// is called by any creation thread. Stop joins the worker before the Vulkan
// handle can be replaced/destroyed. The callback uses a cache with flags=0
// (driver-internal synchronization). It may contend inside the driver; no
// frontend/render-thread wait is introduced by RequestIfDue.
class DriverCacheCheckpoint {
 public:
  using Clock=std::chrono::steady_clock;
  using Capture=std::function<bool(std::vector<uint8_t>&)>;
  using Report=std::function<void(bool,size_t,uint64_t)>;
  struct Timing {
    std::chrono::milliseconds first{10000}, repeat{30000}, quiet{1000};
    // A driver can serialize under a global cache lock, and the filesystem
    // can stall unrelated writers. On a console keep snapshots out of play.
    bool periodic=true;
  };
  ~DriverCacheCheckpoint() { Stop(false); }
  bool Start(std::filesystem::path path, DriverCacheIdentity identity,
             Capture capture, Report report, Timing timing) {
    Stop(false);
    path_=std::move(path); identity_=identity; capture_=std::move(capture);
    report_=std::move(report); timing_=timing;
    dirty_=saved_=0; last_dirty_=0;
    next_=Clock::now()+timing_.first;
    stopping_=pending_=false;
    // Retain capture and report for orderly teardown, with no worker and
    // hence no possible automatic capture while the title is rendering.
    if(!timing_.periodic)return true;
    try { worker_=std::thread([this]{Run();}); }
    catch (...) { capture_={}; report_={}; return false; }
    return true;
  }
  void MarkDirty() {
    last_dirty_.store(Now(),std::memory_order_relaxed);
    dirty_.fetch_add(1,std::memory_order_release);
  }
  bool Due() const {
    return worker_.joinable() && dirty_.load(std::memory_order_acquire)!=saved_.load(std::memory_order_acquire) &&
           Clock::now()>=next_ && Quiet();
  }
  bool RequestIfDue() {
    if(!Due()) return false;
    std::unique_lock lock(mutex_,std::try_to_lock);
    if(!lock || stopping_ || pending_) return false;
    pending_=true;
    next_=Clock::now()+timing_.repeat;
    wake_.notify_one();
    return true;
  }
  void Stop(bool save) {
    if(worker_.joinable()) {
      {std::lock_guard lock(mutex_);stopping_=true;}
      wake_.notify_one();
      worker_.join();
    }
    if(save && capture_) Save();
    capture_={}; report_={};
  }
  uint64_t SavedGeneration() const { return saved_.load(std::memory_order_acquire); }
 private:
  static int64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
  }
  bool Quiet() const {return Now()-last_dirty_.load(std::memory_order_relaxed)>=timing_.quiet.count();}
  void Run() {
    for(;;) {
      {
        std::unique_lock lock(mutex_);
        wake_.wait(lock,[&]{return stopping_||pending_;});
        if(stopping_) return;
        pending_=false;
      }
      if(Quiet()) Save();
    }
  }
  void Save() {
    const auto generation=dirty_.load(std::memory_order_acquire);
    if(generation==saved_.load(std::memory_order_acquire)) return;
    const auto start=Clock::now();
    std::vector<uint8_t> bytes;
    bool ok=false;
    try {
      ok=capture_(bytes) && identity_.Matches(bytes) &&
         WriteCacheAtomically(path_,bytes.data(),bytes.size());
    } catch (...) {}
    if(ok) saved_.store(generation,std::memory_order_release);
    if(report_) report_(ok,bytes.size(),static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count()));
  }
  std::filesystem::path path_;
  DriverCacheIdentity identity_;
  Capture capture_;
  Report report_;
  Timing timing_;
  Clock::time_point next_{};
  std::atomic<uint64_t> dirty_{0},saved_{0};
  std::atomic<int64_t> last_dirty_{0};
  std::mutex mutex_;
  std::condition_variable wake_;
  std::thread worker_;
  bool stopping_=false,pending_=false;
};
}
