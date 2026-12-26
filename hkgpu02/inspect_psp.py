#!/usr/bin/env python3
"""Inspect pinned PSP donor files on a read-only mount; output metadata only."""
import json, hashlib, plistlib, subprocess, os, sys
from pathlib import Path

def sha(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda:f.read(1024*1024),b''):h.update(block)
    return h.hexdigest()

def command(*args):
    p=subprocess.run(args,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    return {"exit":p.returncode,"text":p.stdout.strip()}

def macho(path):
    if not path.is_file():return False
    with path.open('rb') as f:
        return f.read(4) in (b'\xcf\xfa\xed\xfe',b'\xce\xfa\xed\xfe',b'\xfe\xed\xfa\xcf',b'\xfe\xed\xfa\xce',b'\xca\xfe\xba\xbe',b'\xbe\xba\xfe\xca',b'\xca\xfe\xba\xbf',b'\xbf\xba\xfe\xca')

def describe(path,root):
    d={"path":str(path.relative_to(root)),"sha256":sha(path),"bytes":path.stat().st_size}
    d["architectures"]=command("/usr/bin/lipo","-archs",str(path))
    if "x86_64" in d["architectures"]["text"]:
        d["load_libraries"]=command("/usr/bin/otool","-arch","x86_64","-L",str(path))
        d["uuids"]=command("/usr/bin/dwarfdump","--uuid",str(path))
        sym=command("/usr/bin/nm","-arch","x86_64","-gU",str(path))
        d["exported_symbol_count"]=len(sym["text"].splitlines()) if sym["exit"]==0 else None
        d["interesting_symbols"]=[line for line in sym["text"].splitlines() if any(w in line.lower() for w in ("mtl","metal","iosurface","framebuffer","accelerator","argbuf"))][:70] if sym["exit"]==0 else []
    return d

def bundle_plists(path,root):
    result=[]
    if not path.is_dir():return result
    for p in sorted(path.rglob("Info.plist")):
        if p.is_symlink():continue
        try:
            info=plistlib.loads(p.read_bytes())
            result.append({"path":str(p.relative_to(root)),"CFBundleIdentifier":info.get("CFBundleIdentifier"),"CFBundleVersion":info.get("CFBundleVersion"),"CFBundleExecutable":info.get("CFBundleExecutable"),"OSBundleLibraries":info.get("OSBundleLibraries"),"IOKitPersonalities":{name:{k:v for k,v in val.items() if k in ("IOPCIMatch","IOPCIPrimaryMatch","IOPCIClassMatch","IONameMatch","IOClass","IOProviderClass")} for name,val in info.get("IOKitPersonalities",{}).items() if isinstance(val,dict)}})
        except (ValueError, OSError,plistlib.InvalidFileException) as e:
            result.append({"path":str(p.relative_to(root)),"error":str(e)})
    return result

def run(profile_path,root,output):
    profile=json.loads(profile_path.read_text())
    expected="1c290781bc726759ff37a110ffcb7182a6c6fd3d8ebce112d134d482c8de52a3"
    assert profile["psp_sha256"]==expected
    unique={e["support_package_relative_path"]:e for e in profile["entries"]}
    references=["11.7.10/System/Library/Extensions/AppleIntelHD4000GraphicsMTLDriver.bundle","11.7.10-23.4/System/Library/Extensions/AppleIntelFramebufferCapri.kext","11.7.10-23.4/System/Library/Extensions/AppleIntelHD4000Graphics.kext"]
    results=[];missing=[]
    for relative in sorted(set(unique)|set(references)):
        p=root/relative
        if not p.exists():
            missing.append(relative);continue
        if not p.resolve().is_relative_to(root.resolve()):raise ValueError("donor path escape")
        files=[p] if p.is_file() else [f for f in p.rglob("*") if f.is_file() and not f.is_symlink() and f.resolve().is_relative_to(root.resolve())]
        machos=[describe(f,root) for f in sorted(files) if macho(f)]
        record={"source":relative,"target":unique.get(relative,{}).get("destination"),"kind":"Haswell profile" if relative in unique else "Ivy Bridge baseline only","file_count":len(files),"machos":machos,"bundle_plists":bundle_plists(p,root)}
        if p.is_file():record["sha256"]=sha(p)
        results.append(record)
        print(relative, "OK", "Mach-O",len(machos),flush=True)
    report={"status":"DONOR INVENTORY ONLY; NO INSTALL","psp_sha256":expected,"profile_entries":len(profile["entries"]),"unique_sources":len(unique),"missing":missing,"results":results}
    output.write_text(json.dumps(report,indent=2,default=str)+"\n")
    print("HKGPU02 inventory",len(results),"missing",len(missing),flush=True)
    if missing:raise SystemExit(2)

if __name__=="__main__":
    if len(sys.argv)!=4:raise SystemExit("usage: inspect_psp.py profile.json mounted_root report.json")
    run(*map(Path,sys.argv[1:]))
