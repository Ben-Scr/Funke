"""Deterministic Funke JSON scene + original UI sprite generator. Python 3.10+, Pillow.
Schema based on Ben-Scr/Funke mobile app and project structure guides, commit 23579d2.
All coordinates are top-left in a 1080 x 1920 safe-area canvas (Fit).
"""
from pathlib import Path
import hashlib, json, math
from PIL import Image, ImageDraw
ROOT=Path(__file__).resolve().parents[1]; A=ROOT/'Assets'; T=A/'Textures'; T.mkdir(parents=True,exist_ok=True)
W,H=1080,1920
LIGHT={'bg':'F7F6EF','surface':'FFFFFF','sub':'EDEFE5','outline':'DCE0D5','primary':'426936','onprimary':'FFFFFF','tint':'DCEBCF','ontint':'243C1E','text':'1B241B','muted':'596459','danger':'A83B31','track':'DFE5D7','dim':'000000','field':'F0F2E9','fieldtext':'20291F','white':'FFFFFF','clear':'FFFFFF00'}
DARK={'bg':'151A15','surface':'222B22','sub':'2C352C','outline':'3C493D','primary':'AFD39A','onprimary':'193512','tint':'344C2C','ontint':'D8F0CB','text':'E5EDE2','muted':'A9B6A7','danger':'FFB4AB','track':'344035','dim':'000000','field':'303B30','fieldtext':'E5EDE2','white':'FFFFFF','clear':'FFFFFF00'}

def rgba(h):
    h=h.lstrip('#'); return [int(h[i:i+2],16)/255 for i in range(0,len(h),2)]+([1.] if len(h)==6 else [])
