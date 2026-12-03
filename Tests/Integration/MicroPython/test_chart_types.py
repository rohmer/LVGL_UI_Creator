"""Chart type compatibility with the pinned LVGL 9.3 MicroPython binding."""
import unittest
from test_widget_properties import Obj, runtime


class ChartTypeTests(unittest.TestCase):
    def test_named_bar_uses_binding_bar_enum(self):
        obj = Obj()
        runtime.UI({})._chart(obj, {'chartType': 'bar', 'type': 3,
                                  'series': [{'y': [10, 20]}]})
        self.assertIn(('set_type', (2,)), obj.calls)
        self.assertTrue(any(name == 'set_series_value_by_id' for name, _ in obj.calls))
        self.assertFalse(any(name == 'set_series_value_by_id2' for name, _ in obj.calls))

    def test_named_scatter_uses_xy_setter_despite_native_enum(self):
        obj = Obj()
        runtime.UI({})._chart(obj, {'chartType': 'scatter', 'type': 5,
                                  'series': [{'x': [5, 6], 'y': [10, 20]}]})
        self.assertIn(('set_type', (3,)), obj.calls)
        self.assertTrue(any(name == 'set_series_value_by_id2' for name, _ in obj.calls))

    def test_unsupported_chart_types_fail_before_native_mutation(self):
        for name in ('curve', 'stacked', 'unknown'):
            with self.subTest(chart_type=name):
                obj = Obj()
                with self.assertRaisesRegex(ValueError, 'Chart type requires LVGL 9.5'):
                    runtime.UI({})._chart(obj, {'chartType': name})
                self.assertEqual(obj.calls, [])

    def test_named_cover_uses_binding_image_enum(self):
        obj = Obj()
        runtime.UI({})._configure_image(obj, {'kind': 'text', 'source': 'Image', 'imageFit': 'cover', 'innerAlign': 15})
        self.assertIn(('set_inner_align', (14,)), obj.calls)


if __name__ == '__main__':
    unittest.main()
