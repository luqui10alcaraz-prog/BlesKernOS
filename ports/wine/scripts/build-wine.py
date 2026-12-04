#!/usr/bin/env python3
"""Descarga verificada, configure auditado y build i386 separado de Wine 11.0.
El sysroot/toolchain del host queda identificado en el manifiesto; no se afirma
reproducibilidad bit a bit entre hosts distintos. No instala nada en el host.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import urllib.request
from startup_phase_diagnostics import PHASE_BUILD, PHASE_MODULES
from toolchain32 import prepare

ROOT=Path(__file__).resolve().parents[3]
STARTUP_MODULES=('programs/services/services.exe.so', 'programs/wineboot/wineboot.exe.so')
LEGACY_GRAPHICS_EXCLUDED=('d2d1', 'd3d10', 'd3d10_1', 'd3d10core', 'd3d11', 'dxgi')

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--work',type=Path,required=True,help='directorio nuevo, sin espacios (requisito de Wine)')
    p.add_argument('--archive',type=Path)
    p.add_argument('--configure-only',action='store_true')
    scope=p.add_mutually_exclusive_group()
    scope.add_argument('--ntdll-only',action='store_true',help='reconstruye solo ntdll.so, sin requerir desarrollo X11/FreeType/Fontconfig')
    scope.add_argument('--startup-modules-only',action='store_true',help='compila services y wineboot para una comparación de arranque')
    scope.add_argument('--wineserver-only',action='store_true',help='build only wineserver for a reopening comparison')
    scope.add_argument('--startup-phase-diagnostics',action='store_true',
                       help='build the modules that trace Classic PE loading and desktop startup')
    p.add_argument('--profile',choices=('full','classic','core'),default='full')
    p.add_argument('--optimization',choices=('O2','Os'),default='O2',
                   help='optimization level for Wine C and C++ sources on i386')
    p.add_argument('--eventlog-demand',action='store_true',
                   help='experimentally use demand start for EventLog when creating a Core or Classic prefix')
    p.add_argument('--startup-timings',action='store_true',
                   help='build sparse Wine boot and SCM markers for WINEDEBUG=+timestamp,+wine_startup')
    p.add_argument('--prepared-startup',action='store_true',
                   help='build the experimental Classic WineBoot path for a staged, already configured prefix')
    p.add_argument('--loader-timings',action='store_true',
                   help='build sparse ntdll loader markers for WINEDEBUG=+timestamp,+wine_startup')
    p.add_argument('--scm-blocking-wait',action='store_true',
                   help='test a blocking SCM startup lock instead of polling every 10 ms')
    p.add_argument('--legacy-graphics',action='store_true',
                   help='exclude Direct2D, D3D10/11 and DXGI from a Classic or Core build')
    p.add_argument('--server-reuse',action='store_true',
                   help='test retaining an idle Classic or Core wineserver for 60 seconds')
    p.add_argument('--jobs',type=int,default=2)
    p.add_argument('--memory-pic',action='store_true',help='experimental i386 PIC DLL build; requires guest memory/compatibility validation')
    p.add_argument('--sanitize-build-paths',action='store_true',
                   help='map the local build root to /usr/src/wine in compiler-generated file names')
    args=p.parse_args();work=args.work.resolve()
    if args.ntdll_only and args.profile != 'full':
        p.error('--ntdll-only does not build the profile-specific startup modules')
    if args.startup_phase_diagnostics and args.profile != 'classic':
        p.error('--startup-phase-diagnostics requires --profile classic')
    if (args.ntdll_only or args.wineserver_only or args.startup_phase_diagnostics) and (args.startup_timings or args.scm_blocking_wait):
        p.error('startup timing and SCM options require wineboot and services')
    if args.prepared_startup and (args.profile != 'classic' or args.ntdll_only or args.wineserver_only or args.startup_phase_diagnostics):
        p.error('--prepared-startup requires a Classic build with WineBoot')
    if (args.startup_modules_only or args.wineserver_only) and args.loader_timings:
        p.error('loader timing requires an ntdll build')
    if args.eventlog_demand and (args.profile=='full' or args.startup_modules_only or args.ntdll_only or args.wineserver_only or args.startup_phase_diagnostics):
        p.error('--eventlog-demand requires a Core or Classic runtime build with wine.inf')
    if args.legacy_graphics and (args.profile=='full' or args.startup_modules_only or args.wineserver_only):
        p.error('--legacy-graphics requires a Classic or Core runtime build')
    if args.server_reuse and (args.profile=='full' or args.startup_modules_only or args.startup_phase_diagnostics):
        p.error('--server-reuse requires a Classic or Core wineserver build')
    if ' ' in str(work):p.error('Wine requiere una ruta de build sin espacios')
    if work.exists() and any(work.iterdir()):p.error('usar un directorio nuevo')
    config=json.loads((ROOT/'ports/wine/versions/wine-11.0.json').read_text())
    work.mkdir(parents=True,exist_ok=True)
    archive=args.archive.resolve() if args.archive else work/'source.tar.gz'
    if not args.archive:urllib.request.urlretrieve(config['source_url'],archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest()!=config['source_sha256']:
        raise RuntimeError('SHA256 de Wine no coincide')
    with tarfile.open(archive) as tar:tar.extractall(work,filter='data')
    src=work/config['source_directory'];obj=work/'obj';obj.mkdir()
    patches=[]
    selected_patches=list(config.get('patches',[]))
    disabled_modules=[]
    if args.profile in ('core','classic'):
        selected_patches.extend(('patches/0010-classic-omit-bluetooth-startup.patch',
                                 'patches/0011-classic-drop-bluetooth-inf-source.patch',
                                 'patches/0012-classic-omit-xdg-menu-refresh.patch'))
        disabled_modules.append('winebth.sys')
        if not args.startup_modules_only:
            graphics_pattern=r'd3d12(?:core)?|d3dx(?:10|11)_\d+'
            if args.profile == 'core':
                graphics_pattern+=r'|d3dx9_\d+'
            disabled_modules.extend(sorted(path.name for path in (src/'dlls').iterdir()
                                           if re.fullmatch(graphics_pattern,path.name) and
                                           (path/'Makefile.in').is_file()))
    if args.legacy_graphics:
        disabled_modules.extend(LEGACY_GRAPHICS_EXCLUDED)
    profile_options=['--disable-'+re.sub(r'[._]','-',name) for name in disabled_modules]
    if args.eventlog_demand:selected_patches.append('patches/0013-classic-eventlog-demand.patch')
    if args.startup_timings or args.prepared_startup:
        selected_patches.extend(('patches/0015-startup-timings.patch',
                                 'patches/0019-wineboot-phase-detail.patch'))
    if args.prepared_startup:selected_patches.append('patches/0020-classic-prepared-startup.patch')
    if args.scm_blocking_wait:selected_patches.append('patches/0016-scm-blocking-startup-wait.patch')
    if args.server_reuse:selected_patches.append('patches/0017-classic-wineserver-idle-window.patch')
    if args.loader_timings or args.startup_phase_diagnostics:
        selected_patches.append('patches/0018-loader-startup-timings.patch')
    if args.startup_phase_diagnostics:
        selected_patches.append('patches/0021-startup-desktop-phase-timings.patch')
    if args.memory_pic:selected_patches.append('patches/0008-i386-pic-memory.patch')
    for relative in selected_patches:
        patch=ROOT/'ports/wine'/relative
        subprocess.run(['patch','--batch','--forward','-p1','-i',str(patch)],cwd=src,check=True)
        patches.append({'file':relative,'sha256':hashlib.sha256(patch.read_bytes()).hexdigest()})
    help_text=subprocess.check_output(['sh',src/'configure','--help'],text=True)
    (work/'configure-help.txt').write_text(help_text)
    for arg in config['configure_args']:
        option=arg.split('=')[0]
        # --with-PACKAGE es el inverso documentado de --without-PACKAGE.
        if option not in help_text and option.replace('--with-','--without-') not in help_text:
            raise RuntimeError(f'opcion no documentada por este configure: {arg}')
    env=os.environ.copy()
    prepare(work,env)
    cpu_flags=f'-{args.optimization} -march=pentium3 -mfpmath=387'
    if args.sanitize_build_paths:
        cpu_flags += f' -ffile-prefix-map={work}=/usr/src/wine'
    env.update(CC='gcc -m32',CXX='g++ -m32',LD='ld -m elf_i386',
        CFLAGS=cpu_flags,CXXFLAGS=cpu_flags,
        PKG_CONFIG_LIBDIR='/usr/lib/i386-linux-gnu/pkgconfig:/usr/lib32/pkgconfig:/usr/share/pkgconfig')
    oss_headers=work/'oss-headers'
    oss_headers.symlink_to(ROOT/'ports/wine/audio/include',target_is_directory=True)
    env['CPPFLAGS']='-I'+str(oss_headers)+' '+env.get('CPPFLAGS','')
    configure_args=list(config['configure_args'])
    configure_args.extend(profile_options)
    if args.ntdll_only:
        configure_args=[a for a in configure_args if a not in ('--with-x','--with-freetype','--with-fontconfig')]
        configure_args+=['--without-x','--without-freetype','--without-fontconfig']
    command=['sh',str(src/'configure'),*configure_args]
    manifest={'source':config,'configure':command,'environment':{k:env[k] for k in ['CC','CXX','LD','CFLAGS','CXXFLAGS','CPPFLAGS','PKG_CONFIG_LIBDIR']},
        'compiler':subprocess.check_output(['gcc','--version'],text=True).splitlines()[0],
        'guest_result':'NOT YET TESTED','patches':patches,'memory_pic':args.memory_pic,
        'profile':args.profile,'profile_options':profile_options,'disabled_modules':disabled_modules,
        'sanitize_build_paths':args.sanitize_build_paths,
        'toolchain32':'as --32; ld -m elf_i386; PATH scoped to this build'}
    manifest['environment']['LDFLAGS']=env.get('LDFLAGS','')
    manifest['environment']['LIBRARY_PATH']=env.get('LIBRARY_PATH','')
    if args.prepared_startup:manifest['prepared_startup']=True
    if args.ntdll_only:manifest['build_scope']='ntdll.so only; existing graphics modules retained'
    if args.startup_modules_only:manifest['build_scope']='services.exe.so and wineboot.exe.so only'
    if args.wineserver_only:manifest['build_scope']='wineserver only'
    if args.startup_phase_diagnostics:manifest['build_scope']='Classic process, desktop and Notepad phase diagnostics'
    with (work/'configure.log').open('w') as log:
        result=subprocess.run(command,cwd=obj,env=env,stdout=log,stderr=subprocess.STDOUT)
    manifest['configure_exit']=result.returncode
    (work/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    if result.returncode:raise SystemExit(f'configure fallo; ver {work}/configure.log')
    if profile_options:
        with (obj/'Makefile').open() as makefile:
            disabled=next(line.split('=',1)[1].split() for line in makefile
                          if line.startswith('DISABLED_SUBDIRS ='))
        missing=sorted({'dlls/'+name for name in disabled_modules}-set(disabled))
        if missing:
            raise SystemExit('configure no deshabilitó: '+', '.join(missing))
    if args.memory_pic and not args.ntdll_only and '#define SONAME_LIBGL ' not in (obj/'include/config.h').read_text():
        raise SystemExit('PIC build requires the existing OpenGL backend; provide i386 libGL development linking files')
    if args.configure_only:return
    if args.wineserver_only:
        server='server/wineserver'
        command=['make',f'-j{args.jobs}',server]
        with (work/'build.log').open('w') as log:
            subprocess.run(command,cwd=obj,env=env,check=True,stdout=log,stderr=log)
        manifest.update(build='wineserver completed',build_commands=[command],
                        wineserver_sha256=hashlib.sha256((obj/server).read_bytes()).hexdigest())
        (work/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
        return
    if args.startup_modules_only or args.startup_phase_diagnostics:
        modules=PHASE_MODULES if args.startup_phase_diagnostics else STARTUP_MODULES
        command=['make',f'-j{args.jobs}',*modules]
        with (work/'build.log').open('w') as log:
            subprocess.run(command,cwd=obj,env=env,check=True,stdout=log,stderr=log)
        build_result=PHASE_BUILD if args.startup_phase_diagnostics else 'startup modules completed'
        manifest.update(build=build_result,build_commands=[command],
                        startup_modules={name:hashlib.sha256((obj/name).read_bytes()).hexdigest()
                                         for name in modules})
        (work/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
        return
    if args.ntdll_only:
        commands=[['make',f'-j{args.jobs}','dlls/ntdll/ntdll.so'],
            ['make','-W','dlls/ntdll/unix/env.o','LDFLAGS=-Wl,-rpath,/WINEGATE/lib','dlls/ntdll/ntdll.so']]
        for command in commands:
            with (work/'build.log').open('a') as log:
                subprocess.run(command,cwd=obj,env=env,check=True,stdout=log,stderr=subprocess.STDOUT)
        library=obj/'dlls/ntdll/ntdll.so'
        manifest.update(build='ntdll module completed',build_commands=commands,
            module_sha256=hashlib.sha256(library.read_bytes()).hexdigest())
        (work/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
        print(f'ntdll.so reconstruido: {library}')
        return
    if profile_options and '#define SONAME_LIBGL ' not in (obj/'include/config.h').read_text():
        raise SystemExit('reduced runtime builds require the existing i386 OpenGL backend')
    for command in [['make',f'-j{args.jobs}'],['make',f'DESTDIR={work / "stage"}','install']]:
        with (work/'build.log').open('a') as log:
            subprocess.run(command,cwd=obj,env=env,check=True,stdout=log,stderr=subprocess.STDOUT)
    manifest['build']='completed; dependencias de runtime externas aun requieren empaquetado'
    (work/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
if __name__=='__main__':main()
