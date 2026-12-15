"""First-use glyph spike with glyph prewarming off/on (EDT-043). See README.md.

  python GlyphPrewarm.py setup  --out <dir> [--runtime <Funke-Runtime folder>] [--name A]
  python GlyphPrewarm.py matrix --out <dir> --binaries A,B --rounds 5
  python GlyphPrewarm.py analyze --out <dir>
"""
import argparse, csv, glob, json, os, pathlib, shutil, statistics, subprocess, sys, time

REPO = pathlib.Path(__file__).resolve().parents[3]
TEXTS = {
    'en': 'The quick brown fox jumps over the lazy dog while five boxing wizards jump quickly.',
    'pl': 'Zażółć gęślą jaźń. Pchnąć w tę łódź jeża lub ośm skrzyń fig. Źdźbło trawy łączy się z mgłą o świcie.',
    'ru': 'Съешь же ещё этих мягких французских булок да выпей чаю. Широкая электрификация южных губерний даст мощный толчок подъёму сельского хозяйства.',
    'ja': 'いろはにほへと ちりぬるを わかよたれそ つねならむ うゐのおくやま けふこえて あさきゆめみし ゑひもせす。東京の空は今日も青く、新しい冒険が始まる。私たちは山を越えて海へ向かう旅に出た。',
    'ar': 'نص حكيم له سر قاطع وذو شأن عظيم مكتوب على ثوب أخضر ومغلف بجلد أزرق.',
}
# Local system fonts as fallbacks (never shipped): CJK + Cyrillic, then Arabic.
FALLBACKS = [('CjkLocal.ttf', 'C:/Windows/Fonts/msyh.ttc', '9000000000000000001'),
             ('ArabicLocal.ttf', 'C:/Windows/Fonts/arial.ttf', '9000000000000000002')]
RUNTIME_FILES = ['Funke-Engine.dll', 'Funke-ScriptCore.deps.json', 'Funke-ScriptCore.dll',
                 'Funke-ScriptCore.runtimeconfig.json', 'FunkeAssets', 'SDL3.dll', 'Tracy.dll', 'nethost.dll']
LANGS = ['pl', 'ru', 'ja', 'ar']


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding='utf-8')


def setup(out, runtime, name):
    project = out / 'Project'
    if not (project / 'project.json').exists():
        write_json(project / 'project.json', {
            'projectFormatVersion': 3, 'engineVersion': '2026.1.0-beta.1', 'name': 'GlyphPrewarm', 'startupScene': 'Main', 'buildScenes': ['Main'],
            'assetSerializationFormat': 'Json', 'modules': ['Funke.2D'], 'splashScreen': {'enabled': False},
            'buildFullscreen': False, 'buildWidth': 1280, 'buildHeight': 720, 'buildVsync': False,
            'uiReferenceWidth': 1920, 'uiReferenceHeight': 1080, 'uiScaleMode': 'MatchWidthOrHeight', 'uiScaleMatch': 0.5,
            'fontFallbackAssets': [guid for _, _, guid in FALLBACKS]})
        for file, source, guid in FALLBACKS:
            (project / 'Assets/Fonts').mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, project / 'Assets/Fonts' / file)
            write_json(project / 'Assets/Fonts' / (file + '.meta'), {'AssetGUID': guid, 'uuid': guid, 'kind': 'Font'})
        for code, text in TEXTS.items():
            write_json(project / f'Assets/Localization/{code}.json', {'meta': {'code': code, 'displayName': code}, 'strings': {'body': text}})
        write_json(project / 'Assets/Scenes/Main.scene', {'version': 1, 'name': 'Main', 'entities': [
            {'name': 'Camera', 'uuid': '7100000000000000001', 'Transform2D': {}, 'Camera2D': {'orthoSize': 5}},
            {'name': 'UIRoot', 'uuid': '7100000000000000002', 'RectTransform2D': {
                'anchorMinX': 0.5, 'anchorMinY': 0.5, 'anchorMaxX': 0.5, 'anchorMaxY': 0.5, 'sizeX': 1920, 'sizeY': 1080}},
            {'name': 'Body', 'uuid': '7100000000000000003', 'parentUuid': '7100000000000000002',
             'RectTransform2D': {'anchorMinX': 0.5, 'anchorMinY': 0.5, 'anchorMaxX': 0.5, 'anchorMaxY': 0.5, 'sizeX': 1600, 'sizeY': 800},
             'TextRenderer': {'text': 'placeholder', 'fontSize': 32, 'wrapMode': 1}, 'LocalizedText': {'key': 'body'}}]})
        write_json(project / 'Assets/Scenes/Main.scene.meta', {'AssetGUID': '7100000000000000099', 'uuid': '7100000000000000099', 'kind': 'Scene'})
    if runtime:
        # Frozen copy under a unique exe name: its own log file, unaffected by later builds.
        target = out / f'runtime-{name}'
        target.mkdir(parents=True, exist_ok=True)
        for item in RUNTIME_FILES:
            source = runtime / item
            (shutil.copytree(source, target / item, dirs_exist_ok=True) if source.is_dir() else shutil.copyfile(source, target / item))
        shutil.copyfile(runtime / 'Funke-Runtime.exe', target / f'Glyph{name}.exe')


