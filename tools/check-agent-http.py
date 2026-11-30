"""Real TCP protocol test with a deliberately synthetic owner, not a PS5 game."""
import json, os, secrets, subprocess, tempfile, time, urllib.request, urllib.error
from pathlib import Path
root=Path(__file__).resolve().parents[1]
scratch=root/"build/reach-netlog-check"
scratch.mkdir(parents=True,exist_ok=True)
source=scratch/"agent-http-check.cpp"
source.write_text(r'''
#include "xbox360ps5/agent_control.hpp"
#include "xbox360ps5/web_settings.hpp"
#include <thread>
#include <chrono>
int main(int argc,char** argv){
  using namespace xbox360ps5;
  using namespace std::chrono_literals;
  if(argc!=3||!StartWebSettings(argv[1],argv[2],false))return 1;
  agent::bus.Publish("{\"phase\":\"fixture\"}");
  auto stop=agent::Clock::now()+30s;
  while(agent::Clock::now()<stop){
    if(auto cmd=agent::bus.Take()){
      std::this_thread::sleep_for(300ms);
      agent::bus.Complete(cmd->id,true,"{\"fixture\":true}",
                          "application/json","{\"fixture\":42}");
    }
    std::this_thread::sleep_for(10ms);
  }
}
''')
exe=scratch/"agent-http-check"
subprocess.run(["clang++-18","-std=c++20","-O1","-pthread","-DXBOX360PS5_REACH_TEST_TITLE=1",
    "-I"+str(root/"include"),str(source),str(root/"platform/ps5/web_settings.cpp"),"-o",str(exe)],check=True)
key=secrets.token_hex(32)
checks=0
def check(v,what):
    global checks
    if not v:raise AssertionError(what)
    checks+=1
with tempfile.TemporaryDirectory(prefix="agent-http-") as folder:
    # Fixture credential is not a console credential.
    proc=subprocess.Popen([str(exe),folder,key],stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    try:
        base=None
        def ask(path,body=None,auth=key,verb=None,url=None):
            req=urllib.request.Request((url or base)+path,data=body,method=verb)
            if auth is not None:req.add_header("X-Agent-Key",auth)
            try:
                with urllib.request.urlopen(req,timeout=2) as r:return r.status,r.read()
            except urllib.error.HTTPError as e:return e.code,e.read()
        for _ in range(20):
            for port in range(8368,8376):
                try:
                    url=f"http://127.0.0.1:{port}"
                    status,b=ask("/api/agent/state",url=url)
                    if status==200:
                        base=url;state=json.loads(b);break
                except OSError:pass
            if base:break
            time.sleep(.1)
        check(bool(base),"server started")
        check(state["snapshot"]["phase"]=="fixture" and state["schema"]==1 and len(state["session"])==32,"structured state")
        check(ask("/api/agent/state",auth=None)[0]==403,"missing key refused")
        check(json.loads(ask("/api/agent/state",auth=None)[1])["error"]=="agent authentication","valid auth error JSON")
        check(ask("/api/agent/state",auth="0"*64)[0]==403,"wrong key refused")
        check(ask("/api/agent/state?k="+key,auth=None)[0]==403,"query key refused")
        check(ask("/",auth=None)[0]==404 and ask("/api/state")[0]==404,"legacy API disabled")
        session=state["session"]
        def submit(op="snapshot",ident=None,sess=session,extra=""):
            ident=ident or secrets.token_hex(16)
            return ident,ask("/api/agent/request",f"session={sess}&id={ident}&op={op}{extra}".encode())
        ident,(status,body)=submit()
        check(status==202 and json.loads(body)["state"]=="queued","accepted not completed")
        _,(status,body)=submit(ident=ident)
        check(status==200 and json.loads(body)["id"]==ident,"idempotent retry")
        check(submit("capture",ident)[1][0]==409,"conflicting replay refused")
        check(submit()[1][0]==409,"one active request")
        check(submit(sess="0"*32)[1][0]==409,"stale session")
        for op,extra in [("trace","&duration_ms=6000"),("trace","&duration_ms=100&target=../x"),
                         ("pulse","&buttons=1048576&duration_ms=100"),("pulse","&buttons=8&duration_ms=1001"),
                         ("launch","&target=../file"),("snapshot","&target=x"),("snapshot","&id=other"),
                         ("snapshot","&extra=1"),("shell","")]:
            check(submit(op,extra=extra)[1][0]==400,"reject "+op+extra)
        end=time.monotonic()+5
        while time.monotonic()<end:
            status,b=ask("/api/agent/receipt?id="+ident)
            receipt=json.loads(b)
            if receipt["state"]=="completed":break
            time.sleep(.02)
        check(receipt["state"]=="completed" and receipt["artifact_available"],"owner completion receipt")
        check(receipt["finished_ms"]>=receipt["started_ms"]>=receipt["accepted_ms"],"receipt timing")
        check(ask("/api/agent/artifact?id="+ident)==(200,b'{"fixture":42}'),"artifact exact bytes")
        check(ask("/api/agent/artifact?id="+"f"*32)[0]==404,"unknown artifact")
        check(ask("/api/agent/receipt?id="+"f"*32)[0]==404,"unknown receipt")
        next_id,(status,_)=submit("trace",extra="&duration_ms=100&target=NtReadFile")
        check(status==202,"valid targeted trace")
        end=time.monotonic()+5
        while time.monotonic()<end:
            r=json.loads(ask("/api/agent/receipt?id="+next_id)[1])
            if r["state"]=="completed":break
            time.sleep(.02)
        check(r["state"]=="completed","second command complete")
        check(ask("/api/agent/artifact?id="+ident)[0]==404,"bounded artifact eviction")
        check(not json.loads(ask("/api/agent/receipt?id="+ident)[1])["artifact_available"],"eviction disclosed")
        print(f"PASS: {checks} actual HTTP checks (synthetic command owner)")
    finally:
        proc.terminate();proc.wait(timeout=5)
