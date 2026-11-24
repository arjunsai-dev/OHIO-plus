import csv
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec=importlib.util.spec_from_file_location('analysis',Path(__file__).resolve().parents[1]/'scripts'/'analyze.py')
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)

class AnalysisTest(unittest.TestCase):
    def test_scope_separation_speedup_and_calibration(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'data.csv'
            fields=['logical_nodes','ranks','nodes','ppn','bytes','algorithm','selected','max_rank_us',
                    'setup_us','calibration_us','shared_send_bytes','shared_recv_bytes','local_scratch_bytes']
            with p.open('w',newline='') as f:
                w=csv.DictWriter(f,fieldnames=fields);w.writeheader()
                for logical,alg,times in [('0','mpi',[10,20,30]),('0','v3',[5,10,15]),('1','v3',[100])]:
                    for t in times:
                        row=dict.fromkeys(fields,0)
                        row.update(logical_nodes=logical,ranks=8,nodes=4,ppn=2,bytes=64,algorithm=alg,selected=alg,
                                   max_rank_us=t,calibration_us=50)
                        w.writerow(row)
            rows=module.summarize([p])
            v3=next(r for r in rows if r['algorithm']=='v3' and r['logical_nodes']=='0')
            self.assertEqual(v3['speedup_vs_mpi'],2)
            self.assertEqual(v3['latency_reduction_pct'],50)
            self.assertEqual(v3['median_calibration_us'],50)
            self.assertEqual(v3['samples'],3)
            self.assertEqual(next(r for r in rows if r['logical_nodes']=='1')['speedup_vs_mpi'],'')

if __name__=='__main__':unittest.main()
