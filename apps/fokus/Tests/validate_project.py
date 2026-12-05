"""Static source/scene checks; does not replace Funke validation or device tests."""
from pathlib import Path
import json,re,xml.etree.ElementTree as ET
from PIL import Image
R=Path(__file__).resolve().parents[1]; A=R/'Assets'
p=json.loads((R/'project.json').read_text()); scene=json.loads((A/'Scenes/Main.scene').read_text()); e=scene['entities']; byid={str(x['uuid']):x for x in e}
assert p['projectFormatVersion']==2 and p['gameViewAspect']=='9:16' and p['mobileOrientation']=='Portrait'
assert p['modules']==['Funke.3D'] and p['startupScene']==scene['name']=='Main'
assert len(byid)==len(e), 'Duplicate entity IDs'
paths={}
def path(x,seen=None):
    seen=set() if seen is None else seen
    u=x['uuid'];assert u not in seen,'Parent cycle';seen.add(u)
    return (path(byid[x['parentUuid']],seen)+'/' if 'parentUuid' in x else '')+x['name']
for x in e:
    q=path(x);assert q not in paths,q;paths[q]=x
assets={}
for f in A.rglob('*.meta'):
    m=json.loads(f.read_text());g=str(m['AssetGUID']);assert g not in assets,g
    target=f.with_suffix('');assert target.is_file(),f;assets[g]=target
    if target.suffix=='.png':
        with Image.open(target) as im:im.verify()
for x in e:
    if 'Image' in x:assert x['Image']['textureAsset'] in assets,path(x)
    if 'InputField' in x:assert x['InputField']['textEntity'] in byid and 'TextRenderer' in byid[x['InputField']['textEntity']],path(x)
    if 'RectTransform2D' in x:assert x['RectTransform2D']['sizeX']>=0 and x['RectTransform2D']['sizeY']>=0
assert sum('MeshRenderer' in x for x in e)>=20 and sum('Camera3D' in x for x in e)==1
maps=(A/'Scripts/SceneMap.cs').read_text(); ui=(A/'Scripts/FokusApp.cs').read_text()
for q,k,role in re.findall(r'\("([^"]+)", "([it])", "([^"]+)"\)',maps):
    assert ('Image' if k=='i' else 'TextRenderer') in paths['Canvas/'+q],q
button_actions=re.findall(r'\("([^"]+)", "([^"]+)"\)',maps)
assert len(button_actions)==sum('Button' in x for x in e)
for q,action in button_actions:
    assert 'Button' in paths['Canvas/'+q] and 'Interactable' in paths['Canvas/'+q],q
    if ':' not in action:assert f'case "{action}"' in ui,action
    else:assert f'StartsWith("{action.split(":")[0]}:")' in ui,action
for f in [R/'Fokus.csproj',R/'Tests/Fokus.Tests.csproj',R/'Packages/Fokus.Android/Android/AndroidManifest.xml']:ET.parse(f)
assert 'Fokus.Android' in p['packages'];assert 'FocusAlarmReceiver' in (R/'Packages/Fokus.Android/Android/AndroidManifest.xml').read_text()
print(f'PASS: {len(e)} scene entities, {len(assets)} assets, {len(button_actions)} bound buttons, {sum("MeshRenderer" in x for x in e)} 3D meshes, XML and project settings')
