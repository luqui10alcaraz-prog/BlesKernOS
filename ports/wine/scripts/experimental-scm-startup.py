#!/usr/bin/env python3
"""Build an isolated Wine SCM autostart lock experiment against an exact Full PIC reference."""
import argparse
import difflib
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from bfs4_update import Editor
import bfs4

MODULE="programs/services/services.exe.so"
DEST="/OPT/WINE/LIB/WINE/I386-UNIX/SERVICES.EXE.SO"

def sha(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda:f.read(1024*1024),b""):h.update(block)
    return h.hexdigest()

def changed_source(text):
    start=text.index("static void scmdatabase_autostart_services(")
    end=text.index("static void scmdatabase_wait_terminate(",start)
    body=text[start:end]
    def once(old,new):
        nonlocal body
        if body.count(old)!=1:raise ValueError("unexpected SCM source anchor")
        body=body.replace(old,new)
    once("    scmdatabase_lock_startup(db, INFINITE);\n\n    for (i = 0; i < size; i++)",
         "    for (i = 0; i < size; i++)")
    once("        err = service_start(service, 0, NULL);",
         "        /* Experimental: keep starts serialized but allow RPC callers\n"
         "         * between auto-start entries instead of locking the whole list. */\n"
         "        scmdatabase_lock_startup(db, INFINITE);\n"
         "        err = service_start(service, 0, NULL);\n"
         "        scmdatabase_unlock_startup(db);")
    once("        release_service(service);\n    }\n\n    scmdatabase_unlock_startup(db);",
         "        release_service(service);\n"
         "        /* Existing contended StartService callers poll every 10 ms. */\n"
         "        if (i + 1 < size) Sleep(10);\n    }")
    return text[:start]+body+text[end:]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--work",type=Path,required=True)
    p.add_argument("--package-module",type=Path,required=True)
    p.add_argument("--base",type=Path,required=True)
    p.add_argument("--expected-module-sha256",required=True)
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    work=a.work.resolve(strict=True);obj=work/"obj"
    src=work/"wine-wine-11.0/programs/services/services.c"
    raw=obj/MODULE
    package=a.package_module.resolve(strict=True)
    base=a.base.resolve(strict=True)
    out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
    incomplete=out/"INCOMPLETE";incomplete.touch()
    old_source=sha(src);old_raw=sha(raw);old_base=sha(base)
    if sha(package)!=a.expected_module_sha256:raise ValueError("package reference mismatch")
    env=os.environ.copy()
    manifest=json.loads((work/"manifest.json").read_text())
    if manifest["profile"]!="full" or not manifest["memory_pic"]:raise ValueError("Full PIC required")
    env.update(manifest["environment"])
    env["PATH"]=str(work/"toolchain32")+os.pathsep+env["PATH"]
    text=src.read_text()
    candidate=changed_source(text)
    patch="".join(difflib.unified_diff(text.splitlines(True),candidate.splitlines(True),
                   fromfile="a/programs/services/services.c",tofile="b/programs/services/services.c"))
    (out/"autostart-lock.patch").write_text(patch)
    dry=subprocess.check_output(["make","-n","-W",str(src),MODULE],cwd=obj,env=env,text=True)
    cmds=[shlex.split(line) for line in dry.replace("\\\n"," ").splitlines() if line.strip()]
    if len(cmds)!=2 or cmds[0][0]!="gcc" or cmds[1][0]!="tools/winegcc/winegcc":
        raise ValueError("unexpected compile/link plan")
    original_object="programs/services/services.o"
    def substitute(cmd,replacements):
        for k in replacements:
            if cmd.count(k)!=1:raise ValueError("ambiguous command argument "+k)
        return [replacements.get(x,x) for x in cmd]
    with tempfile.TemporaryDirectory(prefix="bk-scm-build-") as tmp:
        tmp=Path(tmp)
        repacked=tmp/"reference.so"
        shutil.copy2(raw,repacked)
        subprocess.run(["patchelf","--add-rpath","/WINEGATE/lib",str(repacked)],check=True)
        if sha(repacked)!=sha(package):raise ValueError("existing build cannot reproduce reference package")
        def build(label,source):
            d=tmp/label;d.mkdir()
            o=d/"services.o";module=d/"services.exe.so"
            compile=substitute(cmds[0],{original_object:str(o),str(src):str(source)})
            link=substitute(cmds[1],{original_object:str(o),MODULE:str(module)})
            with (out/(label+"-build.log")).open("w") as log:
                for cmd in (compile,link):
                    subprocess.run(cmd,cwd=obj,env=env,stdout=log,stderr=log,check=True)
            subprocess.run(["patchelf","--add-rpath","/WINEGATE/lib",str(module)],check=True)
            return module
        control=build("control",src)
        if sha(control)!=sha(package):
            raise ValueError("recompiled control does not match exact reference: "+sha(control))
        source=tmp/"services.c"
        source.write_text('#line 1 "'+str(src)+'"\n'+candidate)
        mod=build("candidate",source)
        spec=importlib.util.spec_from_file_location("classic_audit",HERE/"classic-audit.py")
        audit=importlib.util.module_from_spec(spec);spec.loader.exec_module(audit)
        before,after=map(audit.binary_info,(package.read_bytes(),mod.read_bytes()))
        for info in (before,after):
            if info.get("format")!="ELF32" or info.get("machine")!=3 or not info.get("wine_builtin"):
                raise ValueError("not an i386 Wine builtin")
        for key in ("needed","interpreter"):
            if before.get(key)!=after.get(key):raise ValueError("ELF dependency change "+key)
        for key in ("imports","delay_imports","forwarders"):
            if before["wine_builtin"][key]!=after["wine_builtin"][key]:
                raise ValueError("Windows dependency change "+key)
        shutil.copy2(mod,out/"services.exe.so")
    image=out/"test.img"
    shutil.copyfile(base,image)
    editor=Editor(image)
    try:
        if hashlib.sha256(editor.contents(DEST)).hexdigest()!=sha(package):
            raise ValueError("base image services module mismatch")
        editor.update(DEST,(out/"services.exe.so").read_bytes())
        editor.finish()
    finally:
        editor.fd.close()
    bfs4.check(image)
    if sha(src)!=old_source or sha(raw)!=old_raw or sha(base)!=old_base:
        raise ValueError("reference source, module or base changed")
    result={"base_sha256":old_base,"control_module_sha256":sha(package),
            "candidate_module_sha256":sha(out/"services.exe.so"),"candidate_image_sha256":sha(image),
            "patch_sha256":sha(out/"autostart-lock.patch"),"source_sha256":old_source,
            "scope":"one Wine module; no services removed; serialized starts, external requests may interleave",
            "guest_result":"NOT TESTED"}
    (out/"artifacts.json").write_text(json.dumps(result,indent=2)+"\n")
    incomplete.unlink()
    print(json.dumps(result,indent=2))

if __name__=="__main__":main()
