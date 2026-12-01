#!/usr/bin/env python3
"""Generate an explicitly unexecuted, reproducible device campaign manifest."""
import argparse,csv,itertools,json,pathlib
p=argparse.ArgumentParser();p.add_argument('--test-host',required=True);p.add_argument('--output',type=pathlib.Path,required=True);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
streams={'p3-aac-320':'https://live1.sr.se/p3-aac-320','p3-mp3-96':'https://live1.sr.se/p3-mp3-96','local-aac':f'http://{a.test_host}:18765/tone.aac','local-mp3':f'http://{a.test_host}:18765/tone.mp3'}
modes=['disabled','enabled-disconnected','enabled-other-page','enabled-audio-page','export-during-playback'];cases=[]
for board,(name,url),screen,mode in itertools.product(['baby','fab4'],streams.items(),['static','scrolling-now-playing'],modes):cases.append(dict(id=f'{board}-{name}-{screen}-{mode}',board=board,firmware='9.0.2',stream=name,url=url,screen=screen,mode=mode,seconds=600,executed=False,physical_access_required=True))
for board,scenario in itertools.product(['baby','fab4'],['network-gap','cpu-stress','extended-playback']):cases.append(dict(id=board+'-'+scenario,board=board,firmware='9.0.2',stream='local-aac' if scenario=='network-gap' else 'p3-aac-320',url=streams['local-aac']+'?pause_at=30&pause_for=5' if scenario=='network-gap' else streams['p3-aac-320'],screen='scrolling-now-playing',mode='enabled-disconnected',seconds=86400 if scenario=='extended-playback' else 600,executed=False,physical_access_required=True))
(a.output/'campaign.json').write_text(json.dumps({'schema':1,'scope':'Prepared, not executed; source URLs contain no credentials','cases':cases},indent=2)+'\n')
with (a.output/'campaign.csv').open('w',newline='') as f:w=csv.DictWriter(f,fieldnames=list(cases[0]));w.writeheader();w.writerows(cases)
print(f'Prepared {len(cases)} unexecuted hardware conditions')
