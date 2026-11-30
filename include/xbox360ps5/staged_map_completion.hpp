// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/staged_map_read.hpp"
#include "xenia/memory.h"
#include "xenia/kernel/xfile.h"
#include "xenia/kernel/xevent.h"
#include "xenia/kernel/xiocompletion.h"
#include <atomic>
#include <cstring>

namespace xbox360ps5 {

// Completion-side research contract. The owner must keep allocations and
// devices alive, serialize competing operations on the file, and drain before
// teardown. The guest may not release/reuse an outstanding destination.
// Region validation detects revocation, not same-address ABA reuse; do not
// route unrestricted NtReadFile calls here until those gates are implemented.
class StagedMapCompletion {
 public:
  using Queue=StagedMapReadQueue;
  using X_STATUS=xe::X_STATUS;
  using IoStatus=xe::kernel::X_IO_STATUS_BLOCK;
  using FileRef=xe::kernel::object_ref<xe::kernel::XFile>;
  using EventRef=xe::kernel::object_ref<xe::kernel::XEvent>;
  using PortRef=xe::kernel::object_ref<xe::kernel::XIOCompletion>;

  StagedMapCompletion(xe::Memory& memory, const FileRef& file,
      const EventRef& event, const PortRef& port,
      uint32_t key, uint32_t context, uint64_t offset,
      uint32_t buffer, uint32_t length, uint32_t iosb)
      : memory_(memory), file_(file), event_(event), port_(port),
        key_(key), context_(context), offset_(offset), buffer_(buffer),
        length_(length), iosb_(iosb) {}

  bool Arm(Queue::Id id) {
    if (armed_ || done_ || !id || !file_ || !event_ ||
        file_->is_synchronous() || !length_ || length_>Queue::kMaxRead ||
        offset_>uint64_t(INT64_MAX)-length_ ||
        (uint64_t(buffer_)<uint64_t(iosb_)+sizeof(IoStatus) &&
         uint64_t(iosb_)<uint64_t(buffer_)+length_)) return false;
    auto lock=xe::global_critical_region::AcquireDirect();
    if (!Capture(buffer_,length_,data_region_) ||
        !Capture(iosb_,sizeof(IoStatus),status_region_)) return false;
    event_->Reset();
    auto* io=memory_.TranslateVirtual<IoStatus*>(iosb_);
    io->information=0;
    io->status=X_STATUS_PENDING;
    id_=id;
    armed_=true;
    return true;
  }

  // Owner thread only. Transfer results may arrive while the guest's file
  // handle is closed: retained objects remain alive through publication.
  bool Publish(const Queue::Completion& result) {
    if (!armed_ || done_ || result.id!=id_ ||
        result.offset!=offset_ || result.bytes.size()>length_) return false;
    auto lock=xe::global_critical_region::AcquireDirect();
    Region current;
    if (!Capture(iosb_,sizeof(IoStatus),current) ||
        !Same(status_region_,current)) {
      done_=true;  // No safe status target; do not write or signal success.
      return false;
    }
    X_STATUS status=X_STATUS_SUCCESS;
    uint32_t count=0;
    if (result.result==Queue::Result::cancelled) {
      status=static_cast<X_STATUS>(0xC0000120u); // STATUS_CANCELLED.
    } else if (result.result!=Queue::Result::success) {
      status=X_STATUS_END_OF_FILE; // Preserve HostPathFile error convention.
    } else if (!Capture(buffer_,length_,current) ||
               !Same(data_region_,current)) {
      status=X_STATUS_ACCESS_VIOLATION;
    } else {
      count=static_cast<uint32_t>(result.bytes.size());
      if (count) std::memcpy(memory_.TranslateVirtual(buffer_),
                            result.bytes.data(),count);
      // This prototype admits only an exclusively owner-managed file.
      file_->set_position(offset_+count);
    }
    auto* io=memory_.TranslateVirtual<IoStatus*>(iosb_);
    io->information=count;
    std::atomic_thread_fence(std::memory_order_release);
    io->status=status;
    // Completion consumers receive their notifications only after all bytes,
    // position and status are published. Do not invoke guest APCs here.
    done_=true;
    lock.unlock();
    if (port_) {
      xe::kernel::XIOCompletion::IONotification packet{key_,context_,status,count};
      port_->QueueNotification(packet);
    }
    event_->Set(0,false);
    return true;
  }

 private:
  struct Region {
    const xe::BaseHeap* heap=nullptr;
    uint32_t base=0,size=0,protect=0;
  };
  static bool Same(const Region& a,const Region& b) {
    return a.heap==b.heap && a.base==b.base && a.size==b.size &&
           a.protect==b.protect;
  }
  bool Capture(uint32_t address,uint32_t length,Region& region) {
    if (!address || !length || uint64_t(address)+length>0x100000000ull) return false;
    const uint32_t last=address+length-1;
    auto* heap=memory_.LookupHeap(address);
    if (!heap || heap!=memory_.LookupHeap(last) ||
        heap->heap_type()==xe::HeapType::kGuestPhysical ||
        heap->QueryRangeAccess(address,last)!=xe::memory::PageAccess::kReadWrite)
      return false;
    const uint32_t page=address-address%heap->page_size();
    xe::HeapAllocationInfo info{};
    if (!heap->QueryRegionInfo(page,&info) ||
        !(info.state&xe::kMemoryAllocationCommit) ||
        uint64_t(page)+info.region_size<=last ||
        uint64_t(info.allocation_base)+info.allocation_size<=last) return false;
    region={heap,info.allocation_base,info.allocation_size,info.protect};
    return true;
  }
  xe::Memory& memory_;
  FileRef file_;
  EventRef event_;
  PortRef port_;
  uint32_t key_,context_;
  uint64_t offset_;
  uint32_t buffer_,length_,iosb_;
  Region data_region_,status_region_;
  Queue::Id id_=0;
  bool armed_=false,done_=false;
};
}
