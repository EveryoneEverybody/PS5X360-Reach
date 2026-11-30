// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/staged_map_completion.hpp"
#include "xenia/emulator.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/virtual_file_system.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace xbox360ps5 {
inline int CheckStagedMapRead(xe::Emulator& emulator,
                              const std::filesystem::path& root) {
  using Queue=StagedMapReadQueue;
  using xe::X_STATUS;
  using namespace xe::kernel;
  using namespace std::chrono_literals;
  using Access=xe::filesystem::FileAccess;
  unsigned checks=0;
  auto require=[&](bool ok,const char* msg){
    if(!ok) throw std::runtime_error(msg);
    ++checks;
  };
  // Hold a real fd at a deterministic point in a real worker transfer.
  // This tests request behavior without relying on host disk timing.
  struct Gate {
    std::mutex mutex;
    std::condition_variable cv;
    bool entered=false,release=false;
  };
  class GatedHandle final:public Queue::Handle {
   public:
    GatedHandle(std::unique_ptr<Queue::Handle> inner,std::shared_ptr<Gate> gate)
      : Queue::Handle(inner->path()),inner_(std::move(inner)),gate_(std::move(gate)) {}
    bool Read(size_t at,void* buffer,size_t length,size_t* n) override {
      {std::unique_lock lock(gate_->mutex);
       gate_->entered=true;gate_->cv.notify_all();
       // Bound even the failing-test path so destruction cannot hang forever.
       if(!gate_->cv.wait_for(lock,3s,[&]{return gate_->release;})) return false;}
      return inner_->Read(at,buffer,length,n);
    }
    bool Write(size_t,const void*,size_t,size_t* n) override {*n=0;return false;}
    bool SetLength(size_t) override {return false;}
    void Flush() override {}
   private:
    std::unique_ptr<Queue::Handle> inner_;
    std::shared_ptr<Gate> gate_;
  };
  try {
    const auto source_dir=root/"staged-read-only";
    std::filesystem::create_directories(source_dir);
    const auto path=source_dir/"streaming.map";
    std::array<uint8_t,8192+17> expected{};
    for(size_t i=0;i<expected.size();++i) expected[i]=uint8_t((i*7+11)%251);
    {std::ofstream f(path,std::ios::binary);f.write(
        reinterpret_cast<const char*>(expected.data()),expected.size());}
    auto open=[&]{return Queue::Handle::OpenExisting(path,Access::kGenericRead);};
    auto gate=std::make_shared<Gate>();
    Queue queue;
    require(queue.Start(),"worker start");
    require(!queue.Start(),"second start refused");
    auto raw=open();
    require(bool(raw),"real host fd");
    auto running=queue.Submit(std::make_unique<GatedHandle>(std::move(raw),gate),0,4096);
    require(bool(running),"running request admitted");
    {
      std::unique_lock lock(gate->mutex);
      require(gate->cv.wait_for(lock,2s,[&]{return gate->entered;}),"worker actually entered read");
    }
    require(!queue.WaitReady(*running,5ms) && !queue.Take(*running),"pending request not prematurely consumable");
    require(queue.Cancel(*running),"in-flight cancellation recorded");
    auto pending=queue.Submit(open(),4096,4096);
    require(bool(pending) && queue.Cancel(*pending),"queued cancellation recorded");
    require(!queue.Submit(open(),0,0),"zero length refused");
    require(!queue.Submit(open(),0,Queue::kMaxRead+1),"oversize refused");
    require(!queue.Submit(open(),UINT64_MAX-4,8),"offset overflow refused");
    std::vector<Queue::Id> ids;
    for(unsigned i=0;i<14;++i){
      auto id=queue.Submit(open(),0,1);
      require(bool(id),"bounded queue admits available slot");
      ids.push_back(*id);
    }
    require(!queue.Submit(open(),0,1),"request cap");
    {std::lock_guard lock(gate->mutex);gate->release=true;}gate->cv.notify_all();
    queue.Close(false);
    require(queue.WaitReady(*running,0ms) && queue.WaitReady(*pending,0ms),"cancelled requests ready");
    for(auto id:{*running,*pending}){
      auto r=queue.Take(id);
      require(r && r->result==Queue::Result::cancelled && r->bytes.empty(),"cancelled bytes not published");
      require(!queue.Take(id),"single claim");
    }
    for(auto id:ids){
      auto r=queue.Take(id);
      require(r && r->result==Queue::Result::success && r->bytes.size()==1 &&
          r->bytes[0]==expected[0],"close drains real file transfers");
    }
    require(queue.ReservedBytes()==0 && !queue.Submit(open(),0,1),"drained admission closed");
    Queue budget;
    require(budget.Start(),"budget worker");
    ids.clear();
    for(int i=0;i<4;++i){
      auto id=budget.Submit(open(),0,Queue::kMaxRead);
      require(bool(id),"byte budget admission");
      ids.push_back(*id);
    }
    require(budget.ReservedBytes()==Queue::kMaxBytes &&
            !budget.Submit(open(),0,1),"completed/unclaimed buffers count against byte budget");
    budget.Close(false);
    for(auto id:ids)require(bool(budget.Take(id)),"budget completion");
    require(!budget.ReservedBytes(),"budget released");

    // Real kernel objects and memory; no guest module is launched.
    auto dev=std::make_unique<xe::vfs::HostPathDevice>("\\STAGEDREAD",source_dir,true);
    require(dev->Initialize() && emulator.file_system()->RegisterDevice(std::move(dev)) &&
            emulator.file_system()->RegisterSymbolicLink("STAGED:","\\STAGEDREAD"),"read-only VFS mount");
    auto* entry=emulator.file_system()->ResolvePath("STAGED:\\streaming.map");
    xe::vfs::File* native=nullptr;
    require(entry && entry->Open(Access::kGenericRead,&native)==0 && native,"real VFS read-only open");
    StagedMapCompletion::FileRef file(new XFile(emulator.kernel_state(),native,false));
    // PosixEvent::Query is a stub; inspect the real wait handle and the
    // guest dispatcher header instead of relying on its zero result.
    struct TestEvent final : XEvent {
      using XEvent::XEvent;
      bool Signaled() {
        return xe::threading::Wait(GetWaitHandle(),false,0ms) ==
               xe::threading::WaitResult::kSuccess;
      }
    };
    auto* actual_event=new TestEvent(emulator.kernel_state());
    StagedMapCompletion::EventRef event(actual_event);
    event->Initialize(true,true);
    StagedMapCompletion::PortRef port(new XIOCompletion(emulator.kernel_state()));
    const auto guest=emulator.memory()->SystemHeapAlloc(3*4096,4096);
    require(guest!=0,"guest allocation");
    auto* buf=emulator.memory()->TranslateVirtual<uint8_t*>(guest);
    auto* io=emulator.memory()->TranslateVirtual<X_IO_STATUS_BLOCK*>(guest+2*4096);
    std::fill(buf,buf+8192,0xFD);
    Queue reads;
    require(reads.Start(),"staged kernel worker");
    auto gate2=std::make_shared<Gate>();
    auto h=open();
    require(bool(h),"second real fd");
    auto id=reads.Submit(std::make_unique<GatedHandle>(std::move(h),gate2),4096,8192);
    require(bool(id),"kernel read admitted");
    {
      StagedMapCompletion bind(*emulator.memory(),file,event,port,0x1234,0x5678,4096,guest,8192,guest+8192);
      require(bind.Arm(*id),"pending status armed");
      XIOCompletion::IONotification packet{};
      require(!actual_event->Signaled() &&
              event->guest_object<X_KEVENT>()->header.signal_state==0 &&
              io->status==X_STATUS_PENDING && io->information==0 &&
              !port->WaitForNotification(0,&packet),"no completion before transfer");
      // The binding owns actual XFile/XEvent/port refs; the worker owns only
      // the independent host descriptor. Closing the guest file handle
      // cannot invalidate the descriptor or the binding.
      file->ReleaseHandle();
      {std::lock_guard lock(gate2->mutex);gate2->release=true;}gate2->cv.notify_all();
      require(reads.WaitReady(*id,3s),"kernel transfer finished");
      auto result=reads.Take(*id);
      require(result && result->bytes.size()==4113 &&
              std::equal(result->bytes.begin(),result->bytes.end(),expected.begin()+4096),"short read exact staged bytes");
      require(std::all_of(buf,buf+8192,[](uint8_t b){return b==0xFD;}) &&
              io->status==X_STATUS_PENDING,"worker did not touch guest memory");
      auto incorrect=*result;incorrect.id+=1;
      require(!bind.Publish(incorrect),"wrong request rejected");
      require(bind.Publish(*result) && !bind.Publish(*result),"exactly-once publication");
      require(actual_event->Signaled() &&
              event->guest_object<X_KEVENT>()->header.signal_state==1 &&
              io->status==0 && io->information==4113 &&
              file->position()==8209 &&
              std::equal(expected.begin()+4096,expected.end(),buf) &&
              std::all_of(buf+4113,buf+8192,[](uint8_t b){return b==0xFD;}),
              "bytes and status before event");
      require(port->WaitForNotification(0,&packet) && packet.key_context==0x1234 &&
              packet.apc_context==0x5678 && packet.status==0 && packet.num_bytes==4113 &&
              !port->WaitForNotification(0,&packet),"exact completion-port packet once");
    }
    // Owner-created destination is revoked between transfer and publication.
    const auto revoked=emulator.memory()->SystemHeapAlloc(4096,4096);
    require(revoked!=0,"revocation fixture");
    id=reads.Submit(open(),0,64);
    require(bool(id),"revocation request");
    {
      StagedMapCompletion bind(*emulator.memory(),file,event,port,1,2,0,revoked,64,guest+8192);
      require(bind.Arm(*id),"revocation armed");
      require(reads.WaitReady(*id,3s),"revocation transfer ready");
      auto result=reads.Take(*id);
      emulator.memory()->SystemHeapFree(revoked);
      require(result && bind.Publish(*result) &&
              io->status==X_STATUS_ACCESS_VIOLATION && !io->information,
              "revoked destination rejected without guest copy");
      XIOCompletion::IONotification packet{};
      require(port->WaitForNotification(0,&packet) && packet.status==X_STATUS_ACCESS_VIOLATION &&
              packet.num_bytes==0,"revocation notification");
    }
    // Pending cancellation produces one terminal cancelled packet and no
    // destination writes, even if the host read has already entered its fd.
    auto gate3=std::make_shared<Gate>();
    h=open();
    require(bool(h),"cancellation fd");
    id=reads.Submit(std::make_unique<GatedHandle>(std::move(h),gate3),0,64);
    require(bool(id),"kernel cancellation request");
    {
      StagedMapCompletion bind(*emulator.memory(),file,event,port,3,4,0,guest,64,guest+8192);
      require(bind.Arm(*id),"cancellation armed");
      std::fill(buf,buf+64,0xFD);
      require(reads.Cancel(*id),"kernel cancellation accepted");
      {std::lock_guard lock(gate3->mutex);gate3->release=true;}gate3->cv.notify_all();
      require(reads.WaitReady(*id,3s),"cancelled transfer ready");
      auto result=reads.Take(*id);
      require(result && bind.Publish(*result) && actual_event->Signaled() &&
          uint32_t(io->status)==0xC0000120u && !io->information &&
          std::all_of(buf,buf+64,[](uint8_t b){return b==0xFD;}),
          "cancelled status before event, no destination mutation");
      XIOCompletion::IONotification packet{};
      require(port->WaitForNotification(0,&packet) && packet.status==0xC0000120u &&
              !packet.num_bytes && !port->WaitForNotification(0,&packet),
              "cancelled completion packet once");
    }
    // The status block itself must still be valid. No notification can
    // promise a valid result after its allocation is revoked.
    const auto stale_status=emulator.memory()->SystemHeapAlloc(4096,4096);
    require(stale_status!=0,"status lifetime fixture");
    id=reads.Submit(open(),0,64);
    require(bool(id),"status lifetime request");
    {
      StagedMapCompletion bind(*emulator.memory(),file,event,port,5,6,0,guest,64,stale_status);
      require(bind.Arm(*id),"status lifetime armed");
      require(reads.WaitReady(*id,3s),"status lifetime transfer ready");
      auto result=reads.Take(*id);
      emulator.memory()->SystemHeapFree(stale_status);
      XIOCompletion::IONotification packet{};
      require(result && !bind.Publish(*result) && !actual_event->Signaled() &&
              !port->WaitForNotification(0,&packet) &&
              std::all_of(buf,buf+64,[](uint8_t b){return b==0xFD;}),
              "revoked status prevents data and completion publication");
    }
    reads.Close(true);
    file.reset();
    event->ReleaseHandle();event.reset();
    port->ReleaseHandle();port.reset();
    emulator.memory()->SystemHeapFree(guest);
    std::printf("PASS: staged real host read / kernel completion contracts %u checks\n",checks);
    return 0;
  } catch(const std::exception& e) {
    std::fprintf(stderr,"STAGED READ FAIL after %u checks: %s\n",checks,e.what());
    return 1;
  }
}
}
