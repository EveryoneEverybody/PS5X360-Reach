// SPDX-License-Identifier: MIT
#include "xbox360ps5/memexport_diagnostics.hpp"
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
int main(){
  xbox360ps5::memexport_diag::FormatCounter c;
  assert(c.Record(14));
  for(unsigned n=0;n<10071;++n)assert(!c.Record(14));
  assert(c.Take(14)==10072);
  assert(c.Take(14)==0);
  assert(!c.Record(14));
  assert(c.Record(8)&&c.Record(9));
  assert(c.Take(8)==1&&c.Take(9)==1&&c.Take(14)==1);
  std::atomic<unsigned> first{0};
  std::vector<std::thread> threads;
  for(int n=0;n<4;++n)threads.emplace_back([&]{
    for(int j=0;j<2500;++j)if(c.Record(63))++first;
  });
  for(auto& t:threads)t.join();
  assert(first==1&&c.Take(63)==10000);
  assert(c.Record(64)&&c.Take(64)==0);
  puts("PASS: first occurrence, 10072 exact counted records, per-format isolation, concurrent 10000 records and bounds");
}
