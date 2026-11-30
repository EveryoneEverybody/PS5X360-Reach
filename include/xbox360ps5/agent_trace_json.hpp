// SPDX-License-Identifier: MIT
#pragma once
#include "xbox360ps5/agent_control.hpp"
#include "xenia/kernel/util/agent_export_trace.h"

namespace xbox360ps5::agent {
inline std::string TraceJson(const xe::kernel::shim::AgentExportTrace::Capture& capture) {
  std::string out="{\"schema\":1,\"started_us\":"+std::to_string(capture.started)+
    ",\"deadline_us\":"+std::to_string(capture.deadline)+
    ",\"stopped_us\":"+std::to_string(capture.stopped)+
    ",\"filter\":"+Json(capture.filter)+",\"dropped\":"+std::to_string(capture.dropped)+
    ",\"saturated\":"+std::string(capture.saturated?"true":"false")+
    ",\"events\":[";
  for(const auto& e:capture.events) {
    if(out.back()!='[')out+=',';
    const char* mod=e.module==0?"xboxkrnl":e.module==1?"xam":e.module==2?"xbdm":"unknown";
    out+="{\"time_us\":"+std::to_string(e.time)+",\"call_id\":"+std::to_string(e.call)+
      ",\"thread_id\":"+std::to_string(e.thread)+",\"module\":"+Json(mod)+
      ",\"ordinal\":"+std::to_string(e.ordinal)+",\"export\":"+Json(e.name?e.name:"")+
      ",\"caller_lr\":"+Json(Hex(e.lr,8))+",\"phase\":"+Json(e.returned?"return":"enter")+
      ",\"r3_result\":"+(e.result_valid?Json(Hex(e.result)):"null")+"}";
  }
  return out+"]}";
}
}
