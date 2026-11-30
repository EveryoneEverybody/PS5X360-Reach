// SPDX-License-Identifier: MIT
#include "xbox360ps5/native_priority_probe.hpp"
#include <cassert>
#include <cstdio>
using xbox360ps5::ProbeNativePriority;
int main() {
  int actual=700, calls=0;
  auto get=[&](int* out){*out=actual;return 0;};
  auto success=[&](int p){++calls;actual=p;return 0;};
  auto r=ProbeNativePriority(get,success);
  assert(r.passed() && actual==700 && calls==2 && r.observed==704);
  actual=765;calls=0;
  r=ProbeNativePriority(get,success);
  assert(!r.attempted && calls==0);
  actual=700;calls=0;
  r=ProbeNativePriority(get,[&](int p){++calls;return p==704?22:0;});
  assert(!r.passed() && r.set_rc==22 && r.restored==700 && calls==2);
  actual=700;calls=0;
  r=ProbeNativePriority(get,[&](int){++calls;return 0;});
  assert(!r.passed() && r.observed==700 && calls==2);
  actual=700;calls=0;
  r=ProbeNativePriority(get,[&](int p){++calls;if(p==700)return 1;actual=p;return 0;});
  assert(!r.passed() && r.restore_rc==1 && r.restored==704);
  calls=0;r=ProbeNativePriority([](int*){return 5;},success);
  assert(!r.attempted && calls==0);
  puts("PASS: priority probe return/readback/restoration and unsupported-range fixtures (not native PS5 execution)");
}
