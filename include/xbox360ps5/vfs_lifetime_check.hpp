// SPDX-License-Identifier: MIT
#pragma once
#include "xenia/emulator.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/xfile.h"
#include "xenia/kernel/util/object_table.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/virtual_file_system.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

namespace xbox360ps5 {
inline int CheckVfsLifetime(xe::Emulator& emu,const std::filesystem::path& root) {
  using namespace xe;
  using namespace xe::vfs;
  using namespace xe::kernel;
  namespace fs=std::filesystem;
  unsigned checks=0;
  auto require=[&](bool ok,const char* msg){
    std::printf("%s: %s\n",ok?"PASS":"FAIL",msg);
    std::fflush(stdout);
    // The negative baseline may already have destroyed an entry still held
    // by a file. Exit immediately without attempting unsafe fixture cleanup.
    if(!ok)std::_Exit(1);
    ++checks;
  };
  auto& vfs=*emu.file_system();
  const auto folder=root/"vfs-close-fixture";
  fs::create_directories(folder/"sub");
  {std::ofstream f(folder/"double.map",std::ios::binary);f<<"ABCD";}
  {std::ofstream f(folder/"sub"/"child.map",std::ios::binary);f<<"EFGH";}
  auto device=std::make_unique<HostPathDevice>("\\LIFETIME",folder,false);
  require(device->Initialize() && vfs.RegisterDevice(std::move(device)) &&
          vfs.RegisterSymbolicLink("LIFE:","\\LIFETIME"),"writable fixture mount");
  constexpr uint32_t access=FileAccess::kGenericRead|FileAccess::kGenericWrite;
  auto open=[&](std::string_view path,FileDisposition disposition=FileDisposition::kOpen,
                bool directory=false){
    File* file=nullptr;FileAction action=FileAction::kDoesNotExist;
    const auto status=vfs.OpenFile(nullptr,path,disposition,directory?FileAccess::kGenericRead:access,directory,!directory,&file,&action);
    require(status==0&&file,"real VFS open");
    return file;
  };
  auto refuse=[&](std::string_view path,FileDisposition disposition,bool directory=false){
    File* file=nullptr;FileAction action=FileAction::kDoesNotExist;
    auto status=vfs.OpenFile(nullptr,path,disposition,directory?FileAccess::kGenericRead:access,directory,!directory,&file,&action);
    if(file)file->Destroy();
    return status!=0 && !file;
  };
  auto close=[&](object_ref<XFile>& f){
    const auto handle=f->handle();
    require(emu.kernel_state()->object_table()->ReleaseHandle(handle)==0,"kernel handle release");
    f.reset();
  };
  const char* path="LIFE:\\double.map";
  object_ref<XFile> a(new XFile(emu.kernel_state(),open(path),true));
  object_ref<XFile> b(new XFile(emu.kernel_state(),open(path),true));
  require(a->entry()==b->entry(),"two kernel objects share one VFS entry");
  a->entry()->SetForDeletion(true);
  close(a);
  require(vfs.ResolvePath(path)==b->entry() && fs::exists(folder/"double.map"),
          "first close retains shared entry and host file");
  require(refuse(path,FileDisposition::kOpen),"delete-pending new open refused");
  const auto guest=emu.memory()->SystemHeapAlloc(4096,4096);
  require(guest!=0,"guest read buffer");
  uint32_t n=0;
  require(b->Read(guest,4,0,&n,0)==0 && n==4 &&
          !std::memcmp(emu.memory()->TranslateVirtual(guest),"ABCD",4),
          "remaining handle reads original bytes");
  require(!vfs.DeletePath(path),"explicit delete refuses live entry");
  require(refuse(path,FileDisposition::kOverwrite),"overwrite refuses live entry");
  require(!vfs.UnregisterDevice("\\LIFETIME"),"unmount refuses live host handles");
  close(b);
  require(!vfs.ResolvePath(path)&&!fs::exists(folder/"double.map"),"last close deletes entry and file");
  emu.memory()->SystemHeapFree(guest);
  // Recreate the same path; an old reference must not delete the replacement.
  File* replacement=open(path,FileDisposition::kCreate);
  std::array<uint8_t,4> data{1,2,3,4};size_t written=0;
  require(replacement->WriteSync(data,0,&written)==0&&written==4,"replacement write");
  require(!vfs.DeletePath(path)&&refuse(path,FileDisposition::kOverwrite),
          "ordinary live entry protected from replacement");
  replacement->Destroy();
  require(fs::file_size(folder/"double.map")==4,"normal close preserves replacement");
  require(vfs.DeletePath(path)&&!fs::exists(folder/"double.map"),"explicit delete succeeds after close");
  // Deferred recursive deletion must keep an open descendant and its
  // directory alive. New children cannot be opened in a pending directory.
  File* directory=open("LIFE:\\sub",FileDisposition::kOpen,true);
  File* child=open("LIFE:\\sub\\child.map");
  require(!vfs.DeletePath("LIFE:\\sub"),"live descendant prevents recursive delete");
  directory->entry()->SetForDeletion(true);
  directory->Destroy();
  require(fs::exists(folder/"sub"/"child.map"),"directory close retains live descendant");
  require(refuse("LIFE:\\sub\\child.map",FileDisposition::kOpen) &&
          !vfs.CreatePath("LIFE:\\sub\\new.map",kFileAttributeNormal),
          "pending directory rejects new open/create");
  std::array<uint8_t,4> buf{};size_t read=0;
  require(child->ReadSync(buf,0,&read)==0&&read==4&&
          !std::memcmp(buf.data(),"EFGH",4),"descendant remains readable");
  child->Destroy();
  require(!fs::exists(folder/"sub")&&!vfs.ResolvePath("LIFE:\\sub"),"last descendant close retires pending directory");
  // Concurrent close of distinct file objects must delete exactly once.
  for(unsigned trial=0;trial<32;++trial) {
    File* first=open(path,FileDisposition::kCreate);
    File* second=open(path);
    File* third=open(path);
    first->entry()->SetForDeletion(true);
    std::thread t1([&]{first->Destroy();});
    std::thread t2([&]{second->Destroy();});
    third->Destroy();t1.join();t2.join();
    require(!fs::exists(folder/"double.map")&&!vfs.ResolvePath(path),"concurrent final close");
  }
  require(vfs.UnregisterDevice("\\LIFETIME"),"unmount succeeds after final close");
  std::printf("VFS LIFETIME %u/%u PASS\n",checks,checks);
  return 0;
}
}
