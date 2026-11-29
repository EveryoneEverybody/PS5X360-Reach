// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/perf_trace.hpp"
#include "xbox360ps5/utility_cache.hpp"
#include "xenia/gpu/shader_storage.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace xbox360ps5 {
inline int CheckReachPerf() {
  namespace fs=std::filesystem;
  using namespace std::chrono_literals;
  using namespace xe::gpu;
  char pattern[]="/tmp/ps5x360-perf-XXXXXX";
  const char* made=mkdtemp(pattern);
  if(!made) return 1;
  const fs::path root(made);
  auto require=[](bool ok,const char* why) { if(!ok) throw std::runtime_error(why); };
  try {
    // Exercise the actual storage writer and serializer. Descriptions are
    // deterministic test records, not shader translation or gameplay evidence.
    struct Description {
      uint64_t vertex_shader_hash=0, vertex_shader_modification=0;
      uint64_t pixel_shader_hash=0, pixel_shader_modification=0;
    };
    struct Record { uint64_t description_hash; Description description; };
    using Writer=ShaderStorageWriter<Record>;
    constexpr uint32_t title=0x12345678;
    const Writer::PipelineStorageConfig config{".fixture.vk.xpso",0x564b5053,1};
    const uint32_t code[]={xe::byte_swap(uint32_t(0x10203040)),
                           xe::byte_swap(uint32_t(0x50607080))};
    const auto hash=XXH3_64bits(code,sizeof(code));
    Shader shader(xenos::ShaderType::kVertex,hash,code,2,std::endian::big);
    const auto shader_path=GetShaderStorageFilePath(root,title);
    const auto pipeline_path=GetShaderStorageShareableRoot(root)/"12345678.fixture.vk.xpso";
    auto record=[&](uint64_t i) {
      Record r{};
      r.description.vertex_shader_hash=hash;
      r.description.vertex_shader_modification=i;
      r.description_hash=XXH3_64bits(&r.description,sizeof(r.description));
      return r;
    };
    size_t loaded=0;
    auto load=[&](xenos::ShaderType type,const uint32_t* bytes,uint32_t count,uint64_t h) {
      require(type==xenos::ShaderType::kVertex && count==2 && h==hash &&
          std::memcmp(bytes,code,sizeof(code))==0,"shader bytes");
      ++loaded;
      return true;
    };
    std::vector<Record> descriptions;
    {
      Writer writer;
      require(writer.InitializeShaderStorage(root,title,config,load,{},descriptions),"fresh init");
      require(fs::file_size(shader_path)==sizeof(ShaderStorageFileHeader),"shader header persisted");
      require(fs::file_size(pipeline_path)==sizeof(PipelineStorageFileHeader),"pipeline header persisted");
      writer.QueueShaderWrite(&shader);
      for(uint64_t i=0;i<128;++i) writer.QueuePipelineWrite(record(i));
      // No submission flush requested: the asynchronous writer must publish
      // its own dirty data within a bounded time even when rendering is idle.
      const auto deadline=std::chrono::steady_clock::now()+3s;
      const auto expected=sizeof(PipelineStorageFileHeader)+128*sizeof(Record);
      while(fs::file_size(pipeline_path)!=expected && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(20ms);
      require(fs::file_size(pipeline_path)==expected,"bounded idle flush");
      require(fs::file_size(shader_path)==sizeof(ShaderStorageFileHeader)+sizeof(ShaderStoredHeader)+sizeof(code),"shader flush");
      // Immediate orderly shutdown must drain the pending records.
      for(uint64_t i=128;i<4096;++i) writer.QueuePipelineWrite(record(i));
      writer.ShutdownShaderStorage();
    }
    const auto valid_size=sizeof(PipelineStorageFileHeader)+4096*sizeof(Record);
    require(fs::file_size(pipeline_path)==valid_size,"shutdown drain");
    // A torn trailing record must be discarded without losing its valid prefix.
    { std::ofstream f(pipeline_path,std::ios::binary|std::ios::app); f<<"partial"; }
    {
      Writer writer;
      descriptions.clear();loaded=0;
      require(writer.InitializeShaderStorage(root,title,config,load,{},descriptions),"warm reopen");
      require(loaded==1 && descriptions.size()==4096,"recovered records");
      require(fs::file_size(pipeline_path)==valid_size,"torn tail recovery");
      for(uint64_t i=0;i<4096;++i)
        require(descriptions[i].description.vertex_shader_modification==i,"record order");
      writer.QueuePipelineWrite(record(4096));
      writer.ShutdownShaderStorage();
    }
    require(fs::file_size(pipeline_path)==valid_size+sizeof(Record),"append after recovery");
    puts("PASS: real shader storage headers, bounded flush, 4096-record shutdown drain, warm reopen, tail recovery and append");
    // Deterministic exact frame intervals plus overflow and reuse.
    perf::FrameIntervals intervals;
    uint64_t t=1;
    intervals.Record(t);
    for(unsigned i=1;i<=100;++i) { t+=i*1000; intervals.Record(t); }
    auto f=intervals.Take();
    require(f.count==100 && f.p50==50000 && f.p95==95000 && f.p99==99000 &&
        f.worst==100000 && f.over50==50 && f.over100==0 && f.dropped==0,"percentiles");
    for(size_t i=0;i<perf::FrameIntervals::kCapacity+3;++i) { t+=33333;intervals.Record(t); }
    f=intervals.Take();
    require(f.count==perf::FrameIntervals::kCapacity && f.dropped==3 && f.p99==33333,"overflow accounting");
    t+=300000; intervals.Record(t);f=intervals.Take();
    require(f.count==1 && f.worst==300000 && f.over250==1,"reuse and long gap");
    puts("PASS: exact frame percentiles, bounded queue, overflow accounting");
    // Actual VFS file operations, not simulated counters.
    for(auto& c:perf::io)c.Take();
    {
      xe::vfs::VirtualFileSystem vfs;
      const auto source=root/"source";
      fs::create_directories(source);
      {std::ofstream o(source/"test.map",std::ios::binary);o<<"reach";}
      auto dev=std::make_unique<xe::vfs::HostPathDevice>("\\SOURCE",source,true);
      require(dev->Initialize() && vfs.RegisterDevice(std::move(dev)) &&
          vfs.RegisterSymbolicLink("GAME:","\\SOURCE"),"source mount");
      require(MountUtilityCache(vfs,root),"cache mount");
      auto* entry=vfs.ResolvePath("GAME:\\test.map");
      require(entry!=nullptr,"source entry");
      xe::vfs::File* file=nullptr;
      require(entry->Open(xe::filesystem::FileAccess::kGenericRead,&file)==0,"source open");
      std::unique_ptr<xe::vfs::File> handle(file);
      std::array<uint8_t,5> bytes{};size_t n=0;
      require(file->ReadSync(bytes,0,&n)==0 && n==5 && std::memcmp(bytes.data(),"reach",5)==0,"source read");
      handle.reset();
      entry=vfs.CreatePath("CACHE0:\\test.map",0x80);
      require(entry!=nullptr && entry->Open(xe::filesystem::FileAccess::kGenericRead|xe::filesystem::FileAccess::kGenericWrite,&file)==0,"cache open");
      handle.reset(file);
      require(file->WriteSync(bytes,0,&n)==0 && n==5,"cache write");
      bytes.fill(0);
      require(file->ReadSync(bytes,0,&n)==0 && n==5 && std::memcmp(bytes.data(),"reach",5)==0,"cache read");
    }
    for(auto& c:perf::io) {
      const auto r=c.Take();
      require(r.calls==1 && r.bytes==5 && r.errors==0,"VFS I/O counters");
    }
    puts("PASS: source-map reads and writable utility-cache reads/writes measured from real VFS");
    fs::remove_all(root);
    return 0;
  } catch(const std::exception& e) {
    std::fprintf(stderr,"REACH-PERF FAIL: %s (fixture %s)\n",e.what(),root.c_str());
    return 1;
  }
}
}
