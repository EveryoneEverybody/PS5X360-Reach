// SPDX-License-Identifier: MIT
#pragma once
#include "xenia/base/filesystem.h"
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace xbox360ps5 {

// Research-only staged read executor. Workers own host handles and byte
// buffers, never guest addresses, VFS entries, or kernel object references.
// Admission and completion publication are the owner's responsibility.
class StagedMapReadQueue {
 public:
  using Handle = xe::filesystem::FileHandle;
  using Id = uint64_t;
  enum class Result { success, io_error, cancelled };
  struct Completion {
    Id id = 0;
    uint64_t offset = 0;
    Result result = Result::io_error;
    std::vector<uint8_t> bytes;
  };
  static constexpr size_t kMaxRequests = 16;
  static constexpr size_t kMaxBytes = 8 * 1024 * 1024;
  static constexpr size_t kMaxRead = 2 * 1024 * 1024;

  // One worker deliberately preserves FIFO transfer order. An independently
  // owned file handle prevents a guest close from closing the in-flight fd.
  StagedMapReadQueue() = default;
  ~StagedMapReadQueue() { Close(true); }
  StagedMapReadQueue(const StagedMapReadQueue&) = delete;
  StagedMapReadQueue& operator=(const StagedMapReadQueue&) = delete;

  bool Start() {
    std::lock_guard lock(mutex_);
    if (started_ || closed_) return false;
    try { worker_ = std::thread([this]{ Run(); }); }
    catch (...) { return false; }
    started_ = true;
    return true;
  }
  std::optional<Id> Submit(std::unique_ptr<Handle> handle, uint64_t offset,
                           size_t bytes) {
    if (!handle || !bytes || bytes > kMaxRead ||
        offset > uint64_t(INT64_MAX) - bytes) return std::nullopt;
    std::lock_guard lock(mutex_);
    if (!started_ || closed_ || jobs_.size() >= kMaxRequests ||
        bytes > kMaxBytes - reserved_ || next_ == 0) return std::nullopt;
    // Publish atomically: allocation failure must not strand reservations.
    try {
      auto job = std::make_shared<Job>();
      job->id = next_; job->offset = offset; job->requested = bytes;
      job->handle = std::move(handle);
      job->bytes.resize(bytes);
      jobs_.emplace(job->id, job);
      try { pending_.push_back(job); }
      catch (...) { jobs_.erase(job->id); return std::nullopt; }
      reserved_ += bytes;
      ++next_;
      cv_.notify_all();
      return job->id;
    } catch (...) { return std::nullopt; }
  }
  bool Cancel(Id id) {
    std::lock_guard lock(mutex_);
    auto it = jobs_.find(id);
    if (it == jobs_.end() || it->second->state == State::ready) return false;
    it->second->cancel = true;
    cv_.notify_all();
    return true;
  }
  // Timeout does not consume the request, nor imply it has been cancelled.
  bool WaitReady(Id id, std::chrono::milliseconds timeout) {
    std::unique_lock lock(mutex_);
    auto ready = [&] {
      auto it = jobs_.find(id);
      return it == jobs_.end() || it->second->state == State::ready;
    };
    if (!cv_.wait_for(lock,timeout,ready)) return false;
    auto it = jobs_.find(id);
    return it != jobs_.end() && it->second->state == State::ready;
  }
  std::optional<Completion> Take(Id id) {
    std::lock_guard lock(mutex_);
    auto it = jobs_.find(id);
    if (it == jobs_.end() || it->second->state != State::ready) return std::nullopt;
    auto& j = *it->second;
    Completion result{j.id,j.offset,j.result,std::move(j.bytes)};
    reserved_ -= j.requested;
    jobs_.erase(it);
    return result;
  }
  // Owner-only shutdown; stop accepting, optionally cancel, and join.
  // An active POSIX read cannot be forcibly interrupted by this cancellation.
  // Completed results remain available to the owner until Take or destruction.
  void Close(bool cancel_pending) {
    {
      std::lock_guard lock(mutex_);
      closed_ = true;
      if (cancel_pending)
        for (auto& [id,j] : jobs_)
          if (j->state != State::ready) j->cancel = true;
      cv_.notify_all();
    }
    if (worker_.joinable()) worker_.join();
  }
  size_t ReservedBytes() const {
    std::lock_guard lock(mutex_);
    return reserved_;
  }

 private:
  enum class State { queued, running, ready };
  struct Job {
    Id id=0;
    uint64_t offset=0;
    size_t requested=0;
    std::unique_ptr<Handle> handle;
    std::vector<uint8_t> bytes;
    State state=State::queued;
    Result result=Result::io_error;
    bool cancel=false;
  };
  void Run() {
    for (;;) {
      std::shared_ptr<Job> job;
      bool cancelled=false;
      {
        std::unique_lock lock(mutex_);
        cv_.wait(lock,[&]{return closed_ || !pending_.empty();});
        if (pending_.empty()) return;
        job = std::move(pending_.front());
        pending_.pop_front();
        job->state=State::running;
        cancelled=job->cancel;
      }
      size_t n=0;
      bool ok=false;
      if (!cancelled) {
        try {
          ok=job->handle->Read(static_cast<size_t>(job->offset),
                              job->bytes.data(),job->requested,&n)
             && n<=job->requested;
        } catch (...) { ok=false; }
      }
      // No file descriptor or guest object is needed once transfer finishes.
      job->handle.reset();
      {
        std::lock_guard lock(mutex_);
        job->result=job->cancel ? Result::cancelled :
                    ok ? Result::success : Result::io_error;
        job->bytes.resize(job->result==Result::success ? n : 0);
        job->state=State::ready;
        cv_.notify_all();
      }
    }
  }
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread worker_;
  std::map<Id,std::shared_ptr<Job>> jobs_;
  std::deque<std::shared_ptr<Job>> pending_;
  Id next_=1;
  size_t reserved_=0;
  bool started_=false,closed_=false;
};
}
