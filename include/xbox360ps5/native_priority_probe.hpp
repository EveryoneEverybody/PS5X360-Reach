// SPDX-License-Identifier: MIT
#pragma once

namespace xbox360ps5 {
// Probe only a disposable thread. Use its inherited native priority as the
// baseline; never raise it above that baseline or change its CPU affinity.
struct PriorityProbe {
  int initial_rc=-1, initial=-1, target=-1, set_rc=-1;
  int read_rc=-1, observed=-1, restore_rc=-1, verify_rc=-1, restored=-1;
  bool attempted=false;
  bool passed() const {
    return attempted && !initial_rc && !set_rc && !read_rc &&
           observed==target && !restore_rc && !verify_rc && restored==initial;
  }
};
template<class Get,class Set>
PriorityProbe ProbeNativePriority(Get get,Set set) {
  PriorityProbe p;
  p.initial_rc=get(&p.initial);
  // The known port reference range is 256..767 (smaller is higher).
  // Do not guess if this firmware reports a value outside that range.
  if(p.initial_rc || p.initial<256 || p.initial>763) return p;
  p.target=p.initial+4;
  p.attempted=true;
  p.set_rc=set(p.target);
  p.read_rc=get(&p.observed);
  // Attempt restoration even after a failed set/read; report all return codes.
  p.restore_rc=set(p.initial);
  p.verify_rc=get(&p.restored);
  return p;
}
}
