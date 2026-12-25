"""Exercise boundary cases against the built executable, including archived samples."""
import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import torch
from torch import nn
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'runtime'))
from models import capture, model_for, apply_op, digest
from execute import validate
from run import save

def read(name):
    return json.loads(name.read_text(encoding='utf8'))

def plan(where):
    return subprocess.run([ROOT/'Scheduler.exe','plan','--graph',where/'graph.json',
                           '--profile',where/'profile.json','--out',where],capture_output=True)

class RuntimeCheck(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path=Path(self.tmp.name)
        self.fire=ROOT/'evidence'/'fire_56'
        self.graph=read(self.fire/'graph.json')
        save(self.path/'profile.json',read(self.fire/'profile.json'))

    def submit(self):
        save(self.path/'graph.json',self.graph)
        return plan(self.path)

    def test_reject(self):
        for key,value in [('id',self.graph['input']),('op','Magic'),('inputs',['cat']),
                          ('shape',[-1,3]),('shape',[1,2**30]),('inputs',['typo'])]:
            with self.subTest(key=key,value=value):
                self.graph=read(self.fire/'graph.json')
                self.graph['nodes'][0][key]=value
                self.assertEqual(self.submit().returncode,1)

    def test_missing_profile(self):
        data=read(self.path/'profile.json')
        data['samples']=[]
        save(self.path/'profile.json',data)
        self.assertEqual(self.submit().returncode,1)

    def test_replay(self):
        self.graph['model']='unseen'
        self.assertEqual(self.submit().returncode,0)
        data=read(self.path/'plan.json')
        raw=data['variants']['raw']
        self.assertEqual(raw['op_exact']['candidates'],128)
        self.assertEqual(raw['group_exact']['candidates'],16)
        p=data['plans'][-1]
        validate(self.graph,p,raw,'sync')
        for k in ['queues','members']:
            bad=copy.deepcopy(p)
            bad[k].pop()
            with self.assertRaises((IndexError,ValueError)):
                validate(self.graph,bad,raw,'sync')

    def test_report_mismatch(self):
        self.assertEqual(self.submit().returncode,0)
        data=read(self.fire/'measurements.json')
        data['rows'][0]['queues'][0].reverse()
        save(self.path/'measurements.json',data)
        result=subprocess.run([ROOT/'Scheduler.exe','report','--run',self.path],capture_output=True)
        self.assertEqual(result.returncode,1)

    def test_inplace(self):
        with self.assertRaisesRegex(ValueError,'unsafe inplace'):
            capture(nn.Sequential(nn.ReLU(inplace=True)), torch.randn(1,3,4,4),'unsafe')

    @torch.inference_mode()
    def test_fire_reverse(self):
        model,c=model_for('fire')
        model.eval()
        x=torch.randn(1,c,56,56)
        g,mods=capture(model,x,'fire')
        values={g['input']:x}
        for i in (0,1,4,5,2,3,6):
            n=g['nodes'][i]
            values[n['id']]=apply_op(n,[values[s] for s in n['inputs']],mods)
        torch.testing.assert_close(values[g['output']],model(x))

    def test_evidence(self):
        count=0
        for path in (ROOT/'evidence').glob('*/measurements.json'):
            data=read(path)
            g=read(path.parent/'graph.json')
            batch=read(path.parent/'plan.json')
            self.assertEqual(digest(batch),data['plan_digest'])
            self.assertEqual(data['graph_id'],g['graph_id'])
            self.assertEqual(data['profile_id'],read(path.parent/'profile.json')['profile_id'])
            p={a['id']:a for a in batch['plans']}
            for row in data['rows']:
                item=p[row['id']]
                validate(g,item,batch['variants'][item['variant']],row['mode'])
                self.assertNotIn('error',row)
                self.assertEqual(len(row['samples']),30)
                self.assertEqual(row['queues'],item['queues'])
                count+=1
            if g['model']=='resnet18':
                self.assertEqual(len(data['rows']),20)
                self.assertEqual(len(batch['variants']['folded']['folds']),20)
        self.assertEqual(count,76)

if __name__=='__main__':
    unittest.main()
