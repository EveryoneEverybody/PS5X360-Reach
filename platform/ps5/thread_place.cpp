// SPDX-License-Identifier: MIT
// Which CPUs a thread of the title runs on. On the console a thread starts with
// the CPUs of the thread that made it. Measured on firmware 13.60: the title's
// first thread has CPUs 0 to 12 (mask 0x1fff) at priority 700, every thread of
// the emulator inherits them, and in five seconds each busy thread was seen on
// all thirteen: the system moves them about freely, and two threads can share
// the two halves of one core.
//
// The experiment here gives the GPU command thread, which the guest waits for,
// a core to itself: it stays on CPU 2, and no other thread of the title may use
// CPU 2 or its other half, CPU 3 (CPUs come in pairs, 0-1, 2-3, ...; the first
// pair is left alone because the system's own work lands there).
#include "xbox360ps5/thread_place.hpp"
#include "xbox360ps5/native_priority_probe.hpp"
#include "xbox360ps5/crash_report.hpp"
#include <atomic>
#include <cstdio>
#include <pthread.h>
extern "C" {
int scePthreadGetaffinity(pthread_t, unsigned long long*);
int scePthreadSetaffinity(pthread_t, unsigned long long);
int scePthreadGetprio(pthread_t, int*);
int scePthreadSetprio(pthread_t, int);
int sceKernelGetCurrentCpu(void);
}
namespace xbox360ps5 {
namespace {
constexpr unsigned long long kTitleCpus = 0x1fffull;  // CPUs 0 to 12.
constexpr unsigned long long kGpuCore = 0xcull;       // CPUs 2 and 3: one core.
constexpr unsigned long long kGpuCpu = 0x4ull;        // CPU 2.
// Off: experimental.10 measured no difference with it on (24 to 26 frames a
// second at five switches in one scene).
std::atomic<bool> dedicated{false};
std::atomic<pthread_t> gpu_thread{nullptr};
std::atomic<unsigned> placed{0}, refused{0};
pthread_t Of(void* thread) { return thread ? static_cast<pthread_t>(thread) : pthread_self(); }
void Place(pthread_t thread, bool gpu) {
  const bool own_core = dedicated.load(std::memory_order_relaxed);
  // Without the dedicated core nothing is changed: a thread keeps the CPUs the
  // system gave it, whatever they are on this firmware (as before v0.5.6).
  if (!own_core) return;
  const unsigned long long wanted = !own_core ? kTitleCpus : gpu ? kGpuCpu : kTitleCpus & ~kGpuCore;
  unsigned long long have = 0;
  if (scePthreadGetaffinity(thread, &have) == 0 && have == wanted) return;
  if (scePthreadSetaffinity(thread, wanted) == 0) ++placed; else ++refused;
}
}
int CurrentCpu() { return sceKernelGetCurrentCpu(); }
unsigned long long ThreadCpus(void* thread) {
  unsigned long long mask = 0;
  return scePthreadGetaffinity(Of(thread), &mask) == 0 ? mask : 0;
}
int ThreadPriority(void* thread) {
  int priority = -1;
  return scePthreadGetprio(Of(thread), &priority) == 0 ? priority : -1;
}
void DescribeThread(char* out, size_t size) {
  std::snprintf(out, size, "cpu %d, priority %d, cpus 0x%llx", CurrentCpu(), ThreadPriority(nullptr), ThreadCpus(nullptr));
}
void RunNativePriorityProbe() {
  struct Data {
    PriorityProbe probe;
    int policy_rc=-1, policy=-1, posix_priority=-1;
  };
  static Data data;
  pthread_t worker{};
  const int create_rc=pthread_create(&worker,nullptr,[](void* arg)->void* {
    auto& d=*static_cast<Data*>(arg);
    const auto self=pthread_self();
    sched_param param{};
    d.policy_rc=pthread_getschedparam(self,&d.policy,&param);
    if(!d.policy_rc) d.posix_priority=param.sched_priority;
    d.probe=ProbeNativePriority(
        [self](int* value){return scePthreadGetprio(self,value);},
        [self](int value){return scePthreadSetprio(self,value);});
    return nullptr;
  },&data);
  char line[180];
  if(create_rc) {
    std::snprintf(line,sizeof(line),"REACH-PRIORITY create rc=%d; not tested",create_rc);
    Stage(line);
    return;
  }
  const int join_rc=pthread_join(worker,nullptr);
  if(join_rc) {
    // The worker is expected to be joinable; do not inspect shared output.
    std::snprintf(line,sizeof(line),"REACH-PRIORITY join rc=%d; not qualified",join_rc);
    Stage(line);
    return;
  }
  const auto& p=data.probe;
  std::snprintf(line,sizeof(line),"REACH-PRIORITY POSIX policy rc=%d policy=%d priority=%d; native get rc=%d priority=%d",
                data.policy_rc,data.policy,data.posix_priority,p.initial_rc,p.initial);
  Stage(line);
  std::snprintf(line,sizeof(line),"REACH-PRIORITY attempted=%d target=%d set rc=%d read rc=%d observed=%d restore rc=%d verify rc=%d restored=%d %s",
                int(p.attempted),p.target,p.set_rc,p.read_rc,p.observed,
                p.restore_rc,p.verify_rc,p.restored,p.passed()?"PASS":"UNQUALIFIED");
  Stage(line);
}
void PlaceCallingThread(bool gpu) {
  if (gpu) gpu_thread = pthread_self();
  Place(pthread_self(), gpu);
}
void PlaceThread(void* thread) {
  if (!thread) return;
  const pthread_t handle = static_cast<pthread_t>(thread);
  Place(handle, handle == gpu_thread.load());
}
void SetGpuCoreDedicated(bool on) {
  dedicated = on;
  if (const pthread_t gpu = gpu_thread.load()) Place(gpu, true);
}
bool GpuCoreDedicated() { return dedicated; }
void ThreadPlaceCounts(unsigned* given, unsigned* not_given) {
  *given = placed; *not_given = refused;
}
SamplerSeat SeatSampler(void* target, int cpu) {
  SamplerSeat seat;
  const pthread_t thread = static_cast<pthread_t>(target), self = pthread_self();
  if (!target || scePthreadGetaffinity(thread, &seat.target_cpus) != 0 || scePthreadGetaffinity(self, &seat.own_cpus) != 0 ||
      scePthreadGetprio(self, &seat.own_priority) != 0) return seat;
  const unsigned long long one = 1ull << cpu;
  if (scePthreadSetaffinity(thread, one) != 0) return seat;
  // 256 is the highest priority a title's thread may have (the range is 256 to 767, lower first).
  if (scePthreadSetaffinity(self, one) != 0 || scePthreadSetprio(self, 256) != 0) {
    scePthreadSetaffinity(thread, seat.target_cpus);
    scePthreadSetaffinity(self, seat.own_cpus);
    return seat;
  }
  seat.seated = true;
  return seat;
}
void UnseatSampler(void* target, const SamplerSeat& seat) {
  if (!seat.seated) return;
  scePthreadSetprio(pthread_self(), seat.own_priority);
  scePthreadSetaffinity(pthread_self(), seat.own_cpus);
  scePthreadSetaffinity(static_cast<pthread_t>(target), seat.target_cpus);
}
}
