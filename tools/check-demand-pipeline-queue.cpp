// SPDX-License-Identifier: MIT
#include "xenia/gpu/vulkan/demand_pipeline_queue.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <set>

struct Job { unsigned id; uint8_t priority; };
struct Compare { bool operator()(const Job& a,const Job& b)const{return a.priority<b.priority;} };
using Queue=xe::gpu::vulkan::DemandPipelineQueue<Job,Compare>;
int main() {
  Queue q;
  for(unsigned i=0;i<100;++i)q.push({i,uint8_t(i%8)});
  auto match=[](unsigned id){return [id](const Job& j){return j.id==id;};};
  assert(q.Promote(match(0))==Queue::Promotion::kPromoted);
  assert(q.size()==100 && q.top().id==0);
  assert(q.Promote(match(0))==Queue::Promotion::kAlreadyFirst);
  q.pop();
  assert(q.Promote(match(0))==Queue::Promotion::kNotQueued);
  unsigned last=255;
  std::set<unsigned> seen;
  while(!q.empty()) {
    auto j=q.top();q.pop();
    assert(j.priority<=last && j.id!=0 && seen.insert(j.id).second);
    last=j.priority;
  }
  assert(seen.size()==99);
  std::mt19937 rng(0x52454143);
  unsigned cases=0;
  for(unsigned trial=0;trial<256;++trial) {
    std::array<bool,128> present{};
    for(unsigned i=0;i<128;++i){q.push({i,uint8_t(rng()%256)});present[i]=true;}
    for(unsigned i=0;i<32;++i) {
      unsigned target=rng()%128;
      auto size=q.size();
      auto r=q.Promote(match(target));
      assert(q.size()==size);
      if(present[target]) {
        assert(r!=Queue::Promotion::kNotQueued && q.top().id==target);
        q.pop();present[target]=false;
      } else assert(r==Queue::Promotion::kNotQueued);
      ++cases;
    }
    last=255;
    while(!q.empty()) {
      auto j=q.top();q.pop();
      assert(present[j.id] && j.priority<=last);
      present[j.id]=false;last=j.priority;
    }
    for(auto p:present)assert(!p);
  }
  std::printf("PASS: demanded job first, queue uniqueness, heap ordering, already-running exclusion, %u randomized promotions\n",cases);
}
