#!/usr/bin/env python3
"""Validate native playback button routing, visibility and independent axes."""
from pathlib import Path
import json
root=Path(__file__).resolve().parents[1]
page=json.loads((root/'skins/TUI.json').read_text())['pageData']
controls=page['tabs'][0]['componentDefinition']['componentsData']
fx=[c for c in controls if c['componentData']['name'].startswith('fx ')]
assert len(fx)==88
assert not any(c['value']['componentsData'][0]['componentData']['type']=='MenuOverlay' for c in page['componentDefinitions']['localComponentDefinitions'])

def visible(c,n,mode,locked,drawer=1):
 for condition in c['bounds']['additionalInvalidatingHandles']:
  typ,*parts=condition.split('/')
  if typ=='RangedEnabling':
   lo,hi,count,handle=parts
   assert handle==f'Parameter {94+n}' and count=='6'
   if not int(lo)<=mode<=int(hi):return False
   continue
  assert typ=='IndexedEnabling'
  index,count,handle=parts
  param=int(handle.split()[1]) if handle.startswith('Parameter ') else None
  value=mode if param==94+n else locked if param==98+n else drawer if param==114+n else None
  assert value is not None
  if value!=int(index):return False
 return True

for n in range(4):
 group=[c for c in fx if c['componentData']['name'].split()[2 if c['componentData']['name'].startswith('fx locked') else 1]==str(n)]
 assert len(group)==22
 for mode in range(6):
  for locked in (0,1):
   current=[c for c in group if visible(c,n,mode,locked)]
   assert len(current)==3
   assert not any(visible(c,n,mode,locked,0) for c in group)
   assert all(c['componentData']['type']==('Image' if locked else 'Button') for c in current)
   rectangles=[]
   for c in current:
    kind=c['componentData']['name'].split()[-1]
    x,y,w,h=map(int,c['bounds']['bounds'].split());assert (w,h)==(60,60)
    assert 20+315*n<=x and x+w<=315+315*n and y+h<=535
    rectangles.append((x,y,w,h))
    if locked:continue
    data=c['componentData']['data'];assert data['numButtonsInGroup']==6 and data['gestureBehaviour']=='Instant'
    assert c['handle remapping']['map']==[{'key':'Data','value':f'Parameter {94+n}'}]
    target=data['buttonId'];direction,speed=divmod(mode,3)
    if kind=='direction':assert target==(1-direction)*3+speed
    else:
     choice=1 if kind=='half' else 2
     assert target==direction*3+(0 if speed==choice else choice)
   assert len(set(rectangles))==3
assert not any(c.get('handle remapping',{}).get('map')==[{'key':'Data','value':'Parameter 6'}] for c in controls)
file_controls=page['tabs'][2]['componentDefinition']['componentsData']
assert any(c.get('handle remapping',{}).get('map')==[{'key':'Data','value':'Parameter 6'}] for c in file_controls)
def bounds(control):
 return tuple(map(int,control['bounds']['bounds'].split()))

def overlaps(a,b):
 x,y,w,h=a
 X,Y,W,H=b
 return x<X+W and X<x+w and y<Y+H and Y<y+h

by_name={c['componentData']['name']:c for c in controls}
for c in controls:
 if c['bounds'].get('additionalInvalidatingHandles'):
  assert c['bounds']['version']==2
  assert c['bounds']['showWhenDataModelInvalid']=='Hide'
  assert all('/Local/' not in h for h in c['bounds']['additionalInvalidatingHandles'])

for n in range(4):
 toggle=by_name[f'drawer{n}']
 assert toggle['handle remapping']['map']==[{'key':'Data','value':f'Parameter {114+n}'}]
 assert toggle['componentData']['data']['numButtonsInGroup']==1
 closed=f'IndexedEnabling/0/2/Parameter {114+n}'
 opened=f'IndexedEnabling/1/2/Parameter {114+n}'
 for name in [f'clear{n}',f'undo{n}',f'level {n}',f'gain {n}']:
  assert by_name[name]['bounds']['additionalInvalidatingHandles']==[closed]
 settings=[c for c in controls if opened in c['bounds'].get('additionalInvalidatingHandles',[])]
 assert len(settings)==29
 transport=[by_name[f'rec{n}'],by_name[f'stop{n}']]
 rec,stop=transport
 for button in transport:
  assert not button['bounds'].get('additionalInvalidatingHandles')
  assert all(not overlaps(bounds(button),bounds(s)) for s in settings)
 assert bounds(stop)==(40+315*n,442,90,90)
 assert bounds(rec)==(141+315*n,382,150,150)
 assert bounds(stop)[1]+bounds(stop)[3]==bounds(rec)[1]+bounds(rec)[3]
 assert not overlaps(bounds(rec),bounds(stop))
 for kind,param in [('slot_sync',102+n),('slot_warp',106+n)]:
  c=by_name[kind+str(n)]
  assert c['handle remapping']['map']==[{'key':'Data','value':f'Parameter {param}'}]
print('PASS native drawer conditions, bottom-aligned STOP and REC/PLAY visible with either drawer state, non-overlapping touch areas, export only in FILES')
print('PASS 72 native playback-button transitions; speed/direction independent, active speed toggles to 1x; locked image-only controls; 60px drawer touch bounds; no FX overlay')
