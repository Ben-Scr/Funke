#!/usr/bin/env python3
"""Prepare and export Fokus with the user's existing Funke source checkout and SDKs."""
from pathlib import Path
import argparse, json, os, shutil, subprocess, sys
ROOT = Path(__file__).resolve().parents[1]

def run(cmd, env=None):
    print('>', ' '.join(map(str,cmd)),flush=True)
    subprocess.run(list(map(str,cmd)),cwd=ROOT,env=env,check=True)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--engine-root', default=os.environ.get('FUNKE_ENGINE_ROOT'), help='Full Funke git checkout, with submodules and built CLI')
    p.add_argument('--funke',help='Path to a built funke executable')
    p.add_argument('--prepare-only',action='store_true',help='Copy engine assets and refresh project without exporting')
    p.add_argument('--regenerate-ui',action='store_true',help='Regenerate sprites and scene (requires Pillow)')
    a=p.parse_args()
    if not a.engine_root: p.error('Pass --engine-root or set FUNKE_ENGINE_ROOT.')
    engine=Path(a.engine_root).expanduser().resolve()
    if not (engine/'platforms/Funke.Platform.Android/Builder/build.py').is_file(): p.error('Full Funke source checkout with Android platform package required.')
    if a.funke: cli=Path(a.funke).expanduser().resolve()
    else:
        name='funke.exe' if os.name=='nt' else 'funke'
        candidates=list((engine/'bin').glob(f'Release-*/Funke-CLI/{name}'))+list((engine/'bin').glob(f'Dist-*/Funke-CLI/{name}'))
        if not candidates: p.error('No built Funke CLI found. Build Funke first or pass --funke.')
        cli=candidates[0]
    if not cli.is_file():p.error(f'CLI does not exist: {cli}')
    if not shutil.which('dotnet'):p.error('.NET 10 SDK is missing from PATH.')
    if not shutil.which('java'):p.error('JDK 17+ is missing from PATH.')
    env=os.environ.copy();env['FUNKE_ENGINE_ROOT']=str(engine)
    # The engine's default font and runtime assets belong to its own checkout, not this source archive.
    runtime=engine/'Funke-Runtime/FunkeAssets'
    if not runtime.is_dir():p.error(f'Missing runtime assets: {runtime}')
    shutil.copytree(runtime, ROOT/'FunkeAssets', dirs_exist_ok=True)
    if a.regenerate_ui:run([sys.executable,'Tools/gen_scene.py'],env)
    run([sys.executable,'Tests/validate_project.py'],env)
    run([cli,'info'],env)
    run([cli,'package','refresh'],env)
    run([cli,'assets','refresh'],env)
    run([cli,'validate'],env)
    run(['dotnet','run','--project','Tests/Fokus.Tests.csproj','-c','Release'],env)
    if a.prepare_only:return
    out=ROOT/'Builds/Android';out.mkdir(parents=True,exist_ok=True)
    # Optional production signing; passwords remain environment variables.
    profile=ROOT/'BuildProfiles/Android.build';saved=profile.read_bytes()
    config=json.loads(saved);opts=config.setdefault('platformOptions',{})
    if env.get('FOKUS_KEYSTORE'):
        for k in ('FOKUS_KEY_ALIAS','FOKUS_KEYSTORE_PASSWORD'):
            if not env.get(k):p.error(f'{k} must be set when FOKUS_KEYSTORE is set')
        opts.update(keystore=env['FOKUS_KEYSTORE'],keyAlias=env['FOKUS_KEY_ALIAS'],keystorePassword='env:FOKUS_KEYSTORE_PASSWORD')
        if env.get('FOKUS_KEY_PASSWORD'):opts['keyPassword']='env:FOKUS_KEY_PASSWORD'
    else:print('Note: without a keystore Funke debug-signs the APK for sideloading, not store release.')
    if env.get('FOKUS_ANDROID_BUNDLE')=='1':opts['appBundle']='true'
    try:
        profile.write_text(json.dumps(config,indent=2)+'\n',encoding='utf-8')
        run([cli,'build','--platform','Android','--release','--verbose','--output',out],env)
    finally:profile.write_bytes(saved)
    apk=out/'Fokus.apk'
    if not apk.is_file():raise RuntimeError('Build ended but expected APK is missing: '+str(apk))
    import zipfile
    with zipfile.ZipFile(apk) as z:
        names=z.namelist();assert 'AndroidManifest.xml' in names and any(n.endswith('/libmain.so') for n in names) and 'classes.dex' in names, 'Unexpected APK contents'
    print('APK:',apk)

if __name__=='__main__':main()
