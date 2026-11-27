#!/usr/bin/env python3
"""Validate native playback button routing, visibility and independent axes."""
from pathlib import Path
import json
root=Path(__file__).resolve().parents[1]
page=json.loads((root/'skins/TUI.json').read_text())['pageData']
controls=page['tabs'][0]['componentDefinition']['componentsData']
fx=[c for c in controls if c['componentData']['name'].startswith('fx ')]
assert len(fx)==144
assert not any(c['value']['componentsData'][0]['componentData']['type']=='MenuOverlay' for c in page['componentDefinitions']['localComponentDefinitions'])

def visible(c,n,mode,locked):
 for condition in c['bounds']['additionalInvalidatingHandles']:
  typ,index,count,handle=condition.split('/')
  assert typ=='IndexedEnabling'
  param=int(handle.split()[1]);value=mode if param==94+n else locked if param==98+n else None
  assert value is not None
  if value!=int(index):return False
 return True

for n in range(4):
 group=[c for c in fx if c['componentData']['name'].split()[2 if c['componentData']['name'].startswith('fx locked') else 1]==str(n)]
 assert len(group)==36
 for mode in range(6):
  for locked in (0,1):
   current=[c for c in group if visible(c,n,mode,locked)]
   assert len(current)==3
   assert all(c['componentData']['type']==('Image' if locked else 'Button') for c in current)
   rectangles=[]
   for c in current:
    kind=c['componentData']['name'].split()[-1]
    x,y,w,h=map(int,c['bounds']['bounds'].split());assert (w,h)==(60,60)
    assert 20+315*n<=x and x+w<=315+315*n and y+h<=535
    # Side touch areas must not overlap REC/PLAY or STOP.
    for rx,ry,rw,rh in [(20+315*n+73,375,150,150),(20+315*n+103,283,90,90)]:
     assert x+w<=rx or rx+rw<=x or y+h<=ry or ry+rh<=y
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
print('PASS 72 native playback-button transitions; speed/direction independent, active speed toggles to 1x; locked image-only controls; non-overlapping 60px touch bounds; no FX overlay')