def color(role,p=LIGHT): return rgba(p[role])
def guid(k): return str((int(hashlib.sha1(k.encode()).hexdigest()[:16],16)&((1<<63)-1)) or 1)
def write(p,s): p.parent.mkdir(parents=True,exist_ok=True); p.write_text(json.dumps(s,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
def meta(rel,kind):
    g=guid('asset:'+rel); m={'AssetGUID':g,'uuid':g,'kind':kind}
    if kind=='Texture': m['import']={'filter':'Bilinear','wrapU':'Clamp','wrapV':'Clamp'}
    write(A/(rel+'.meta'),m); return g
SPR={}
def sprite(name,fn,w=128,h=128):
    if name in SPR:return SPR[name]
    im=Image.new('RGBA',(w*3,h*3));d=ImageDraw.Draw(im);fn(d,3,w,h);im=im.resize((w,h),Image.Resampling.LANCZOS);im.save(T/(name+'.png'));SPR[name]=meta('Textures/'+name+'.png','Texture');return SPR[name]
def rounded(w,h,r):
    return sprite(f'Round_{w}_{h}_{r}',lambda d,s,w,h:d.rounded_rectangle((0,0,w*s-1,h*s-1),radius=r*s,fill='white'),w,h)
def ic(name):
    def draw(d,s,w,h):
        def line(points,width=8):
            p=[(round(x*s),round(y*s)) for x,y in points];d.line(p,fill='white',width=width*s,joint='curve');rr=width*s/2
            for x,y in (p[0],p[-1]):d.ellipse((x-rr,y-rr,x+rr,y+rr),fill='white')
        def ell(b,width=7,fill=None):d.ellipse(tuple(int(x*s) for x in b),outline='white' if fill is None else None,width=width*s,fill=fill)
        def poly(p):d.polygon([(x*s,y*s) for x,y in p],fill='white')
        if name=='home': line([(24,62),(64,25),(104,62)]);line([(35,57),(35,103),(55,103),(55,77),(74,77),(74,103),(93,103),(93,57)])
        elif name=='stack':line([(20,46),(64,23),(108,46),(64,69),(20,46)]);line([(20,65),(64,88),(108,65)]);line([(20,84),(64,107),(108,84)])
        elif name=='settings':
            ell((37,37,91,91),9);ell((56,56,72,72),5)
            for i in range(8):
                a=math.tau*i/8;line([(64+31*math.cos(a),64+31*math.sin(a)),(64+45*math.cos(a),64+45*math.sin(a))],12)
        elif name=='plus':line([(64,26),(64,102)],10);line([(26,64),(102,64)],10)
        elif name=='play':poly([(42,24),(103,64),(42,104)])
        elif name=='pause':line([(47,29),(47,99)],15);line([(81,29),(81,99)],15)
        elif name=='check':line([(28,66),(53,91),(101,37)],11)
        elif name=='clock':ell((23,23,105,105),8);line([(64,38),(64,65),(82,77)],8)
        elif name=='back':line([(76,28),(39,64),(76,100)],9);line([(39,64),(103,64)],9)
        elif name=='next':line([(50,28),(87,64),(50,100)],9)
        elif name=='edit':line([(29,98),(42,68),(90,20),(108,38),(59,87),(29,98)]);line([(79,31),(97,49)])
        elif name=='spark':poly([(64,12),(78,49),(116,64),(78,78),(64,116),(50,78),(12,64),(50,49)])
        elif name=='leaf':poly([(20,84),(32,44),(58,25),(108,20),(99,69),(76,94),(45,99)]);line([(26,106),(72,56)],7)
        elif name=='history':ell((25,25,103,103),8);line([(63,39),(63,65),(79,74)]);line([(17,22),(17,53),(48,53)])
        elif name=='trash':line([(29,37),(99,37)]);line([(46,36),(46,23),(82,23),(82,36)]);line([(38,44),(42,104),(86,104),(90,44)]);line([(55,55),(55,89)],6);line([(73,55),(73,89)],6)
        elif name=='minus':line([(26,64),(102,64)],10)
        elif name=='search':ell((24,23,84,83),8);line([(77,77),(105,105)],9)
        elif name=='stop':d.rounded_rectangle((32*s,32*s,96*s,96*s),radius=8*s,fill='white')
        else:ell((25,25,103,103),8)
    return sprite('Icon_'+name,draw)
SQUARE=sprite('Square',lambda d,s,w,h:d.rectangle((0,0,w*s,h*s),fill='white'),16,16)
DOT=rounded(32,32,16)
# A distinct launcher icon; original vector-like fox/leaf mark, no Google trademarks.
def appicon():
    im=Image.new('RGBA',(512,512),'#426936');d=ImageDraw.Draw(im)
    d.rounded_rectangle((35,35,477,477),radius=105,fill='#DCEBCF')
    d.polygon([(110,145),(210,200),(256,176),(302,200),(402,145),(378,315),(256,397),(134,315)],fill='#D7863D')
    d.polygon([(116,157),(186,214),(150,245)],fill='#8C573A');d.polygon([(396,157),(326,214),(362,245)],fill='#8C573A')
    d.polygon([(139,301),(256,272),(373,301),(256,397)],fill='#FFF3D7')
    d.ellipse((193,259,215,281),fill='#263329');d.ellipse((297,259,319,281),fill='#263329');d.ellipse((244,310,268,329),fill='#263329')
    im.save(A/'AppIcon.png');meta('AppIcon.png','Texture')
appicon()

def rect(x,y,w,h):
    return dict(anchorMinX=0,anchorMaxX=0,anchorMinY=1,anchorMaxY=1,pivotX=0,pivotY=1,posX=x,posY=-y,sizeX=w,sizeY=h)
def centered(x,y,w,h):
    return dict(anchorMinX=0,anchorMaxX=0,anchorMinY=1,anchorMaxY=1,pivotX=.5,pivotY=.5,posX=x+w/2,posY=-(y+h/2),sizeX=w,sizeY=h)
def rootrect():return dict(anchorMinX=.5,anchorMaxX=.5,anchorMinY=.5,anchorMaxY=.5,pivotX=.5,pivotY=.5,posX=0,posY=0,sizeX=W,sizeY=H)
def col(c):return dict(zip('rgba',c))
class Scene:
    def __init__(self):self.e=[];self.paths=set();self.theme=[];self.buttons=[]
    def id(self,p):return guid('Fokus/Main/'+p)
    def add(self,p,**c):
        assert p not in self.paths,p
        e={'name':p.split('/')[-1],'uuid':self.id(p)}
        if '/' in p:
            parent=p.rsplit('/',1)[0];assert parent in self.paths,parent;e['parentUuid']=self.id(parent)
        e.update(c);self.e.append(e);self.paths.add(p);return e
    def box(self,p,x,y,w,h,role='surface',r=36,z=10,button=None):
        tex=rounded(w,h,r) if r else SQUARE
        e=self.add(p,RectTransform2D=(centered if button is not None else rect)(x,y,w,h),Image={'textureAsset':tex,'sortOrder':z,**col(color(role))})
        self.theme.append((p,'i',role))
        if button is not None:
            e['Interactable']={'interactable':True,'focusable':False};e['Button']={'transitionMode':2,'targetGraphic':'0','onClick':[]};self.buttons.append((p,button))
        return p
    def label(self,p,x,y,w,h,t,size=34,role='text',align=0,z=20,wrap=False):
        self.add(p,RectTransform2D=rect(x,y,w,h),TextRenderer={'text':t,'fontAsset':'0','fontSize':size,'bold':size>=42 or role=='onprimary','alignment':align,'valign':1,'wrapMode':1 if wrap else 0,'letterSpacing':0,'sortOrder':z,**col(color(role))});self.theme.append((p,'t',role));return p
    def icon(self,p,x,y,size,name,role='primary',z=21):
        self.add(p,RectTransform2D=rect(x,y,size,size),Image={'textureAsset':ic(name),'sortOrder':z,**col(color(role))});self.theme.append((p,'i',role))
    def btn(self,p,x,y,w,h,t,action,role='primary',fg='onprimary',icon=None,z=12,size=37):
        self.box(p,x,y,w,h,role,min(46,h//2),z,action)
        if icon:
            self.icon(p+'/Icon',34,(h-48)//2,48,icon,fg,z+1);self.label(p+'/Text',100,0,w-125,h,t,size,fg,0,z+1)
        else:self.label(p+'/Text',10,0,w-20,h,t,size,fg,1,z+1)
        return p
    def iconbtn(self,p,x,y,size,name,action,role='tint',fg='ontint',z=12):
        self.box(p,x,y,size,size,role,size//2,z,action);self.icon(p+'/Icon',(size-48)//2,(size-48)//2,48,name,fg,z+1)
    def input(self,p,x,y,w,h,placeholder,limit,multi=False,dark=False):
        # Two input variants are needed: Funke's TextColor is serialized, not a mutable C# property.
        palette=DARK if dark else LIGHT
        self.add(p,RectTransform2D=rect(x,y,w,h),Image={'textureAsset':rounded(w,h,32),'sortOrder':10,**col(color('field',palette))},Interactable={'interactable':True,'focusable':True},InputField={'text':'','placeholder':placeholder,'textEntity':self.id(p+'/Text'),'characterLimit':limit,'contentType':0,'transitionMode':2,'multiline':multi,'textColor':col(color('fieldtext',palette)),'placeholderColor':col(color('muted',palette)),'caretColor':col(color('primary',palette)),'selectionColor':{'r':.4,'g':.65,'b':.3,'a':.35}})
        self.add(p+'/Text',RectTransform2D=rect(30,18,w-60,h-36),TextRenderer={'text':'','fontAsset':'0','fontSize':35,'alignment':0,'valign':0 if multi else 1,'wrapMode':0,'sortOrder':20,**col(color('fieldtext',palette))})
    def page(self,name):
        p='Canvas/'+name;self.add(p,RectTransform2D=rootrect());return p
    def header(self,p,title,sub=None,back=None):
        if back:self.iconbtn(p+'/Back',44,52,96,'back',back,'sub','text');x=172
        else:x=56
        self.label(p+'/Title',x,48,W-x-52,106,title,55)
        if sub:self.label(p+'/Subtitle',56,164,968,72,sub,31,'muted')
    def save(self):
        write(A/'Scenes/Main.scene',{'version':1,'name':'Main','systems':[],'entities':self.e});meta('Scenes/Main.scene','Scene')
        # Generated C# manifest: the code binds each actual widget by stable path and theme role.
        b=['// Generated by Tools/gen_scene.py. Do not edit by hand.','public static class SceneMap {','    public static readonly (string path, string kind, string role)[] Theme = {']
        for p,k,r in self.theme:b.append(f'        ("{p[7:]}", "{k}", "{r}"),')
        b+=['    };','    public static readonly (string path, string action)[] Buttons = {']
        for p,a in self.buttons:b.append(f'        ("{p[7:]}", "{a}"),')
        b+=['    };','}'];(A/'Scripts/SceneMap.cs').write_text('\n'.join(b)+'\n',encoding='utf-8')
        print(f'{len(self.e)} entities, {len(self.buttons)} buttons, {len(self.theme)} theme targets')
s=Scene();s.add('Canvas',RectTransform2D=rootrect(),Scripts=[{'className':'FokusApp','type':'Managed'}])
# A real 3D camera + articulated fox built out of lit primitive meshes. Not a baked sprite.
def tr(x=0,y=0,z=0,sx=1,sy=1,sz=1,rx=0,ry=0,rz=0):return dict(posX=x,posY=y,posZ=z,scaleX=sx,scaleY=sy,scaleZ=sz,rotX=rx,rotY=ry,rotZ=rz)
s.add('Canvas/Camera',Transform3D=tr(0,0,12),Camera3D={'projection':1,'orthoSize':5,'near':.1,'far':50,'background':1,'clearColor':col(color('bg')),'postProcessingEnabled':False,'skyAmbient':.25})
s.add('Canvas/Light',Transform3D=tr(rx=-38,ry=-28),DirectionalLight={'color':{'r':1,'g':.94,'b':.83,'a':1},'intensity':2.0,'ambient':.7,'castShadows':False})
s.add('Canvas/Pet',Transform3D=tr(0,.58,0,.94,.94,.94,0,-12,0))
def mesh(name,x,y,z,sx,sy,sz,c,primitive=1,rx=0,ry=0,rz=0,parent='Canvas/Pet'):
    return s.add(parent+'/'+name,Transform3D=tr(x,y,z,sx,sy,sz,rx,ry,rz),MeshRenderer={'mesh':primitive,'customMesh':'0','material':'0','color':col(rgba(c)),'lit':True,'castShadows':False})
mesh('Island',0,-1.12,0,2.95,.25,1.95,'89A86D',3)
mesh('Soil',0,-1.25,0,2.82,.15,1.85,'71865D',3)
mesh('Body',0,-.32,0,1.25,1.49,1.1,'D98238')
mesh('Chest',0,-.34,.39,.86,1.06,.53,'FFF1CE')
mesh('PawL',-.39,-.9,.45,.37,.45,.58,'714A3D');mesh('PawR',.39,-.9,.45,.37,.45,.58,'714A3D')
mesh('Tail',.91,-.57,-.2,1.45,.8,.82,'D98238',rz=34);mesh('TailTip',1.39,-.29,-.19,.65,.59,.65,'FFF1CE',rz=30)
s.add('Canvas/Pet/HeadRig',Transform3D=tr(0,.57,.07))
p='Canvas/Pet/HeadRig'
mesh('Head',0,0,0,1.66,1.24,1.22,'ED9B4A',parent=p)
mesh('CheekL',-.43,-.23,.43,.85,.66,.68,'FFF1CE',rz=-12,parent=p);mesh('CheekR',.43,-.23,.43,.85,.66,.68,'FFF1CE',rz=12,parent=p)
mesh('Muzzle',0,-.34,.67,.67,.4,.48,'FFF1CE',parent=p)
mesh('Nose',0,-.24,.89,.24,.18,.18,'3C3430',parent=p)
for side in [-1,1]:
    n='L' if side<0 else 'R'
    mesh('Ear'+n,side*.56,.63,-.03,.44,.95,.43,'D98238',rz=-side*23,parent=p)
    mesh('InnerEar'+n,side*.56,.7,.14,.24,.6,.18,'9A5843',rz=-side*23,parent=p)
    mesh('Eye'+n,side*.35,.02,.56,.14,.20,.12,'302D29',parent=p)
    mesh('Glint'+n,side*.35-.025,.065,.62,.045,.045,.04,'FFFFFF',parent=p)
mesh('Scarf',0,-.69,.13,1.15,.23,1.06,'426936',3,parent=p)
mesh('ScarfEnd',.42,-.9,.64,.34,.52,.12,'426936',0,rz=10,parent=p)
# Decorative plants and stones on the miniature island.
for i,(x,z) in enumerate([(-1.03,.24),(1.02,.36),(-.86,-.4)]):
    mesh('Stone'+str(i),x,-.98,z,.31,.23,.27,'A1AA91')
    mesh('Leaf'+str(i),x,-.76,z,.15,.48,.12,'557A43',rz=(-1)**i*27)
# Home: no opaque background; camera clear color provides surface behind the fox.
p=s.page('Home');s.icon(p+'/Mark',56,66,74,'spark');s.label(p+'/Title',152,52,760,104,'Fokus',62)
s.label(p+'/Kicker',56,210,968,52,'DEIN TAG. DEIN TEMPO.',30,'primary')
s.label(p+'/Headline',56,272,968,160,'Womit möchtest du\nheute beginnen?',64,wrap=True)
s.label(p+'/Hint',56,437,968,72,'Eine Sache nach der anderen.',35,'muted')
s.label(p+'/PetOff',56,700,968,180,'Raum für deinen Fokus.',48,'muted',1,wrap=True)
s.box(p+'/PetCard',56,1135,968,200,'surface',44);s.label(p+'/PetCard/Name',36,22,650,65,'Fyn  ·  Level 1',43);s.label(p+'/PetCard/XP',36,93,860,48,'0 / 100 XP',29,'muted');s.box(p+'/PetCard/Track',36,150,896,17,'track',8);s.box(p+'/PetCard/Fill',36,150,896,17,'primary',8)
s.box(p+'/Stats',56,1363,968,150,'sub',36);s.label(p+'/Stats/Value',34,16,900,60,'0 Min.  ·  0 Aufgaben',41,'text');s.label(p+'/Stats/Hint',34,82,900,45,'Dein Fortschritt · heute',28,'muted')
s.btn(p+'/Start',56,1547,968,124,'Backlog auswählen','beginflow',icon='play');s.label(p+'/Footer',56,1685,968,54,'Kein Kalender. Kein Druck.',30,'muted',1)
# Library: pagination is intentional; a limited number of backlogs per view.
p=s.page('Library');s.header(p,'Meine Backlogs','Wähle, was jetzt dran ist.');s.iconbtn(p+'/Add',926,55,98,'plus','new');s.label(p+'/FilterLabel',56,252,450,50,'BIBLIOTHEK',28,'primary');s.btn(p+'/Filter',610,235,414,82,'Alle','filter','sub','text',size=32)
for i in range(6):
    y=340+i*204;r=s.box(p+f'/Row{i}',56,y,968,180,'surface',42,10)
    s.box(r+'/IconBg',28,34,112,112,'tint',38,11);s.icon(r+'/Glyph',56,62,56,'stack','ontint',12)
    s.label(r+'/Name',168,22,515,65,'',41);s.label(r+'/Info',168,90,510,50,'',28,'muted')
    s.iconbtn(r+'/Open',820,38,100,'play',f'open:{i}','tint','ontint',12)
    s.iconbtn(r+'/Edit',708,48,80,'edit',f'edit:{i}','sub','muted',12)
s.label(p+'/Empty',80,565,920,240,'Noch keine Backlogs.\nLege deinen ersten an.',48,'muted',1,wrap=True)
s.iconbtn(p+'/Prev',56,1590,92,'back','libprev','sub','text');s.label(p+'/PageNo',180,1590,720,92,'1 / 1',32,'muted',1);s.iconbtn(p+'/Next',932,1590,92,'next','libnext','sub','text')
# Editor: create/edit; individual task list with a multiline field, one per line.
p=s.page('Edit');s.header(p,'Backlog erstellen',back='library');s.label(p+'/NameLabel',56,180,968,64,'Name',35);s.label(p+'/TasksLabel',56,414,968,64,'Aufgaben · eine pro Zeile',35)
for dark in (False,True):
    tag='Dark' if dark else 'Light';s.input(p+'/Name'+tag,56,254,968,124,'z. B. Java lernen',100,dark=dark);s.input(p+'/Tasks'+tag,56,490,968,465,'Kapitel lesen\nÜbungen bearbeiten\nNotizen schreiben',4000,True,dark)
s.label(p+'/DurationLabel',56,1000,968,55,'FOKUSZEIT',28,'primary');s.box(p+'/DurationCard',56,1072,968,140,'surface',36);s.iconbtn(p+'/DurationCard/Minus',30,22,96,'minus','durminus','sub','text');s.label(p+'/DurationCard/Value',160,12,648,116,'25 min',54,'text',1);s.iconbtn(p+'/DurationCard/Plus',842,22,96,'plus','durplus','sub','text')
s.label(p+'/CategoryLabel',56,1250,968,55,'KATEGORIE',28,'primary');s.btn(p+'/Category',56,1317,968,112,'Privat','category','sub','text',size=38)
s.label(p+'/Info',56,1450,968,72,'Dein Zeitrahmen ist kein Zwang.',31,'muted',1);s.btn(p+'/Save',56,1540,968,122,'Speichern','save',icon='check');s.btn(p+'/Delete',56,1690,968,100,'Backlog löschen','delete','sub','danger',size=32)
# Detail / prepare: explicit start, never starts because of merely browsing.
p=s.page('Detail');s.header(p,'Bereit für Fokus?',back='library');s.label(p+'/Name',56,190,968,138,'',58,wrap=True);s.label(p+'/Info',56,340,968,68,'',35,'muted');s.box(p+'/Card',56,450,968,390,'tint',52);s.icon(p+'/Card/Clock',418,45,128,'clock','ontint',15);s.label(p+'/Card/Duration',30,185,908,110,'25 min',78,'ontint',1);s.label(p+'/Card/Caption',30,300,908,55,'Deine gewählte Fokuszeit',32,'ontint',1)
s.label(p+'/TaskHeading',56,905,968,70,'AUFGABEN',31,'primary')
for i in range(4):
    row=s.box(p+f'/Task{i}',56,1000+i*116,968,102,'surface',28);s.icon(row+'/Glyph',26,28,44,'check','muted',15);s.label(row+'/Text',96,8,838,86,'',33)
s.label(p+'/More',56,1470,968,52,'',30,'muted',1);s.btn(p+'/Start',56,1544,968,130,'Fokus starten','start',icon='play');s.btn(p+'/Edit',56,1700,968,96,'Backlog bearbeiten','editdetail','sub','text',size=34)
# Focus: large ring, one active task list, pause, extend and finish.
p=s.page('Focus');s.header(p,'Fokus',back='home');s.label(p+'/Name',56,176,968,105,'',49,align=1,wrap=True);s.label(p+'/Counter',56,288,968,55,'',30,'muted',1)
# Circle composed of 72 real sprite segments with live recoloring, not a bitmap clock.
s.box(p+'/Ring',240,380,600,600,'sub',300,z=5)
for i in range(72):
    a=math.tau*i/72-math.pi/2;x=540+322*math.cos(a)-11;y=680+322*math.sin(a)-11
    s.add(p+f'/RingDot{i}',RectTransform2D=rect(x,y,22,22),Image={'textureAsset':DOT,'sortOrder':10,**col(color('track'))})
s.icon(p+'/Leaf',503,481,74,'leaf','primary',15);s.label(p+'/Time',225,575,630,145,'25:00',125,'text',1);s.label(p+'/Status',225,745,630,80,'Fokus läuft',35,'primary',1)
s.label(p+'/TaskTitle',56,1052,968,70,'DEINE AUFGABEN',30,'primary')
for i in range(4):
    r=s.box(p+f'/Task{i}',56,1134+i*112,968,99,'surface',28,10,f'task:{i}');s.box(r+'/CheckBg',24,23,54,54,'tint',14,12);s.icon(r+'/Check',31,30,40,'check','primary',14);s.label(r+'/Text',108,4,730,91,'',33);s.iconbtn(r+'/More',854,13,72,'next',f'taskinfo:{i}','sub','muted',13)
s.iconbtn(p+'/Prev',56,1592,86,'back','taskprev','sub','text');s.label(p+'/TaskPage',166,1592,748,86,'1 / 1',30,'muted',1);s.iconbtn(p+'/Next',938,1592,86,'next','tasknext','sub','text')
s.btn(p+'/Pause',56,1702,470,122,'Pause','pause',icon='pause',size=37);s.btn(p+'/Finish',550,1702,474,122,'Beenden','finish','sub','text',icon='check',size=36)
s.btn(p+'/Extend',56,1702,470,122,'+5 Min.','extend',icon='plus',size=35)
# Settings rows: labels, dynamic values and accessible tap targets.
p=s.page('Settings');s.header(p,'Einstellungen','Mach Fokus zu deiner App.');s.label(p+'/Appearance',56,260,968,60,'AUSSEHEN',30,'primary')
def setting(path,y,label,action,value,icon):
    r=s.box(path,56,y,968,130,'surface',32,10,action);s.icon(r+'/Icon',30,39,52,icon,'primary',12);s.label(r+'/Label',110,0,510,130,label,37);s.label(r+'/Value',615,0,295,130,value,31,'muted',2)
setting(p+'/Theme',338,'Design','theme','Hell','settings');setting(p+'/Anim',480,'Animationen','animations','An','spark');setting(p+'/Pet',622,'3D-Begleiter','pet','An','leaf')
s.label(p+'/FocusHeading',56,784,968,60,'FOKUS',30,'primary');setting(p+'/Default',858,'Standardzeit','default','25 min','clock');setting(p+'/Notify',1000,'Benachrichtigung','notifications','Aus','clock');setting(p+'/Awake',1142,'Bildschirm an','awake','Aus','spark')
s.label(p+'/DataHeading',56,1306,968,60,'DATEN',30,'primary');setting(p+'/History',1380,'Verlauf','history','Öffnen','history');setting(p+'/Reset',1522,'Daten zurücksetzen','reset','', 'trash');s.label(p+'/Version',56,1670,968,70,'Fokus 1.0.0 · Lokal & ohne Konto',29,'muted',1)
# History (separate page; no calendar grid).
p=s.page('History');s.header(p,'Dein Verlauf','Vergangene Fokus-Sessions.',back='settings');s.box(p+'/Total',56,270,968,200,'tint',44);s.label(p+'/Total/Value',34,20,900,94,'0 Min.',58,'ontint',1);s.label(p+'/Total/Caption',34,116,900,56,'Gesamte Fokuszeit',31,'ontint',1)
for i in range(6):
    r=s.box(p+f'/Row{i}',56,515+i*177,968,157,'surface',35);s.label(r+'/Name',30,12,908,69,'',38);s.label(r+'/Info',30,84,908,55,'',29,'muted')
s.label(p+'/Empty',80,700,920,160,'Noch keine Sessions.',46,'muted',1);s.iconbtn(p+'/Prev',56,1612,92,'back','histprev','sub','text');s.label(p+'/PageNo',180,1612,720,92,'1 / 1',32,'muted',1);s.iconbtn(p+'/Next',932,1612,92,'next','histnext','sub','text')
# Bottom navigation only on root pages; active tab changes fill and text colors.
s.box('Canvas/Nav',0,1760,1080,160,'surface',0,100)
for i,(name,ico,lab,act) in enumerate([('Home','home','Start','home'),('Library','stack','Backlogs','library'),('Settings','settings','Einstellungen','settings')]):
    p='Canvas/Nav/'+name;s.box(p,i*360,0,360,160,'surface',0,101,act);s.box(p+'/Pill',100,12,160,79,'tint',39,102);s.icon(p+'/Icon',153,23,54,ico,'ontint',103);s.label(p+'/Text',8,94,344,52,lab,29,'text',1,103)
# Modal with blocker and clear confirmation; separate toast above navigation.
s.add('Canvas/Modal',RectTransform2D=rootrect());e=s.box('Canvas/Modal/Shade',0,0,W,H,'dim',0,200);s.e[-1]['Image']['a']=.56;s.e[-1]['Interactable']={'interactable':True,'focusable':False};s.theme.pop() # keep explicit opacity
p=s.box('Canvas/Modal/Card',80,640,920,610,'surface',52,201);s.label(p+'/Title',40,36,840,112,'',49,'text',0,202,True);s.label(p+'/Body',40,165,840,210,'',35,'muted',0,202,True);s.btn(p+'/Cancel',40,445,394,112,'Abbrechen','cancelmodal','sub','text',z=203,size=34);s.btn(p+'/Confirm',462,445,418,112,'Bestätigen','confirmmodal',z=203,size=34)
s.box('Canvas/Toast',56,1614,968,102,'text',36,300);s.label('Canvas/Toast/Text',20,8,928,86,'',31,'bg',1,301,True)
s.save()
