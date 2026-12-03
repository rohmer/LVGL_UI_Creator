"""Property runtime/feature-plan contracts without a firmware or network."""
from pathlib import Path
from types import ModuleType,SimpleNamespace
import copy
import gc
import importlib.util
import sys
import unittest

ROOT=Path(__file__).resolve().parents[3]
if len(sys.argv)>1 and (Path(sys.argv[1])/'CodeGeneration').is_dir():
    ROOT=Path(sys.argv.pop(1)).resolve()
class Obj:
    def __init__(self):self.calls=[]
    def __getattr__(self,name):
        def method(*args):
            self.calls.append((name,args))
            if name.startswith('add_'):return Obj()
        return method
class Style(Obj):pass
class Pointer:
    def __init__(self):self.str_val=None;self.ptr_val=None

lv=ModuleType('lvgl')
lv.color_hex=lambda value:value
lv.font_get_default=lambda:'default-font-sentinel'
lv.C_Pointer=lambda count:[Pointer() for _ in range(count)]
lv.style_t=Style
lv.screen_active=lambda:None
lv.PART=SimpleNamespace(MAIN=0,INDICATOR=1,ITEMS=2,CURSOR=3)
lv.STATE=SimpleNamespace(PRESSED=1,CHECKED=2,DISABLED=4,FOCUSED=8)
sys.modules['lvgl']=lv
spec=importlib.util.spec_from_file_location('widget_property_mpy',ROOT/'CodeGeneration/MicroPython/uicreator_lvgl.py')
runtime=importlib.util.module_from_spec(spec);spec.loader.exec_module(runtime)

class Properties(unittest.TestCase):
    def ui(self):
        value=runtime.UI.__new__(runtime.UI);value._resources=[];value._section_styles=[];value._children=lambda *args:None
        return value
    def test_scale_labels_sections_draw_order_and_descriptor_roots(self):
        ui=self.ui();obj=Obj()
        data={'labels':['Low','High'],'postDraw':True,'ticksOnTop':True,'min':0,'max':100,
            'sections':[{'min':10,'max':80,'styles':{'Main':{'arc_color':0xff336699,'arc_width':7},
                'Indicator':{'text_font':'default','text_color':0xff112233}}}]}
        ui._configure(obj,'scale',data,{},0);calls=dict(obj.calls)
        self.assertEqual(calls['set_post_draw'],(True,));self.assertEqual(calls['set_draw_ticks_on_top'],(True,))
        labels=calls['set_text_src'][0];del data;gc.collect()
        self.assertEqual([p.str_val for p in labels[:-1]],['Low','High']);self.assertIsNone(labels[-1].ptr_val)
        self.assertTrue(any(item is labels for item in ui._resources))
        styles=[item for item in ui._resources if isinstance(item,Style)];self.assertEqual(len(styles),2)
        self.assertIn(('set_arc_width',(7,)),styles[0].calls)
        self.assertIn(('set_arc_color',(0x336699,)),styles[0].calls)
        self.assertIn(('set_text_font',('default-font-sentinel',)),styles[1].calls)
        self.assertEqual(calls['set_section_range'][1:],(10,80))
        self.assertEqual(ui._section_styles,styles)
    def test_calendar_dropdown_and_year_list(self):
        ui=self.ui();obj=Obj();ui._calendar(obj,{'header':'dropdown','yearList':'2028\n2027\n2026'},False)
        self.assertIn(('add_header_dropdown',()),obj.calls)
        self.assertIn(('header_dropdown_set_year_list',('2028\n2027\n2026',)),obj.calls)
        obj=Obj();ui._calendar(obj,{},False);self.assertIn(('add_header_arrow',()),obj.calls)
    def test_section_style_storage_resets_after_screen_deletion(self):
        ui=runtime.UI({});events=[]
        screen=SimpleNamespace(delete=lambda:events.append('screen deleted'))
        style=SimpleNamespace(reset=lambda:events.append('style reset'))
        ui.screens=[screen];ui._section_styles=[style];ui._resources=[style]
        ui.deinit()
        self.assertEqual(events,['screen deleted','style reset'])
        self.assertEqual(ui._section_styles,[]);self.assertEqual(ui._resources,[])
        ui.deinit();self.assertEqual(len(events),2)
    def test_switch_and_label_native_api_calls(self):
        ui=self.ui();obj=Obj();ui._configure(obj,'switch',{'orientation':2},{},0)
        self.assertIn(('set_orientation',(2,)),obj.calls)
        obj=Obj();ui._configure(obj,'text','Three lines',{'maxLines':2},0)
        self.assertIn(('set_max_lines',(2,)),obj.calls)
    def test_led_on_and_off_brightness(self):
        for brightness in (80, 127, 255):
            with self.subTest(brightness=brightness):
                obj=Obj();self.ui()._configure(obj,'led',{'brightness':brightness,'color':0x3399ff},{},0)
                self.assertIn(('set_brightness',(brightness,)),obj.calls)
                self.assertIn(('set_color',(0x3399ff,)),obj.calls)
    def test_minimal_calendar_dropdown_selects_required_code_only(self):
        sys.path.insert(0,str(ROOT/'Runtime/esp32'))
        import feature_plan
        project={'canvas':{'width':320,'height':240},'obj':[{'base':{},'cal':{'header':'dropdown','yearList':'2028\n2027\n2026'}}]}
        plan=feature_plan.analyze_projects([project]);features=set(plan['enabledFeatures'])
        self.assertTrue({'CALENDAR','CALENDAR_HEADER_DROPDOWN','DROPDOWN'}<=features)
        self.assertNotIn('CALENDAR_HEADER_ARROW',features)
        sources=feature_plan.source_plan(plan,ROOT)
        self.assertTrue(any(name.endswith('/lv_calendar_header_dropdown.c') for name in sources))
        self.assertFalse(any(name.endswith('/lv_calendar_header_arrow.c') for name in sources))
        self.assertIn('#define LV_USE_CALENDAR_HEADER_DROPDOWN 1',feature_plan.lvgl_config(plan,ROOT))
        project['obj'][0]['cal']['header']='arrow';plan=feature_plan.analyze_projects([project]);features=set(plan['enabledFeatures'])
        self.assertIn('CALENDAR_HEADER_ARROW',features);self.assertNotIn('CALENDAR_HEADER_DROPDOWN',features)
    def test_scale_section_font_is_seen_by_minimal_feature_analysis(self):
        sys.path.insert(0,str(ROOT/'Runtime/esp32'))
        import feature_plan
        font={'lineHeight':10,'baseLine':0,'dsc':{'bitmap':'8A==','bitmapFmt':2,'bpp':4,'GlyphDsc':[]}}
        project={'canvas':{'width':320,'height':240},'obj':[{'base':{},'scale':{'sections':[{'min':0,'max':100,'styles':{'Indicator':{'text_font':font}}}]}}]}
        plan=feature_plan.analyze_projects([project])
        self.assertEqual(plan['fontAssetCount'],1);self.assertTrue(plan['fontCompressed'])

if __name__=='__main__':unittest.main()
