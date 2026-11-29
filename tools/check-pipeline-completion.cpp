// SPDX-License-Identifier: MIT
#include "xenia/gpu/vulkan/pipeline_completion.h"
#include <cassert>
#include <chrono>
#include <future>
#include <iostream>
#include <thread>

using xe::gpu::vulkan::PipelineCompletion;
using Status=PipelineCompletion::Status;
using namespace std::chrono_literals;

int main() {
  PipelineCompletion signal;
  PipelineCompletion::State needed{Status::kIdle}, unrelated{Status::kIdle};
  assert(signal.Wait(needed)==Status::kIdle);
  PipelineCompletion::Begin(needed);
  PipelineCompletion::Begin(unrelated);
  // Publish unrelated completion first: it cannot satisfy this waiter.
  std::promise<void> entered;
  auto draw=std::async(std::launch::async,[&]{
    entered.set_value();
    return signal.Wait(needed);
  });
  entered.get_future().wait();
  signal.Finish(unrelated,Status::kReady);
  assert(draw.wait_for(30ms)==std::future_status::timeout);
  // Keep unrelated work pending when the specific draw becomes ready.
  PipelineCompletion::Begin(unrelated);
  signal.Finish(needed,Status::kReady);
  assert(draw.wait_for(2s)==std::future_status::ready);
  assert(draw.get()==Status::kReady);
  assert(unrelated.load()==Status::kPending);
  signal.Finish(unrelated,Status::kCancelled);
  assert(signal.Wait(unrelated)==Status::kCancelled);
  // Failure and cancellation both wake a pending waiter with the exact
  // terminal state. Publication before a waiter begins must work too.
  for(auto status:{Status::kFailed,Status::kCancelled,Status::kReady}) {
    PipelineCompletion::Begin(needed);
    auto wait=std::async(std::launch::async,[&]{return signal.Wait(needed);});
    signal.Finish(needed,status);
    assert(wait.wait_for(2s)==std::future_status::ready);
    assert(wait.get()==status);
    assert(signal.Wait(needed)==status);
  }
  // Stress the publish/wait race using the real shared primitive.
  for(unsigned i=0;i<200;++i) {
    PipelineCompletion::Begin(needed);
    auto complete=std::async(std::launch::async,[&]{
      signal.Finish(needed,Status::kReady);
    });
    assert(signal.Wait(needed)==Status::kReady);
    complete.get();
  }
  std::cout<<"PASS: specific draw completion, unrelated-work isolation, failure/cancel propagation, 200 publication/wait races\n";
}
