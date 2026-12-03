"""Inline label colors and native spinbox digit selection in exported Python."""
from pathlib import Path
from types import ModuleType, SimpleNamespace
import importlib.util
import sys
import unittest

ROOT=Path(__file__).resolve().parents[3]
if len(sys.argv)>1 and (Path(sys.argv[1])/'CodeGeneration').is_dir():
    ROOT=Path(sys.argv.pop(1)).resolve()
lv=ModuleType('lvgl')
lv.PART=SimpleNamespace(MAIN=0,ITEMS=1,INDICATOR=2,KNOB=3,SELECTED=4,CURSOR=5)
sys.modules['lvgl']=lv
spec=importlib.util.spec_from_file_location('text_numeric_runtime',ROOT/'CodeGeneration/MicroPython/uicreator_lvgl.py')
runtime=importlib.util.module_from_spec(spec);spec.loader.exec_module(runtime)

class Object:
    def __init__(self):self.calls=[]
    def __getattr__(self,name):
        def method(*args):self.calls.append((name,args))
        return method

class TextNumeric(unittest.TestCase):
    def ui(self):return runtime.UI.__new__(runtime.UI)
    def test_inline_colors_are_applied_without_changing_text(self):
        obj=Object();self.ui()._configure(obj,'text','Ready #ff0000 alarm#',{'recolor':True},0)
        self.assertIn(('set_text',('Ready #ff0000 alarm#',)),obj.calls)
        self.assertIn(('set_recolor',(True,)),obj.calls)
    def test_plain_labels_do_not_require_the_recolor_api(self):
        events=[];obj=SimpleNamespace(set_text=lambda text:events.append(text))
        self.ui()._configure(obj,'text','Plain #ff0000 markup#',{'recolor':False},0)
        self.assertEqual(events,['Plain #ff0000 markup#'])
    def test_missing_recolor_api_reports_a_clear_error(self):
        obj=SimpleNamespace(set_text=lambda text:None)
        with self.assertRaisesRegex(RuntimeError,'set_recolor'):
            self.ui()._configure(obj,'text','Colored',{'recolor':True},0)
    def test_spinbox_initial_digit_and_custom_step_use_native_step(self):
        for step in (1,10,100,1000,25):
            with self.subTest(step=step):
                obj=Object();self.ui()._configure(obj,'spinbox',{'digits':5,'decimalPlaces':2,'step':step,'value':12345},{},0)
                self.assertIn(('set_step',(step,)),obj.calls)
                self.assertIn(('set_value',(12345,)),obj.calls)
                self.assertEqual(sum(name=='set_step' for name,_ in obj.calls),1)

if __name__=='__main__':unittest.main()
