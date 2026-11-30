// SPDX-License-Identifier: MIT
#pragma once
#include "xenia/emulator.h"
#include "xbox360ps5/kernel_io_trace.hpp"
#include "xenia/base/filesystem.h"
#include "xenia/kernel/xfile.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/vfs/virtual_file_system.h"
#include <array>
#include <algorithm>
#include <cstdio>
#include <fstream>

namespace xbox360ps5 {
inline int CheckStreamingIo(xe::Emulator& emulator,
                            const std::filesystem::path& root) {
  using namespace xe;
  using namespace xe::filesystem;
  unsigned failures=0;
  auto check=[&](bool ok,const char* message){
    std::printf("%s: %s\n",ok?"PASS":"FAIL",message);
    failures+=!ok;
  };
  // Test the raw FileHandle contract, including mixed generic/specific rights.
  const auto path=root/"mixed-rights.fixture";
  const uint32_t readers[]={FileAccess::kGenericRead,FileAccess::kFileReadData,
      FileAccess::kGenericRead|FileAccess::kFileReadData};
  const uint32_t writers[]={FileAccess::kGenericWrite,FileAccess::kFileWriteData,
      FileAccess::kFileAppendData};
  for(auto rd:readers)for(auto wr:writers) {
    {std::ofstream f(path,std::ios::binary|std::ios::trunc);f<<"ABCD";}
    auto h=FileHandle::OpenExisting(path,rd|wr);
    size_t n=0;
    char b=0;
    const bool read=h && h->Read(1,&b,1,&n) && n==1 && b=='B';
    const bool write=h && h->Write(1,"X",1,&n) && n==1;
    h.reset();
    std::ifstream f(path,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(f)),{});
    char label[96];
    std::snprintf(label,sizeof(label),"mixed rights %08x, exact read and write",rd|wr);
    check(read && write && data==(wr==FileAccess::kFileAppendData?"ABCDX":"AXCD"),label);
  }
  // Actual guest XFile operations against a writable guest utility device.
  auto* entry=emulator.file_system()->CreatePath("CACHE0:\\streaming-check.map",0x80);
  vfs::File* raw=nullptr;
  if(!entry || entry->Open(FileAccess::kGenericRead|FileAccess::kGenericWrite,&raw)!=0 || !raw) return 2;
  constexpr uint32_t page=4096;
  std::array<uint8_t,page+17> source{};
  for(size_t i=0;i<source.size();++i) source[i]=uint8_t(i%251);
  size_t bytes=0;
  if(raw->WriteSync(source,0,&bytes)!=0 || bytes!=source.size()) {raw->Destroy();return 2;}
  kernel::object_ref<kernel::XFile> file(new kernel::XFile(emulator.kernel_state(),raw,false));
  const auto guest=emulator.memory()->SystemHeapAlloc(4*page,page);
  if(!guest) {file->ReleaseHandle();return 2;}
  auto* buf=emulator.memory()->TranslateVirtual<uint8_t*>(guest);
  auto* segments=emulator.memory()->TranslateVirtual<xe::be<uint32_t>*>(guest+3*page);
  for(uint32_t i=0;i<3;++i)segments[i]=guest+i*page;
  uint32_t n=0;
  for(auto& counter:perf::kernel_io) counter.Take();
  file->set_position(123);
  auto status=file->Read(guest,13,0,&n,0);
  check(status==0 && n==13 && file->position()==13 &&
        std::equal(buf,buf+13,source.begin()),"explicit zero-offset read and resulting position");
  status=file->Read(guest,5,UINT64_MAX,&n,0);
  check(status==0 && n==5 && file->position()==18 &&
        std::equal(buf,buf+5,source.begin()+13),"current-position follow-up read");
  file->set_position(234);
  std::fill(buf,buf+3*page,0xFD);
  status=file->ReadScatter(guest+3*page,3*page,0,&n,0);
  check(status==0 && n==source.size() && file->position()==source.size() &&
        std::equal(source.begin(),source.end(),buf) &&
        std::all_of(buf+source.size(),buf+3*page,[](uint8_t b){return b==0xFD;}),
        "explicit zero-offset scatter, short tail and untouched remainder");
  file->set_position(333);
  buf[0]=0xA1;buf[1]=0xB2;
  status=file->Write(guest,2,10,&n,0);
  check(status==0 && n==2 && file->position()==12,"explicit positioned write advances from requested offset");
  status=file->Read(guest,2,10,&n,0);
  check(status==0 && n==2 && buf[0]==0xA1 && buf[1]==0xB2,"positioned write exact bytes");
  const auto rd=perf::kernel_io[1].Take();
  const auto sc=perf::kernel_io[3].Take();
  const auto wr=perf::kernel_io[5].Take();
  check(rd.calls==3 && rd.bytes==20 && rd.errors==0 &&
        sc.calls==1 && sc.bytes==source.size() && sc.errors==0 &&
        wr.calls==1 && wr.bytes==2 && wr.errors==0,"actual kernel async-handle map telemetry");
  file->ReleaseHandle();
  file.reset();
  emulator.memory()->SystemHeapFree(guest);
  std::printf("STREAMING IO failures: %u\n",failures);
  return failures?1:0;
}
}
