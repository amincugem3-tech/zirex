"""Exercise the part, analysis and exchange tools against installed binaries."""

import argparse
import hashlib
import pathlib
import subprocess
import tempfile
import json
import zipfile

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument("agent", type=pathlib.Path)
parser.add_argument("--freecad", type=pathlib.Path)
options=parser.parse_args()
exe=options.agent.resolve(strict=True)
with tempfile.TemporaryDirectory(prefix="Zerix assembly ") as folder:
    root=pathlib.Path(folder)
    seen=set()
    count=0

    def call(tool,bad=False,**args):
        global count
        count+=1
        command=[exe,"--workspace",str(root)]
        if options.freecad:
            command.extend(["--freecad",str(options.freecad.resolve(strict=True))])
        p=subprocess.run([*command,"call","zerix_"+tool],input=json.dumps(args).encode(),
                         capture_output=True,timeout=140)
        s=p.stdout.decode("utf-8")
        assert p.returncode==int(bad),(p.returncode,s[:200],p.stderr[:100])
        try:r=json.loads(s)
        except Exception as exc:raise ValueError((tool,s)) from exc
        assert r['ok']==(not bad),(tool,args,r)
        assert folder not in s
        if not bad:
            seen.add(tool)
            if 'output' in args:
                assert r['output']==args['output']
                content=(root/r['output']).read_bytes()
                assert len(content)==r['bytes'] and hashlib.sha256(content).hexdigest()==r['sha256']
        print(tool,'reject' if bad else 'ok',flush=True)
        return r
    plate='پایه.zirex'
    data=call('part',output=plate)
    assert abs(data['volumeMm3']-40000)<1.e-6 and data['revision']==0
    assert not call('inspect',input=plate)['canUndo']
    call('part',output='file.exe',bad=True)
    call('part',output='bad.zirex',profile='cylinder',width=20,bad=True)
    call('part',output='bad.zirex',holes=3.5,bad=True)
    p=call('preview',input=plate,text='ضخامت را به ۱۲ میلی‌متر برسان')
    assert p['thicknessMm']==12
    q=call('propose',input=plate,id='abc',baseRevision=0,value=1.2,unit='cm')
    assert q['thicknessMm']==12
    call('propose',input=plate,id='abc',baseRevision=1,value=12,bad=True)
    p2='v2.zirex'
    call('part_edit',input=plate,baseRevision=1,output=p2,thickness=12,bad=True)
    data=call('part_edit',input=plate,baseRevision=0,output=p2,thickness=12)
    assert data['revision']==1 and abs(data['volumeMm3']-48000)<1.e-6 and data['canUndo']
    undo=call('history',input=p2,baseRevision=1,action='undo',output='undo.zirex')
    assert abs(undo['volumeMm3']-40000)<1.e-6 and undo['canRedo'] and undo['revision']==2
    redo=call('history',input='undo.zirex',baseRevision=2,action='redo',output='redo.zirex')
    assert abs(redo['volumeMm3']-48000)<1.e-6 and redo['revision']==3
    assert call('inspect',input=plate)['revision']==0
    for ext in ['svg','scad','stl','dxf','glb','step','3mf','zirex']:
        call('convert',input=plate,output='part.'+ext,dimensioned=(ext=='svg'))
    assert call('inspect',input='part.step')['solids']==1
    call('convert',input='part.step',output='bad.scad',bad=True)
    call('convert',input='part.step',output='bad.zirex',bad=True)
    bracket=call('sample',name='bracket',output='bracket.zasm')
    assert bracket['parts'][0]['constraints'][0]['a']>=1
    b=call('dimension',input='bracket.zasm',id=1,rule=3,value=80,output='bracket2.zasm')
    assert abs(b['volumeSumMm3']-27500)<1.e-6
    call('profile',input='bracket2.zasm',id=1,output='bracket.dxf')
    stage='stage.zasm'
    s=call('sample',name='stage',output=stage)
    assert s['parts'][5]['mate']=='Slider'
    s=call('study',input=stage,joint=6,moving=6,fixed=5)
    assert len(s['rows'])==12 and s['contacts']==s['interferences']==1
    assert abs(call('mass',input=stage)['massG']-834.0727)<1.e-4
    s=call('scan',input=stage)
    assert s['pairs']==105 and s['complete']
    s=call('joint',id=6,input=stage,output='stop.zasm',value=110)
    assert s['parts'][5]['travel']==110
    s=call('pair',input='stop.zasm',a=6,b=5)
    assert abs(s['overlapMm3']-6961.37167)<1.e-4
    common=call('boolean',input='stop.zasm',operation='common',a=6,b=5,output='overlap.step')
    assert abs(common['volumeMm3']-s['overlapMm3'])<1.e-4
    s=call('extract',input=stage,id=6,output='slider.step')
    assert abs(call('inspect',input='slider.step')['volumeMm3']-s['volumeMm3'])<1.e-4
    for ext in ['svg','csv','glb','stl','step','3mf','zasm']:
        call('convert',input=stage,output='table.'+ext)
    with zipfile.ZipFile(root/'table.3mf') as z:assert z.testzip() is None
    if options.freecad:
        d=call('freecad',input=plate,output='component.FCStd')
        assert abs(d['volumeMm3']-40000)<1.e-6
        with zipfile.ZipFile(root/'component.FCStd') as z:
            assert z.testzip() is None and 'Document.xml' in z.namelist()
    else:
        call('freecad',input=plate,output='component.FCStd',bad=True)
    assert len(seen)==17+int(bool(options.freecad)),seen
    print('Passed',count,'calls for',len(seen),'tools')
