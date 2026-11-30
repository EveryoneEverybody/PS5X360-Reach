// SPDX-License-Identifier: MIT
#include "xbox360ps5/driver_cache_checkpoint.hpp"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

using namespace xbox360ps5;
using namespace std::chrono_literals;
int main() {
  char temp[]="/tmp/ps5x360-driver-cache-XXXXXX";
  auto* made=mkdtemp(temp);
  if(!made) return 1;
  const auto root=std::filesystem::path(made), path=root/"driver.vk.bin";
  DriverCacheIdentity id;
  id.vendor=0x1002;id.device=0x73bf;id.uuid.fill(0xab);
  std::vector<uint8_t> valid(64,0x55);
  const uint32_t hdr[]={32,1,id.vendor,id.device};
  std::memcpy(valid.data(),hdr,sizeof(hdr));
  std::memcpy(valid.data()+16,id.uuid.data(),id.uuid.size());
  assert(id.Matches(valid));
  auto wrong=valid;wrong[16]^=1;
  assert(!id.Matches(wrong));
  assert(!id.Matches(std::span(valid).first(31)));
  auto bad_header=valid;bad_header[0]=80;
  assert(!id.Matches(bad_header));
  assert(WriteCacheAtomically(path,valid.data(),valid.size()));
  assert(ReadDriverCache(path,id)==valid);
  assert(ReadDriverCache(path,DriverCacheIdentity{}).empty());
  DriverCacheCheckpoint checkpoint;
  std::atomic<unsigned> captures{0}, reports{0};
  std::atomic<bool> fail{false}, wrong_identity{false};
  const DriverCacheCheckpoint::Timing timing{30ms,80ms,25ms};
  auto newer=valid;newer.back()=0x66;
  assert(checkpoint.Start(path,id,[&](std::vector<uint8_t>& b){
    ++captures;
    b=wrong_identity?wrong:newer;
    return !fail;
  },[&](bool,size_t,uint64_t){++reports;},timing));
  assert(!checkpoint.RequestIfDue()); // no dirty data
  checkpoint.MarkDirty();
  assert(!checkpoint.RequestIfDue()); // quiet + first interval
  auto request=[&](){
    auto deadline=std::chrono::steady_clock::now()+2s;
    while(!checkpoint.RequestIfDue()){
      assert(std::chrono::steady_clock::now()<deadline);
      std::this_thread::sleep_for(2ms);
    }
  };
  auto report=[&](unsigned count){
    auto deadline=std::chrono::steady_clock::now()+2s;
    while(reports.load()<count){
      assert(std::chrono::steady_clock::now()<deadline);
      std::this_thread::sleep_for(2ms);
    }
  };
  request();report(1);
  assert(checkpoint.SavedGeneration()==1);
  assert(ReadDriverCache(path,id)==newer);
  assert(!checkpoint.RequestIfDue());
  checkpoint.MarkDirty();fail=true;
  request();report(2);
  assert(checkpoint.SavedGeneration()==1);
  assert(ReadDriverCache(path,id)==newer);
  fail=false;wrong_identity=true;
  request();report(3);
  assert(checkpoint.SavedGeneration()==1);
  assert(ReadDriverCache(path,id)==newer);
  // Stop drains any in-flight worker and publishes the remaining dirty
  // generation only when capture and validation succeed.
  wrong_identity=false;
  checkpoint.Stop(true);
  assert(checkpoint.SavedGeneration()==2);
  assert(captures==4 && reports==4);
  assert(ReadDriverCache(path,id)==newer);
  assert(!checkpoint.RequestIfDue());
  // Console policy: no periodic work regardless of quiet time or dirtiness.
  // Existing valid cache remains readable, and an orderly final save is
  // still permitted. A non-saving close never invokes the capture callback.
  auto teardown_timing=timing;
  teardown_timing.periodic=false;
  captures=0;reports=0;
  assert(checkpoint.Start(path,id,[&](std::vector<uint8_t>& b){
    ++captures;b=valid;return true;
  },[&](bool,size_t,uint64_t){++reports;},teardown_timing));
  checkpoint.MarkDirty();
  std::this_thread::sleep_for(150ms);
  assert(!checkpoint.Due()&&!checkpoint.RequestIfDue());
  assert(captures==0&&reports==0);
  assert(ReadDriverCache(path,id)==newer);
  checkpoint.Stop(true);
  assert(captures==1&&reports==1&&checkpoint.SavedGeneration()==1);
  assert(ReadDriverCache(path,id)==valid);
  assert(checkpoint.Start(path,id,[&](std::vector<uint8_t>& b){
    ++captures;b=newer;return true;
  },[&](bool,size_t,uint64_t){++reports;},teardown_timing));
  checkpoint.MarkDirty();
  checkpoint.Stop(false);
  assert(captures==1&&reports==1&&ReadDriverCache(path,id)==valid);
  std::cout<<"PASS: teardown-only policy, no live capture, warm cache retained, final save, no-save close\n";
  std::filesystem::remove_all(root);
  std::cout<<"PASS: driver identity, bounds, quiet/rate admission, background publish, failure preservation, final save and join\n";
}