def input_script(lang, prewarm):
    steps = [{'frame': 20, 'command': 'text.glyphs'}]
    if prewarm:
        steps.append({'frame': 40, 'command': 'text.prewarm ' + TEXTS[lang]})
    steps += [{'frame': 50, 'command': 'text.glyphs'}, {'frame': 60, 'command': 'language ' + lang},
              {'frame': 70, 'command': 'text.glyphs'}, {'frame': 100, 'command': 'language en'},
              {'frame': 130, 'command': 'language ' + lang}, {'frame': 140, 'command': 'text.glyphs'}, {'frame': 160, 'quit': True}]
    return {'fixedStep': 60, 'steps': steps}


def run_one(out, binary, lang, mode, tag):
    run_dir = out / 'runs' / tag
    run_dir.mkdir(parents=True, exist_ok=True)
    write_json(run_dir / 'input.json', input_script(lang, mode == 'on'))
    exe = out / f'runtime-{binary}' / f'Glyph{binary}.exe'
    log = pathlib.Path(os.environ['LOCALAPPDATA']) / 'Funke' / 'Logs' / f'Glyph{binary}.log'
    offset = log.stat().st_size if log.exists() else 0
    trace = run_dir / 'trace.csv'
    trace.unlink(missing_ok=True)
    env = dict(os.environ, FUNKE_FRAME_TRACE=str(trace), FUNKE_FRAME_TRACE_FRAMES='200')
    process = subprocess.Popen([str(exe), f'--project={out / "Project"}', '--background', '--mute', '--prefs-profile=glyphprewarm',
                                f'--input-script={run_dir / "input.json"}', '--fixed-step=60'], cwd=exe.parent, env=env)
    try:
        code = process.wait(timeout=90)
    except subprocess.TimeoutExpired:
        process.kill()
        code = 'timeout'
    (run_dir / 'run.log').write_bytes(log.read_bytes()[offset:] if log.exists() else b'')
    return code


def matrix(out, binaries, rounds):
    cases = [(b, l, m) for l in LANGS for m in ['off', 'on'] for b in binaries]
    for r in range(rounds):
        for b, l, m in (cases if r % 2 == 0 else list(reversed(cases))):
            print(f'r{r}-{b}-{l}-{m}', run_one(out, b, l, m, f'r{r}-{b}-{l}-{m}'), flush=True)


def analyze(out):
    def value(row, key):
        return float(row.get(key) or 0)
    cases = {}
    for path in sorted(glob.glob(str(out / 'runs' / 'r*-*' / 'trace.csv'))):
        _, b, l, m = pathlib.Path(path).parent.name.split('-')
        rows = list(csv.DictReader(open(path)))
        if len(rows) < 150:
            print('incomplete', path)
            continue
        # Trace row i is game frame i; commands run at the start of their frame.
        switch, pre, repeat, steady = rows[59:64], rows[38:44], rows[129:134], rows[75:96]
        total = lambda w, k: sum(value(r, k) for r in w)
        cases.setdefault(f'{b}-{l}-{m}', []).append({
            'switch_work_ms': max(value(r, 'work_ms') for r in switch),
            'switch_raster_ms': total(switch, 'Text.GlyphRaster.sum'), 'switch_upload_ms': total(switch, 'Text.GlyphUpload.sum'),
            'switch_glyphs': total(switch, 'Text.GlyphsUploaded.sum'), 'switch_bytes': total(switch, 'Text.AtlasUploadBytes.sum'),
            'switch_gpu_text_ms': max(value(r, 'GPU.text-pass.sum') for r in switch),
            'prewarm_work_ms': max(value(r, 'work_ms') for r in pre), 'prewarm_glyphs': total(pre, 'Text.GlyphsUploaded.sum'),
            'prewarm_bytes': total(pre, 'Text.AtlasUploadBytes.sum'),
            'repeat_glyphs': total(repeat, 'Text.GlyphsUploaded.sum'), 'repeat_work_ms': max(value(r, 'work_ms') for r in repeat),
            'steady_work_ms': statistics.median(value(r, 'work_ms') for r in steady),
            'steady_gpu_text_ms': statistics.median(value(r, 'GPU.text-pass.sum') for r in steady)})
    summary = {case: {'n': len(recs), **{k: {'min': min(r[k] for r in recs), 'median': statistics.median(r[k] for r in recs),
                                               'max': max(r[k] for r in recs)} for k in recs[0]}} for case, recs in sorted(cases.items())}
    write_json(out / 'summary.json', summary)
    for case, s in summary.items():
        print(case, 'n', s['n'], 'switch work min/med %.3f/%.3f' % (s['switch_work_ms']['min'], s['switch_work_ms']['median']),
              'glyphs %d bytes %d' % (s['switch_glyphs']['median'], s['switch_bytes']['median']),
              'prewarm work min/med %.3f/%.3f' % (s['prewarm_work_ms']['min'], s['prewarm_work_ms']['median']),
              'repeat glyphs max %d' % s['repeat_glyphs']['max'], 'steady %.3f' % s['steady_work_ms']['median'],
              'gpu text switch/steady %.4f/%.4f' % (s['switch_gpu_text_ms']['median'], s['steady_gpu_text_ms']['median']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('command', choices=['setup', 'matrix', 'analyze'])
    parser.add_argument('--out', type=pathlib.Path, default=REPO / 'bin-int/_agent/GlyphPrewarm')
    parser.add_argument('--runtime', type=pathlib.Path)
    parser.add_argument('--name', default='B')
    parser.add_argument('--binaries', default='B')
    parser.add_argument('--rounds', type=int, default=5)
    args = parser.parse_args()
    out = args.out.resolve()
    if args.command == 'setup': setup(out, args.runtime, args.name)
    elif args.command == 'matrix': matrix(out, args.binaries.split(','), args.rounds)
    else: analyze(out)
