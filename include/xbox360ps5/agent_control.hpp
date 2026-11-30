// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace xbox360ps5::agent {
using Clock=std::chrono::steady_clock;
inline uint64_t NowMs(){return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());}
inline std::string Json(std::string_view s) {
  std::string out="\"";
  constexpr char hex[]="0123456789abcdef";
  for(unsigned char c:s) {
    if(c=='"' || c=='\\') {out+='\\';out+=char(c);}
    else if(c<32) {out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}
    else out+=char(c);
  }
  return out+'"';
}
inline std::string Hex(uint64_t n,unsigned width=16) {
  constexpr char digits[]="0123456789ABCDEF";
  std::string s(width,'0');
  for(unsigned i=0;i<width;++i){s[width-1-i]=digits[n&15];n>>=4;}
  return s;
}
inline bool IsHex(std::string_view s,size_t length) {
  return s.size()==length && std::all_of(s.begin(),s.end(),[](char c){
    return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});
}
inline bool EqualSecret(std::string_view a,std::string_view b) {
  if(a.size()!=b.size())return false;
  unsigned diff=0;for(size_t i=0;i<a.size();++i)diff|=uint8_t(a[i])^uint8_t(b[i]);
  return diff==0;
}
inline bool Number(std::string_view s,uint32_t& result) {
  if(s.empty())return false;
  auto r=std::from_chars(s.data(),s.data()+s.size(),result);
  return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
struct Command {
  std::string id, op, target;
  uint32_t duration=0, buttons=0;
  uint64_t accepted_ms=0;
  bool Same(const Command& o)const {
    return id==o.id&&op==o.op&&target==o.target&&duration==o.duration&&buttons==o.buttons;
  }
};
struct Response {int status=200;std::string json;};
struct Artifact {std::string type;std::shared_ptr<const std::string> bytes;};
class Bus {
 public:
  static constexpr size_t kReceiptLimit=32,kArtifactLimit=4*1024*1024;
  // Set once before network thread creation. Key is never exported.
  bool Configure(std::string key,std::string session) {
    if(!IsHex(key,64)||!IsHex(session,32))return false;
    std::lock_guard lock(mutex_);
    if(!key_.empty())return false;
    key_=std::move(key);session_=std::move(session);return true;
  }
  bool Enabled() const {std::lock_guard lock(mutex_);return !key_.empty();}
  bool Authorized(std::string_view key)const {
    std::lock_guard lock(mutex_);
    return !key_.empty()&&EqualSecret(key,key_);
  }
  void Publish(std::string snapshot) {
    std::lock_guard lock(mutex_);
    if(key_.empty())return;
    snapshot_=std::move(snapshot);heartbeat_=NowMs();
  }
  std::string State() {
    std::lock_guard lock(mutex_);Expire();
    return "{\"schema\":1,\"session\":"+Json(session_)+
        ",\"heartbeat_age_ms\":"+(heartbeat_?std::to_string(NowMs()-heartbeat_):"null")+
        ",\"busy\":"+(active_?"true":"false")+
        ",\"capabilities\":[\"snapshot\",\"capture\",\"trace\",\"launch\",\"pulse\"],\"snapshot\":"+snapshot_+"}";
  }
  // Strict ASCII form values; no URL decoding or arbitrary path parameters.
  Response Submit(std::string_view body) {
    std::map<std::string,std::string> fields;
    if(body.empty()||body.size()>1024)return Error(400,"invalid body");
    while(!body.empty()) {
      auto amp=body.find('&');auto item=body.substr(0,amp);
      auto eq=item.find('=');
      if(eq==std::string_view::npos||!eq||!fields.emplace(std::string(item.substr(0,eq)),std::string(item.substr(eq+1))).second)
        return Error(400,"invalid or duplicate field");
      if(amp==std::string_view::npos)break;
      body.remove_prefix(amp+1);if(body.empty())return Error(400,"empty field");
    }
    for(const auto& [k,v]:fields)
      if(k!="session"&&k!="id"&&k!="op"&&k!="target"&&k!="duration_ms"&&k!="buttons")
        return Error(400,"unknown field");
    Command c;c.id=fields["id"];c.op=fields["op"];c.target=fields["target"];
    if(!IsHex(c.id,32))return Error(400,"id must be 32 hex characters");
    if(fields.count("duration_ms")&&!Number(fields["duration_ms"],c.duration))return Error(400,"duration_ms");
    if(fields.count("buttons")&&!Number(fields["buttons"],c.buttons))return Error(400,"buttons");
    if(c.op=="snapshot"||c.op=="capture") {
      if(!c.target.empty()||c.duration||c.buttons)return Error(400,"unexpected parameters");
    } else if(c.op=="trace") {
      if(c.duration<100||c.duration>5000||c.buttons||c.target.size()>80||
         !std::all_of(c.target.begin(),c.target.end(),[](char x){
           return (x>='A'&&x<='Z')||(x>='a'&&x<='z')||(x>='0'&&x<='9')||x=='_';}))
        return Error(400,"trace duration/filter");
    } else if(c.op=="launch") {
      if(!IsHex(c.target,16)||c.duration||c.buttons)return Error(400,"catalog id required");
    } else if(c.op=="pulse") {
      // Native DS button subset: no guide, system, touchpad, or arbitrary input.
      if(!c.target.empty()||!c.buttons||(c.buttons&~0xFCFEu)||c.duration<50||c.duration>1000)
        return Error(400,"pulse buttons/duration");
    } else return Error(400,"unknown operation");
    std::lock_guard lock(mutex_);Expire();
    if(key_.empty()||fields["session"]!=session_)return Error(409,"session changed");
    if(auto* old=Find(c.id)) {
      if(!old->command.Same(c))return Error(409,"request id reused");
      return {200,ReceiptJson(*old)};
    }
    if(active_)return Error(409,"another command active");
    c.accepted_ms=NowMs();
    if(receipts_.size()>=kReceiptLimit)receipts_.pop_front();
    receipts_.push_back({c,"queued","{}",0,0});
    active_=c.id;
    return {202,ReceiptJson(receipts_.back())};
  }
  std::optional<Command> Take() {
    std::lock_guard lock(mutex_);Expire();
    if(!active_)return {};
    auto* r=Find(*active_);
    if(!r||r->state!="queued")return {};
    r->state="executing";r->started=NowMs();return r->command;
  }
  bool Complete(std::string_view id,bool ok,std::string detail,
                std::string type={},std::string bytes={}) {
    std::lock_guard lock(mutex_);
    if(!active_||*active_!=id)return false;
    auto* r=Find(id);
    if(!r||r->state!="executing")return false;
    if(bytes.size()>kArtifactLimit) {ok=false;detail="{\"error\":\"artifact limit\"}";bytes.clear();}
    if(ok&&!bytes.empty()) {
      artifact_id_=std::string(id);artifact_={std::move(type),std::make_shared<const std::string>(std::move(bytes))};
    }
    r->state=ok?"completed":"rejected";r->detail=std::move(detail);r->finished=NowMs();
    active_.reset();return true;
  }
  Response Receipt(std::string_view id) {
    std::lock_guard lock(mutex_);Expire();
    auto* r=Find(id);return r?Response{200,ReceiptJson(*r)}:Error(404,"unknown receipt");
  }
  Artifact GetArtifact(std::string_view id) {
    std::lock_guard lock(mutex_);
    return artifact_id_==id?artifact_:Artifact{};
  }
 private:
  struct Record {Command command;std::string state,detail;uint64_t started,finished;};
  Record* Find(std::string_view id) {
    for(auto& r:receipts_)if(r.command.id==id)return &r;return nullptr;
  }
  void Expire() {
    if(!active_)return;
    auto* r=Find(*active_);
    if(r&&r->state=="queued"&&NowMs()-r->command.accepted_ms>=10000){
      r->state="expired";r->finished=NowMs();r->detail="{\"error\":\"owner did not take request\"}";active_.reset();
    }
  }
  std::string ReceiptJson(const Record& r)const {
    return "{\"schema\":1,\"session\":"+Json(session_)+",\"id\":"+Json(r.command.id)+
      ",\"op\":"+Json(r.command.op)+",\"state\":"+Json(r.state)+
      ",\"accepted_ms\":"+std::to_string(r.command.accepted_ms)+
      ",\"started_ms\":"+std::to_string(r.started)+",\"finished_ms\":"+std::to_string(r.finished)+
      ",\"artifact_available\":"+(artifact_id_==r.command.id?"true":"false")+
      ",\"detail\":"+r.detail+"}";
  }
  static Response Error(int status,std::string_view error) {
    return {status,"{\"error\":"+Json(error)+"}"};
  }
  mutable std::mutex mutex_;
  std::string key_,session_,snapshot_="{\"phase\":\"boot\"}";
  uint64_t heartbeat_=0;
  std::deque<Record> receipts_;
  std::optional<std::string> active_;
  std::string artifact_id_;
  Artifact artifact_;
};
inline Bus bus;
}
