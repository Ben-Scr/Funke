"""Regenerate Harbor.scene, Bell.prefab, materials and feedback. Keep inspector-tuned data."""
from course import BELLS, LIGHTHOUSE, lane, deck
from feedback import textures, sounds
from paints import paints, tokens
from funke_kit import (ASSETS, Scene, Prefab, T3D, gid, meta, write_json, data_asset, rgba, enc,
                       rect, image, text, click, button, f_entity, f_comp, f_data, f_texture,
                       f_vec, f_audio)


def vec(x,y,z):
    return dict(x=x,y=y,z=z)


def make_material(name):
    p=paints[name]
    path=ASSETS/'Materials'/(name+'.material')
    guid=meta(path,gid('material',name))
    write_json(path,dict(type='Material',version=1,lit=True,baseColor=rgba(p['rgb']),
                         roughness=p['roughness'],metallic=p['metallic'],
                         emissiveColor=rgba(p['rgb']),emissiveIntensity=p['glow']))
    return guid


def model(scene,group,parent=None):
    for path in sorted((ASSETS/'Meshes').glob(group+'.*.obj')):
        color=path.stem.split('.')[1]
        parts = {}
        if group=='Pier' and color in ('Walnut','Cedar'):
            parts['MeshCollider3D']=dict(useMeshRenderer=True,friction=.13,bounciness=.67,layer=1)
        scene.add(path.stem,T3D(),parent=parent,MeshRenderer=dict(mesh=0,
                 customMesh=gid('mesh',path.stem),material=materials[color],castShadows=group!='Bay'),**parts)


def particles(sprite, color, size, speed, life):
    return dict(texture=art[sprite],color=rgba(color),size=size,speed=speed,lifetime=life,
                sizeVariation=size*.32,speedVariation=speed*.45,emitOverTime=0,simulationSpace=1,
                radius=.19,shape=2,coneAngle=58,playOnAwake=True,maxParticles=100,
                useGravity=sprite=='star',gravityY=-6,scaleOverLifetimeEnabled=True,
                scaleOverLifetimeKeys=[dict(x=0,y=1),dict(x=1,y=0)],
                colorOverLifetimeEnabled=True,colorOverLifetimeAlphaKeys=[dict(t=0,a=1),dict(t=1,a=0)])


def bell_prefab(settings):
    prefab=Prefab('Bell')
    body=prefab.add('Hinged bell',T3D(),
        Rigidbody3D=dict(type=2,mass=.09,angularDrag=1,linearDrag=.15),
        SphereCollider3D=dict(radius=.72,center=vec(0,-.14,0),layer=1,friction=.1),
        HingeJoint3D=dict(anchor=vec(0,.87,0),axis=vec(1,0,0),enableLimit=True,
                          lowerAngle=-1.48,upperAngle=1.48),
        ParticleSystem3D=particles('star','#FFCD37',.24,3.8,.78))
    shell=prefab.add('Bell shell',T3D(),parent=body)
    model(prefab,'Chime',shell)
    prefab.script(body,'HarborBell',Index=0,Settings=f_data('BellSettings',settings),Frame=f_entity(0),
                  Checkpoint=f_vec(0,0,0),Approach=f_vec(0,0,0),Shell=f_entity(shell))
    return prefab.save()


def bells(scene):
    ids=[]
    for i,((s,offset),name) in enumerate(zip(BELLS,['Dock','Bend','Landing'])):
        data=data_asset('Bells/'+name,'BellSettings',Note=f_audio(clips[name]),SwingLimit=85,Damping=1.15)
        if i==0:
            prefab=bell_prefab(data)
        x=lane(s)+offset
        y=deck(s)+(.37 if i==2 else 0)
        arch=scene.add(name+' frame',T3D(lane(s),y,-s))
        model(scene,'Arch',arch)
        model(scene,'Pivot',scene.add(name+' hinge',T3D(offset),parent=arch))
        ids.append(scene.instance(prefab,name+' bell',overrides={
            'Transform3D.posX':x,'Transform3D.posY':y+1.42,'Transform3D.posZ':-s,
            'HarborBell.Index':str(i),'HarborBell.Settings':data,'HarborBell.Frame':arch,
            'HarborBell.Checkpoint':enc((lane(s+4),deck(s+4)+.62,-s-4)),
            'HarborBell.Approach':enc((x,deck(s-10)+.62,10-s))}))
    return ids


