// SPDX-License-Identifier: MIT
#pragma once
#include "xenia/memory.h"
#include <array>
#include <cstdio>
#include <cstdint>
#include <random>
#include <stdexcept>

namespace xbox360ps5 {
inline int CheckHeapRanges() {
  using namespace xe;
  constexpr uint32_t base=0x80000000, page=4096;
  auto require=[](bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
  };
  try {
    auto alloc=[](VirtualHeap& h,uint32_t low,uint32_t high,
                  uint32_t size,uint32_t alignment,bool top,uint32_t& result) {
      return h.AllocRange(low,high,size,alignment,kMemoryAllocationReserve,
                          kMemoryProtectRead,top,&result);
    };
    uint32_t address=0;
    {
      VirtualHeap h;
      h.Initialize(nullptr,nullptr,HeapType::kGuestXex,base,16*page,page);
      require(alloc(h,base,base+16*page-1,16*page,page,true,address) &&
              address==base && !h.unreserved_page_count(),"full heap inclusive ceiling");
      require(h.Release(address) && h.unreserved_page_count()==16,"full release");
      require(alloc(h,base,base+16*page-1,page,page,true,address) &&
              address==base+15*page,"last page");
      require(h.Release(address),"last page release");
      require(alloc(h,base,base+14*page-1,2*page,4*page,true,address) &&
              address==base+12*page,"align start, not ceiling");
      require(h.Release(address),"aligned release");
      require(!alloc(h,base,base+page-2,page,page,false,address),"partial high page");
      require(!alloc(h,base+page,base,page,page,false,address),"reversed bounds");
      require(!alloc(h,base-2*page,base-1,page,page,false,address),"outside below");
      require(!alloc(h,base+16*page,0xffffffff,page,page,false,address),"outside above");
      require(!alloc(h,base,base+16*page-1,0,page,false,address),"zero size");
      require(h.unreserved_page_count()==16,"failed allocations leave accounting unchanged");
    }
    {
      VirtualHeap h;
      h.Initialize(nullptr,nullptr,HeapType::kGuestXex,0xffff0000,16*page,page);
      require(alloc(h,0xffff0000,0xffffffff,page,page,true,address) &&
              address==0xfffff000,"32-bit ceiling");
    }
    {
      VirtualHeap parent;
      parent.Initialize(nullptr,nullptr,HeapType::kGuestPhysical,0,0x20000000,page);
      PhysicalHeap alias;
      alias.Initialize(nullptr,nullptr,HeapType::kGuestPhysical,0xa0000000,0x20000000,0x10000,&parent);
      require(alias.AllocRange(0xa0000000,0xbfffffff,0x10000,0x10000,
              kMemoryAllocationReserve,kMemoryProtectRead,true,&address) &&
              address==0xbfff0000 && alias.GetPhysicalAddress(address)==0x1fff0000,
              "physical alias final aligned block");
      require(parent.unreserved_page_count()==131056 &&
              alias.unreserved_page_count()==8191,"parent/alias accounting");
    }
    // Compare the actual reserve-only production heap to a page bitmap oracle.
    // Keep addresses/alignments within a small fixture and include unaligned
    // byte bounds. All allocations must fit completely in the caller window.
    std::mt19937 rng(0x52454143);
    unsigned checks=0;
    for(unsigned trial=0;trial<128;++trial) {
      VirtualHeap h;
      h.Initialize(nullptr,nullptr,HeapType::kGuestXex,base,32*page,page);
      std::array<bool,32> reserved{};
      for(unsigned i=0;i<32;++i) if(rng()%5==0) {
        require(h.AllocFixed(base+i*page,page,page,kMemoryAllocationReserve,kMemoryProtectRead),"fixture reserve");
        reserved[i]=true;
      }
      for(unsigned attempt=0;attempt<16;++attempt) {
        const uint32_t lo=rng()%(32*page), hi=rng()%(32*page);
        const uint32_t n=1+rng()%7, align=1u<<(rng()%4);
        const bool top=bool(rng()%2);
        int expected=-1;
        for(unsigned j=0;j+n<=reserved.size();++j) {
          if(j%align || j*page<lo || (j+n)*page-1>hi) continue;
          bool free=true;
          for(unsigned k=j;k<j+n;++k) free &= !reserved[k];
          if(free) {expected=static_cast<int>(j);if(!top) break;}
        }
        const auto before=h.unreserved_page_count();
        bool got=alloc(h,base+lo,base+hi,n*page,align*page,top,address);
        require(got==(expected>=0),"bitmap oracle admission");
        if(got) {
          require(address==base+static_cast<uint32_t>(expected)*page,"bitmap oracle address");
          require(h.unreserved_page_count()==before-n,"bitmap oracle allocation accounting");
          require(h.Release(address),"bitmap oracle release");
        }
        require(h.unreserved_page_count()==before,"bitmap oracle stable accounting");
        ++checks;
      }
    }
    std::printf("PASS: inclusive heap boundaries, full/last page, aligned top-down, physical alias, %u randomized oracle cases\n",checks);
    return 0;
  } catch(const std::exception& e) {
    std::fprintf(stderr,"HEAP RANGE FAIL: %s\n",e.what());
    return 1;
  }
}
}
