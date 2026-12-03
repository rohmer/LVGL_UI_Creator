from pathlib import Path
import importlib.util
import sys
import types
import unittest

ROOT = Path(__file__).resolve().parents[3]
if len(sys.argv)>1 and (Path(sys.argv[1])/'CodeGeneration').is_dir():
    ROOT=Path(sys.argv.pop(1)).resolve()


class Object:
    def __init__(self, parent=None):
        self.calls=[]
        self.parent=parent

    def __getattr__(self, name):
        def method(*args):
            self.calls.append((name,args))
            if name=='get_width': return 20
            if name=='get_height': return 8
        return method


lv=types.ModuleType('lvgl')
lv.color_hex=lambda value:value
lv.obj=types.SimpleNamespace(FLAG=types.SimpleNamespace(IGNORE_LAYOUT=1, CLICKABLE=2, SCROLLABLE=4))
lv.ALIGN=types.SimpleNamespace(CENTER=5)
lv.PART=types.SimpleNamespace(MAIN=0,ITEMS=1,INDICATOR=2,CURSOR=3)
sys.modules['lvgl']=lv
spec=importlib.util.spec_from_file_location('needle_runtime',ROOT/'CodeGeneration/MicroPython/uicreator_lvgl.py')
runtime=importlib.util.module_from_spec(spec);spec.loader.exec_module(runtime)


class ScaleNeedles(unittest.TestCase):
    def configure(self, data):
        created=[]
        def image(parent):
            value=Object(parent);created.append(value);return value
        lv.image=image;lv.line=image
        ui=runtime.UI.__new__(runtime.UI)
        ui._resources=[];ui._section_styles=[]
        ui._children=lambda *args:None
        ui._set_image_source=lambda source,setter:setter(source['mpyAsset'])
        obj=Object();ui._configure(obj,'scale',data,{},0)
        return obj,created

    def test_image_pivot_and_scale_value(self):
        obj,needles=self.configure({'needleType':'image','value':37,'needleImage':{'mpyAsset':'needle.bin'},'needlePivot':{'x':2,'y':3}})
        self.assertEqual(len(needles),1)
        needle=needles[0]
        self.assertIn(('set_src',('needle.bin',)),needle.calls)
        self.assertIn(('set_pivot',(2,3)),needle.calls)
        self.assertIn(('align',(lv.ALIGN.CENTER,8,1)),needle.calls)
        self.assertIn(('set_image_needle_value',(needle,37)),obj.calls)
        self.assertNotIn('set_line_needle_value',[name for name,args in obj.calls])

    def test_no_needle_creates_no_child_even_with_a_remembered_image(self):
        obj,needles=self.configure({'needleType':'none','variant':'gauge','needleImage':{'mpyAsset':'unused.bin'}})
        self.assertEqual(needles,[])

    def test_line_and_legacy_gauge_keep_line_behavior(self):
        for data in ({'needleType':'line','value':12},{'variant':'gauge','value':12}):
            with self.subTest(data=data):
                obj,needles=self.configure(data)
                self.assertEqual(len(needles),1)
                self.assertIn(('set_line_needle_value',(needles[0],50,12)),obj.calls)


if __name__=='__main__':
    unittest.main()
