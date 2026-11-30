// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/agent_trace_json.hpp"
#include "xbox360ps5/application_identity.hpp"
#include "xbox360ps5/autotest.hpp"
#include "xbox360ps5/build_version.hpp"
#include "xbox360ps5/dualsense_input.hpp"
#include "xbox360ps5/gpu_diagnostics.hpp"
#include "xbox360ps5/launcher.hpp"
#include "xenia/emulator.h"
#include "xenia/gpu/graphics_system.h"
#include "xenia/gpu/command_processor.h"
#include "xenia/base/mutex.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/xthread.h"
#include "xenia/kernel/util/object_table.h"
#include "xenia/ui/presenter.h"
#include <cmath>
#include <fstream>

namespace xbox360ps5::agent {
inline std::string ReadToken(const std::filesystem::path& path) {
  std::ifstream f(path,std::ios::binary);
  char bytes[67]{};
  f.read(bytes,sizeof(bytes));
  auto n=f.gcount();
  if(n==65&&bytes[64]=='\n')n=64;
  else if(n==66&&bytes[64]=='\r'&&bytes[65]=='\n')n=64;
  std::string token(bytes,static_cast<size_t>(n));
  return IsHex(token,64)?token:std::string{};
}
inline std::string GameId(const std::filesystem::path& path) {
  uint64_t h=14695981039346656037ull;
  for(unsigned char c:path.string()){h^=c;h*=1099511628211ull;}
  return Hex(h);
}
inline std::string BaseState(std::string_view phase) {
  return "{\"phase\":"+Json(phase)+",\"build\":"+Json(kBuildVersionLabel)+
      ",\"ps5_title_id\":"+Json(XBOX360PS5_TITLE_ID);
}
inline std::string Catalog(const Launcher& launcher) {
  std::string out="[";
  size_t count=0;
  for(const auto& g:launcher.GameEntries()){
    if(count++>=256)break;
    if(out.size()>1)out+=',';
    out+="{\"id\":"+Json(GameId(g.path))+",\"name\":"+Json(g.name)+
         ",\"kind\":"+Json(g.kind)+",\"title_id\":"+Json(g.title_id)+"}";
  }
  return out+"]";
}
inline std::string ModuleJson(const xe::kernel::UserModule& mod) {
  auto* xex=dynamic_cast<xe::cpu::XexModule*>(mod.processor_module());
  std::string out="{\"name\":"+Json(mod.name())+",\"path\":"+Json(mod.path())+
      ",\"hash\":"+(mod.hash()?Json(Hex(*mod.hash())):"null")+
      ",\"entry\":"+Json(Hex(mod.entry_point(),8));
  if(xex&&xex->base_address()){
    out+=",\"base\":"+Json(Hex(xex->base_address(),8))+
         ",\"image_size\":"+std::to_string(xex->xex_security_info()->image_size);
  }
  return out+"}";
}
// These are owner-thread observations, not stopped CPU register snapshots.
// Do not walk live guest stacks or read mutable wait notes unsynchronized.
inline std::string Inspect(xe::Emulator& emulator) {
  auto lock=xe::global_critical_region::TryAcquire();
  if(!lock)return {};
  auto* ks=emulator.kernel_state();
  if(!ks)return {};
  auto exe=ks->GetExecutableModule();
  std::string out="{\"title_id\":"+Json(Hex(emulator.title_id(),8))+
    ",\"executable\":"+(exe?ModuleJson(*exe):"null")+",\"modules\":[";
  size_t n=0;
  auto modules=ks->object_table()->GetObjectsByType<xe::kernel::XModule>();
  for(auto& m:modules){
    if(m->module_type()!=xe::kernel::XModule::ModuleType::kUserModule)continue;
    auto* u=dynamic_cast<xe::kernel::UserModule*>(m.get());
    if(!u||!u->processor_module())continue;
    if(n>=128)break;
    if(n++)out+=',';
    out+=ModuleJson(*u);
  }
  out+="],\"modules_truncated\":"+std::string(n>=128?"true":"false")+",\"threads\":[";
  n=0;
  const auto threads=ks->object_table()->GetObjectsByType<xe::kernel::XThread>();
  for(const auto& t:threads){
    if(n>=256)break;
    if(n++)out+=',';
    out+="{\"id\":"+std::to_string(t->thread_id())+
        ",\"guest\":"+(t->is_guest_thread()?"true":"false")+
        ",\"main\":"+(t->main_thread()?"true":"false")+"}";
  }
  return out+"],\"threads_truncated\":"+(threads.size()>256?"true":"false")+
      ",\"consistency\":\"object table observation; CPU not paused\"}";
}
class Runtime {
 public:
  void Boot(std::string_view phase) {
    if(bus.Enabled())bus.Publish(BaseState(phase)+"}");
  }
  // Only the frontend owner resolves catalog IDs into paths.
  bool LauncherTick(const Launcher& launcher,GameEntry& chosen) {
    if(!bus.Enabled())return false;
    if(NowMs()>=next_){
      bus.Publish(BaseState("launcher")+",\"catalog\":"+Catalog(launcher)+"}");
      next_=NowMs()+1000;
    }
    if(auto c=bus.Take()){
      if(c->op!="launch"){Reject(*c,"operation requires running game");return false;}
      const GameEntry* match=nullptr;
      for(const auto& g:launcher.GameEntries())if(GameId(g.path)==c->target){
        if(match){Reject(*c,"catalog id collision");return false;}
        match=&g;
      }
      if(!match){Reject(*c,"catalog entry not present");return false;}
      chosen=*match;launch_id_=c->id;
      bus.Publish(BaseState("launching")+",\"catalog_id\":"+Json(c->target)+"}");
      return true;
    }
    return false;
  }
  void Launching(std::string_view game) {
    if(bus.Enabled())bus.Publish(BaseState("launching")+",\"game\":"+Json(game)+"}");
  }
  void LaunchResult(xe::Emulator& emulator,uint32_t status) {
    if(!launch_id_.empty()){
      std::string detail="{\"launch_status\":"+Json(Hex(status,8));
      if(!status){const auto identity=Inspect(emulator);detail+=",\"identity\":"+(identity.empty()?std::string("null"):identity);}
      bus.Complete(launch_id_,!status,detail+"}");
      launch_id_.clear();
    }
  }
  void LaunchHandoff(std::string_view why) {
    if(!launch_id_.empty()){
      bus.Complete(launch_id_,false,"{\"error\":"+Json(why)+"}");launch_id_.clear();
    }
    Boot("restart_pending");
  }
  void GameTick(xe::Emulator& emulator,DualSenseInput* input,bool guide_open,
                bool autotest,float fps,std::string_view log_name) {
    if(!bus.Enabled())return;
    const auto now=NowMs();
    if(now>=next_){
      auto* gpu=emulator.graphics_system()->command_processor();
      std::optional<uint64_t> executable_hash;
      {
        auto lock=xe::global_critical_region::TryAcquire();
        if(lock){
          auto exe=emulator.kernel_state()->GetExecutableModule();
          if(exe)executable_hash=exe->hash();
        }
      }
      // Identity is sampled by the owner after launch. The high-cost module
      // and thread enumeration is on demand only.
      std::string state=BaseState("running")+
        ",\"title_id\":"+Json(Hex(emulator.title_id(),8))+
        ",\"title_name\":"+Json(emulator.title_name())+
        ",\"xex_hash\":"+(executable_hash?Json(Hex(*executable_hash)):"null")+
        ",\"log\":"+Json(log_name)+
        ",\"output_refreshes\":"+std::to_string(gpu->refreshed_output_count())+
        ",\"submitted_swaps\":"+std::to_string(gpu->swap_count())+
        ",\"fps\":"+std::to_string(std::isfinite(fps)?fps:0.0f)+
        ",\"stand_in_draws\":"+std::to_string(gpu_diag::stand_in_draws.load())+
        ",\"pipeline_waits\":"+std::to_string(gpu_diag::pipeline_waits.load())+
        ",\"guide_open\":"+(guide_open?"true":"false")+
        ",\"trace_active\":"+(!trace_id_.empty()?"true":"false")+"}";
      bus.Publish(std::move(state));next_=now+1000;
    }
    if(guide_open||autotest){if(input)input->CancelAgentPulse();}
    auto& recorder=xe::kernel::shim::agent_export_trace;
    if(!trace_id_.empty()&&recorder.Due())FinishTrace();
    if(auto c=bus.Take()){
      if(c->op=="snapshot"){
        const auto data=Inspect(emulator);
        if(data.empty())Reject(*c,"kernel object table busy");
        else bus.Complete(c->id,true,"{\"observation\":\"non-paused\"}","application/json",data);
      } else if(c->op=="capture"){
        xe::ui::RawImage image;
        std::string png;
        auto* presenter=emulator.graphics_system()->presenter();
        if(!presenter||!presenter->CaptureGuestOutput(image)||
           !AutoTest::EncodeShot(image,png))Reject(*c,"guest output unavailable");
        else bus.Complete(c->id,true,"{\"source\":\"guest output; capture may perturb timing\"}",
                          "image/png",std::move(png));
      } else if(c->op=="trace"){
        if(recorder.Begin(c->duration,c->target)){
          trace_id_=c->id;
          std::string identity="null";
          {
            auto lock=xe::global_critical_region::TryAcquire();
            if(lock){
              auto exe=emulator.kernel_state()->GetExecutableModule();
              if(exe)identity=ModuleJson(*exe);
            }
          }
          trace_identity_="{\"build\":"+Json(kBuildVersionLabel)+",\"title_id\":"+Json(Hex(emulator.title_id(),8))+
            ",\"executable\":"+identity+"}";
        }
        else Reject(*c,"trace recorder busy");
      } else if(c->op=="pulse"){
        if(!input||guide_open||autotest||!input->BeginAgentPulse(c->buttons,c->duration))
          Reject(*c,"input unavailable or busy");
        else bus.Complete(c->id,true,"{\"accepted_by_driver\":true,\"duration_ms\":"+
                          std::to_string(c->duration)+",\"guest_consumption_verified\":false}");
      } else Reject(*c,"launch requires launcher");
    }
  }
  void Close(DualSenseInput* input) {
    if(input)input->CancelAgentPulse();
    if(!trace_id_.empty())FinishTrace();
    Boot("closing");
  }
 private:
  static void Reject(const Command& c,std::string_view reason){
    bus.Complete(c.id,false,"{\"error\":"+Json(reason)+"}");
  }
  void FinishTrace(){
    auto trace=xe::kernel::shim::agent_export_trace.Stop();
    bus.Complete(trace_id_,true,"{\"events\":"+std::to_string(trace.events.size())+
      ",\"dropped\":"+std::to_string(trace.dropped)+",\"saturated\":"+
      (trace.saturated?"true":"false")+"}","application/json",
      "{\"identity\":"+trace_identity_+",\"trace\":"+TraceJson(trace)+"}");
    trace_id_.clear();
  }
  uint64_t next_=0;
  std::string launch_id_,trace_id_,trace_identity_;
};
}