def hud(scene,run):
    ui=scene.add('Bell progress',rect((40,-38),(264,84),(0,1)),
                 image(art['panel'],tokens['ink'],border=(50,50,50,50),border_scale=.8))
    icons=[scene.add(name,rect((x,0),(66,66)),image(art['empty'],order=2),parent=ui)
           for x,name in zip((-78,0,78),('Dock icon','Bend icon','Landing icon'))]
    def prompt(name,caption,hidden):
        box=scene.add(name,rect((0,48),(770,68),(.5,0)),disabled=hidden,
                      **image(art['panel'],tokens['ink'],border=(50,50,50,50),border_scale=.64))
        scene.add(name+' label',rect(fill=True),text(caption,29,tokens['text'],order=3),parent=box)
        return box
    hint=prompt('Controls','WASD   Move      •      Space   Hop      •      R   Restart',False)
    miss=prompt('Missed bell','Missed a bell?    Backspace to try that bell again',True)
    result=scene.add('Finish',rect((0,86),(550,190),(.5,0)),
                     image(art['panel'],tokens['ink'],border=(50,50,50,50)),disabled=True)
    scene.add('Message',rect((0,44),(530,78)),text('Lighthouse lit!',55,tokens['text'],order=2),parent=result)
    replay=scene.add('Replay',rect((0,-42),(320,68)),image(art['panel'],tokens['text'],order=2,
                     border=(50,50,50,50),border_scale=.62),button(click(run,'HarborRun','Restart')),
                     parent=result)
    scene.add('Replay label',rect(fill=True),text('Roll again',34,tokens['ink'],order=3),parent=replay)
    scene.script(ui,'RunHud',First=f_entity(icons[0]),Second=f_entity(icons[1]),Third=f_entity(icons[2]),
                 Result=f_entity(result),Hint=f_entity(hint),Missed=f_entity(miss),Lit=f_texture(art['full']))
    return ui


def harbor():
    scene=Scene('Harbor')
    run=scene.add('Bell Run',T3D())
    scene.add('Sun',T3D(rx=-48,ry=-45),DirectionalLight=dict(intensity=2.5,
              color=rgba((1,.93,.84)),ambient=rgba((.42,.51,.65)),castShadows=True))
    for group in ('Pier','Bay','Headland','Tower'):
        model(scene,group,scene.add(group,T3D()))
    scene.add('Continuous deck',T3D(),MeshCollider3D=dict(useMeshRenderer=False,
              customMesh=gid('mesh','DeckCollision'),layer=1,friction=.9))
    beacon=scene.add('Beacon',T3D(LIGHTHOUSE[0],14.18,-LIGHTHOUSE[1]),disabled=True,
                     PointLight=dict(color=rgba('#FFCC4D'),intensity=36,range=9))
    model(scene,'Beacon',beacon)
    dust=scene.add('Trail',T3D(),ParticleSystem3D=particles('dust','#FFF4D9',.16,.5,.32))
    ball=scene.add('Harbor ball',T3D(0,.59,0,rz=-34),
                   Rigidbody3D=dict(type=2,mass=1,continuous=True,linearDrag=.06,angularDrag=.07),
                   SphereCollider3D=dict(layer=1,radius=.58,friction=.85))
    model(scene,'Ball',ball)
    ball_data=data_asset('HarborBall','BallSettings',Speed=6,Acceleration=25,Steering=6,
                         Braking=2.7,Hop=5,AirControl=.45)
    scene.script(ball,'RollingBall',Settings=f_data('BallSettings',ball_data),
                 Dust=f_comp(dust,'ParticleSystem3D'),JumpSound=f_audio(clips['Hop']),Splash=f_audio(clips['Splash']))
    cam=scene.add('Chase camera',T3D(0,3.04,4.8,rx=-15),Camera3D=dict(background=0,fov=57,near=.07,
                  far=410,skyTop=rgba((.04,.27,.87)),skyHorizon=rgba((.39,.8,1)),skyAmbient=.45,
                  fog=True,fogColor=rgba((.51,.85,1)),fogStart=50,fogEnd=310,sunSize=0))
    scene.script(cam,'PierCamera',Ball=f_comp(ball,'Transform3D'),Offset=f_vec(0,2.45,4.8),
                 FinishView=f_vec(11,7,-154),FinishAngles=f_vec(0,-31,0),Follow=11.0)
    dock,bend,landing=bells(scene)
    ui=hud(scene,run)
    scene.script(run,'HarborRun',Player=f_comp(ball,'RollingBall'),Hud=f_comp(ui,'RunHud'),
                 Beacon=f_entity(beacon),Chord=f_audio(clips['Finish']),Dock=f_comp(dock,'HarborBell'),
                 Bend=f_comp(bend,'HarborBell'),Landing=f_comp(landing,'HarborBell'))
    scene.save()


if __name__=='__main__':
    materials={name:make_material(name) for name in paints}
    art=textures()
    clips=sounds()
    harbor()
