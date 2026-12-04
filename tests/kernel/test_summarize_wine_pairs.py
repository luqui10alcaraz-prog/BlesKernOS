#!/usr/bin/env python3
import tempfile
import unittest
from pathlib import Path
from test_compare_wine_io import make_run
from summarize_wine_pairs import summarize

class Tests(unittest.TestCase):
    def setUp(self):
        t=tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.root=Path(t.name)
    def pair(self,n,**kwargs):
        a,b=self.root/f"a{n}",self.root/f"b{n}"
        make_run(a,kernel="old")
        make_run(b,kernel="new",**kwargs)
        return a,b
    def test_medians(self):
        a=self.pair(1,end_count=20)
        b=self.pair(2,end_count=24)
        r=summarize([a,b])
        m=r["metrics"]["wr_operations"]
        self.assertEqual((m["control_median"],m["candidate_median"],m["paired_delta_median"]),(15,12,-3))
        self.assertEqual(m["candidate_range"],[10,14])
        self.assertEqual(r["valid_pairs"],2)
    def test_failure_visible(self):
        r=summarize([self.pair(1),self.pair(2,result="FAIL")])
        self.assertEqual(r["valid_pairs"],1)
        self.assertEqual(r["rejected_pairs"][0]["errors"][0]["side"],"candidate")
    def test_duplicate(self):
        a=self.pair(1)
        with self.assertRaisesRegex(ValueError,"duplicate"):summarize([a,a])
    def test_config_change(self):
        with self.assertRaisesRegex(ValueError,"configuration changed"):summarize([self.pair(1),self.pair(2,ram=128)])
    def test_no_valid_pair(self):
        r=summarize([self.pair(1,result="FAIL")])
        self.assertEqual(r["metrics"],{})

    def test_runtime_image_comparison_requires_explicit_declaration(self):
        a,b=self.root/"reference",self.root/"module-candidate"
        make_run(a)
        make_run(b,base="changed",end_count=14)
        with self.assertRaisesRegex(ValueError,"uncontrolled differences: base_image_sha256"):
            summarize([(a,b)])
        result=summarize([(a,b)],vary="base_image_sha256")
        self.assertEqual(result["valid_pairs"],1)
        self.assertEqual(result["metrics"]["wr_operations"]["paired_delta_median"],-11)
        self.assertEqual(result["varied"],"base_image_sha256")

    def test_runtime_image_does_not_allow_kernel_change(self):
        with self.assertRaisesRegex(ValueError,"uncontrolled differences: kernel"):
            summarize([self.pair(1,base="changed")],vary="base_image_sha256")

    def test_runtime_image_must_actually_differ(self):
        a,b=self.root/"reference",self.root/"duplicate-image"
        make_run(a)
        make_run(b)
        with self.assertRaisesRegex(ValueError,"expected distinct base_image_sha256"):
            summarize([(a,b)],vary="base_image_sha256")
if __name__=="__main__":unittest.main()
