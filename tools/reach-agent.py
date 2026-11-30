#!/usr/bin/env python3
"""Bounded LAN client for the isolated PS5X360-Reach title (no remote shell)."""
import argparse, ftplib, json, os, secrets, time, urllib.request, urllib.error
from pathlib import Path
TITLE="PPSA50012"
MAX_ARTIFACT=4*1024*1024
def request(base,path,key,body=None):
    req=urllib.request.Request(base+path,data=body)
    if key:req.add_header("X-Agent-Key",key)
    try:
        with urllib.request.urlopen(req,timeout=4) as r:
            b=r.read(MAX_ARTIFACT+1)
            if len(b)>MAX_ARTIFACT:raise RuntimeError("response exceeds limit")
            return r.status,r.headers.get_content_type(),b
    except urllib.error.HTTPError as e:
        return e.code,e.headers.get_content_type(),e.read(8192)
def checked(r):
    code,kind,b=r
    if code not in (200,202):raise RuntimeError(f"HTTP {code}: "+b.decode(errors="replace"))
    return json.loads(b)
def console(host):
    url=f"http://{host}:10101/api/v1/games/info"
    req=urllib.request.Request(url,data=json.dumps({"title_id":TITLE}).encode(),
                               headers={"Content-Type":"application/json"})
    with urllib.request.urlopen(req,timeout=5) as res:info=json.load(res)
    out={"shadowmount":{k:info.get(k) for k in ("status","title_id","installed","mounted","last_access_time","source_available")},
         "runtime_api":"not inferred from mount state"}
    f=ftplib.FTP()
    try:
        f.connect(host,2121,timeout=5);f.login();f.cwd(f"/data/homebrew/{TITLE}/logs")
        rows=[];f.retrlines("LIST",rows.append)
        out["log_directory"]=rows
    except Exception as e:out["log_error"]=str(e)
    finally:f.close()
    return out
def read_key(path):
    key=os.environ.get("PS5_REACH_AGENT_KEY","")
    if not key and path:key=Path(path).read_text().strip()
    if len(key)!=64 or any(c not in "0123456789abcdefABCDEF" for c in key):
        raise RuntimeError("Set PS5_REACH_AGENT_KEY_FILE or --key-file (64 hex characters)")
    return key
def discover(host,key,port):
    for p in [port] if port else range(8368,8376):
        base=f"http://{host}:{p}"
        try:
            s=checked(request(base,"/api/agent/state",key))
            if s["schema"]==1 and s["snapshot"].get("ps5_title_id")==TITLE:return base,s
        except (OSError,RuntimeError,ValueError,KeyError):pass
    raise RuntimeError("Reach agent API unavailable; open the experimental title or check its opt-in credential")
def artifact(base,key,receipt,dest):
    if not receipt.get("artifact_available"):return None
    status,kind,b=request(base,"/api/agent/artifact?id="+receipt["id"],key)
    if status!=200:raise RuntimeError("Artifact unavailable")
    if kind=="image/png":
        if not b.startswith(b"\x89PNG\r\n\x1a\n"):raise RuntimeError("Invalid PNG")
    elif kind=="application/json":json.loads(b)
    else:raise RuntimeError("Unexpected artifact type")
    target=Path(dest)
    target.parent.mkdir(parents=True,exist_ok=True)
    # Never silently overwrite existing research evidence.
    with target.open("xb") as f:f.write(b)
    return {"path":str(target),"bytes":len(b),"content_type":kind}
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--host",required=True)
    p.add_argument("--port",type=int)
    p.add_argument("--key-file",default=os.environ.get("PS5_REACH_AGENT_KEY_FILE"))
    p.add_argument("--timeout",type=float,default=20)
    sub=p.add_subparsers(dest="op",required=True)
    sub.add_parser("console")
    sub.add_parser("state")
    for op in ("snapshot","capture","trace"):
        s=sub.add_parser(op);s.add_argument("--out",required=True)
        if op=="trace":
            s.add_argument("--duration-ms",type=int,default=1000);s.add_argument("--export",default="")
    s=sub.add_parser("launch");s.add_argument("catalog_id")
    s=sub.add_parser("pulse");s.add_argument("button",choices=["up","down","left","right","a","b","x","y","start","lb","rb","ls","rs"])
    s.add_argument("--duration-ms",type=int,default=150)
    args=p.parse_args()
    if args.op=="console":
        print(json.dumps(console(args.host),indent=2));return
    key=read_key(args.key_file)
    base,state=discover(args.host,key,args.port)
    if args.op=="state":print(json.dumps(state,indent=2));return
    if state.get("heartbeat_age_ms") is None or state["heartbeat_age_ms"]>3000:
        raise RuntimeError("Frontend heartbeat stale; not submitting command")
    ident=secrets.token_hex(16)
    fields={"session":state["session"],"id":ident,"op":args.op}
    if args.op=="launch":
        if state["snapshot"].get("phase")!="launcher":raise RuntimeError("Not at launcher")
        if not any(x["id"]==args.catalog_id for x in state["snapshot"].get("catalog",[])):raise RuntimeError("Unknown catalog id")
        fields["target"]=args.catalog_id
    elif args.op=="trace":
        fields["duration_ms"]=str(args.duration_ms)
        if args.export:fields["target"]=args.export
    elif args.op=="pulse":
        values={"up":0x10,"down":0x40,"left":0x80,"right":0x20,"a":0x4000,"b":0x2000,
                "x":0x8000,"y":0x1000,"start":8,"lb":0x400,"rb":0x800,"ls":2,"rs":4}
        fields.update(buttons=str(values[args.button]),duration_ms=str(args.duration_ms))
    # The server accepts only the restricted ASCII form. No arbitrary path.
    body="&".join(f"{k}={v}" for k,v in fields.items()).encode("ascii")
    print(json.dumps({"submitting":ident,"session":state["session"],"op":args.op}),flush=True)
    receipt=checked(request(base,"/api/agent/request",key,body))
    deadline=time.monotonic()+max(1,min(args.timeout,120))
    while receipt["state"] in ("queued","executing") and time.monotonic()<deadline:
        time.sleep(.25)
        receipt=checked(request(base,"/api/agent/receipt?id="+ident,key))
        if receipt["session"]!=state["session"]:raise RuntimeError("Session changed; outcome unknown")
    result={"receipt":receipt}
    if receipt["state"]=="completed" and hasattr(args,"out"):
        result["artifact"]=artifact(base,key,receipt,args.out)
    print(json.dumps(result,indent=2))
    if receipt["state"]!="completed":raise SystemExit(2)
if __name__=="__main__":main()
