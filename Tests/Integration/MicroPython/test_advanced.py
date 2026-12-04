"""Advanced control behavior against a bounded LVGL binding test double."""
from pathlib import Path
import copy
import importlib.util
import sys
import types
import unittest
import tempfile
from unittest.mock import patch

from test_runtime import binding, Obj, Event, Timer

ROOT = Path(__file__).resolve().parents[3]


class Matrix(Obj):
    CTRL = types.SimpleNamespace(DISABLED=1, CHECKED=2)
    def __init__(self, parent):
        super().__init__(parent)
        self.controls, self.selected = {}, 0
    def set_map(self, value): self.map = value
    def set_one_checked(self, value): self.one_checked = value
    def set_button_ctrl(self, index, value): self.controls[index] = self.controls.get(index, 0) | value
    def clear_button_ctrl(self, index, value): self.controls[index] = self.controls.get(index, 0) & ~value
    def get_selected_button(self): return self.selected


def document():
    return {"canvas": {"width": 640, "height": 400}, "variables": [
        {"var": {"name": name, "dataType": kind, "default": default, "history": 2,
                 "bindings": [{"screen": 0, "oid": oid, "property": path, "direction": "two-way"}]}}
        for name, kind, default, oid, path in [
            ("radioSelection", 1, 0, 1, "/radioGroup/selected"),
            ("checkboxValue", 2, False, 2, "/checkboxButton/checked"),
            ("nestedValue", 2, True, 3, "/labeledCheckbox/checked"),
            ("chosenDate", 0, "2028-02-29", 4, "/datePicker/date"),
            ("menuSelection", 1, 1, 5, "/menu/selected")]], "obj": [
        {"oid": 1, "par": -1, "base": {}, "radioGroup": {"title": "Location", "selected": 0,
            "options": [{"text": "New York"}, {"text": "Paris"}, {"text": "London", "disabled": True}]}},
        {"oid": 2, "par": -1, "base": {}, "checkboxButton": {"text": "4 Star", "checked": False}},
        {"oid": 3, "par": -1, "base": {}, "labeledCheckbox": {"text": "2 Queen", "description": "Breakfast included", "checked": True}},
        {"oid": 4, "par": -1, "base": {}, "datePicker": {"date": "2028-02-29", "format": "dd/mm/yyyy",
            "minDate": "2028-01-01", "maxDate": "2028-12-31", "firstDay": 1}},
        {"oid": 5, "par": -1, "base": {}, "menu": {"title": "Menu", "selected": 1, "items": [
            {"id": 1, "parent": 0, "text": "Books"}, {"id": 2, "parent": 0, "text": "Music"},
            {"id": 3, "parent": 2, "text": "Jazz"}, {"id": 4, "parent": 2, "text": "Disabled", "disabled": True}]}}
    ]}


class AdvancedTests(unittest.TestCase):
    def setUp(self):
        Obj.created.clear()
        Timer.created.clear()
        self.lv = binding()
        self.lv.FLEX_FLOW = types.SimpleNamespace(COLUMN=1, ROW=2, ROW_WRAP=3)
        self.lv.EVENT.KEY, self.lv.EVENT.DELETE = 7, 8
        self.lv.EVENT.STYLE_CHANGED = 9
        self.lv.KEY = types.SimpleNamespace(ESC=27)
        self.lv.TEXT_ALIGN = types.SimpleNamespace(CENTER=1)
        self.lv.buttonmatrix = Matrix
        Obj.set_style_pad_all = lambda obj, value, selector: None
        Obj.set_flex_grow = lambda obj, value: setattr(obj, "grow", value)
        Obj.update_layout = lambda obj: None
        Obj.get_width = lambda obj: obj.width
        Obj.get_height = lambda obj: obj.height
        Obj.get_screen = lambda obj: obj if obj.parent is None else obj.parent.get_screen()
        default_font = self.lv.font_montserrat_14
        Obj.get_style_text_font = lambda obj, selector: obj.styles.get(("text_font", selector), obj.parent.get_style_text_font(selector) if obj.parent is not None else default_font)
        Obj.send_event = lambda obj, code, parameter: obj.emit(code)
        Event.get_key = lambda event: 27
        self.original_delete = Obj.delete
        def deleting(obj):
            if not obj.deleted:
                obj.emit(8)
                self.original_delete(obj)
        Obj.delete = deleting
        sys.modules["lvgl"] = self.lv
        sys.modules.pop("uicreator_advanced", None)
        spec = importlib.util.spec_from_file_location("advanced_runtime_test", ROOT / "CodeGeneration/MicroPython/uicreator_lvgl.py")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        self.UI = module.UI

    def tearDown(self):
        Obj.delete = self.original_delete
        sys.modules.pop("lvgl", None)
        sys.modules.pop("uicreator_advanced", None)

    def clock_document(self, **options):
        return {"canvas": {"width": 320, "height": 240}, "obj": [
            {"oid": 7, "par": -1, "base": {}, "clock": options}]}

    def test_clock_formats_refresh_and_midnight(self):
        local = [2028, 2, 29, 0, 5, 0, 1, 60]
        with patch("time.localtime", side_effect=lambda: tuple(local)):
            ui = self.UI(self.clock_document()).load()
            clock = ui.get_object(0, 7)
            label = ui.get_advanced_part(clock, "Label")
            self.assertIs(label, ui.get_advanced_part(clock, "Display"))
            self.assertEqual(ui.get_advanced_value(clock), "12:05 AM")
            self.assertIsNone(ui._clock_font)
            self.assertNotIn(("text_font", 0), label.styles)
            self.assertEqual(len(Timer.created), 1)
            timer = Timer.created[0]
            self.assertEqual(timer.period, 30000)
            ui.set_clock_format(clock, True, False)
            self.assertEqual(label.get_text(), "00:05")
            ui.set_clock_format(clock, False, True)
            self.assertEqual(label.get_text(), "12:05 AM\n2028-02-29")
            local[3] = 12
            timer.callback(timer)
            self.assertEqual(label.get_text(), "12:05 PM\n2028-02-29")
            local[3] = 23
            ui.refresh_clock(clock)
            self.assertEqual(label.get_text(), "11:05 PM\n2028-02-29")
            ui.set_clock_format(clock, True, True)
            self.assertEqual(label.get_text(), "23:05\n2028-02-29")
            local[:] = [2028, 3, 1, 0, 0, 0, 2, 61]
            timer.callback(timer)
            self.assertEqual(label.get_text(), "00:00\n2028-03-01")
            with self.assertRaises(ValueError): ui.set_advanced_value(clock, "12:00")
            with self.assertRaises(ValueError): ui.set_clock_format(clock, 1, False)
            ui.deinit()
            self.assertTrue(timer.deleted)
            self.assertEqual(ui._timers, [])

    def test_clock_no_unchanged_redraw_and_delete_releases_timer(self):
        with patch("time.localtime", return_value=(2028, 2, 29, 14, 9, 0, 1, 60)):
            ui = self.UI(self.clock_document(use24Hour=True)).load()
            clock = ui.get_object(0, 7)
            label = ui.get_advanced_part(clock, "Label")
            timer = Timer.created[0]
            writes = []
            setter = label.set_text
            label.set_text = lambda text: (writes.append(text), setter(text))
            timer.callback(timer)
            self.assertEqual(writes, [])
            clock.delete()
            self.assertTrue(timer.deleted)
            self.assertEqual(ui._timers, [])
            self.assertEqual(ui._advanced.entries, [])
            timer.callback(timer)  # A stale queued callback never accesses a deleted label.
            self.assertEqual(writes, [])
            ui.deinit()

    def test_clock_unavailable_source_and_invalid_date(self):
        with patch("time.localtime", side_effect=OSError("RTC unavailable")):
            ui = self.UI(self.clock_document(showDate=True)).load()
            clock = ui.get_object(0, 7)
            self.assertEqual(ui.get_advanced_value(clock), "--:--\n---- -- --")
            with patch("time.localtime", return_value=(2027, 2, 29, 14, 9, 0, 1, 60)):
                ui.refresh_clock(clock)
                self.assertEqual(ui.get_advanced_value(clock), "--:--\n---- -- --")
            ui.deinit()

    def test_compact_clock_font_is_shared_and_outlives_labels(self):
        self.lv.STYLE = types.SimpleNamespace(TEXT_FONT="text_font")
        Obj.remove_local_style_prop = lambda obj, prop, selector: obj.styles.pop((prop, selector), None)
        fonts, destroyed = [], []
        def load(buffer, size):
            self.assertEqual(size, len(buffer))
            self.assertIn(b"head", buffer[:12])
            font = object()
            fonts.append((buffer, font))
            return font
        def destroy(font):
            self.assertTrue(all(obj.deleted for obj in Obj.created if obj.styles.get(("text_font", 0)) is font))
            destroyed.append(font)
        self.lv.binfont_create_from_buffer = load
        self.lv.binfont_destroy = destroy
        try:
            with tempfile.TemporaryDirectory() as directory:
                (Path(directory) / "clock_font.bin").write_bytes((ROOT / "LVSerial/Serialization/ClockFont.bin").read_bytes())
                document = self.clock_document(useCompactFont=True, compactFontAsset="clock_font.bin")
                other = copy.deepcopy(document["obj"][0]);other["oid"] = 8;document["obj"].append(other)
                ui = self.UI(document, asset_root=directory).load()
                first, second = ui.get_object(0, 7), ui.get_object(0, 8)
                self.assertEqual(len(fonts), 1)
                self.assertIs(ui.get_advanced_part(first, "Label").styles["text_font", 0], fonts[0][1])
                self.assertIs(ui.get_advanced_part(second, "Label").styles["text_font", 0], fonts[0][1])
                ui.set_clock_compact_font(first, False)
                self.assertNotIn(("text_font", 0), ui.get_advanced_part(first, "Label").styles)
                ui.set_clock_compact_font(first, True)
                self.assertEqual(len(fonts), 1)
                first.delete()
                self.assertEqual(destroyed, [])
                ui.deinit()
                self.assertEqual(destroyed, [fonts[0][1]])
                self.assertIsNone(ui._clock_font)
                ui.deinit()
                self.assertEqual(len(destroyed), 1)
        finally:
            del Obj.remove_local_style_prop

    def test_compact_clock_requires_enabled_loader_and_exported_asset(self):
        with self.assertRaisesRegex(ValueError, "not included"):
            self.UI(self.clock_document(useCompactFont=True)).load()
        with self.assertRaisesRegex(RuntimeError, "LV_USE_FS_MEMFS"):
            self.UI(self.clock_document(useCompactFont=True, compactFontAsset="clock_font.bin")).load()

    def test_date_popup_inherits_owner_font_without_replacing_child_overrides(self):
        ui = self.UI(document()).load()
        date = ui.get_object(0, 4)
        selected, replacement, child = object(), object(), object()
        date.set_style_text_font(selected, 0)
        ui.open_date_picker(date)
        popup = ui.get_advanced_part(date, "Popup")
        calendar = ui.get_advanced_part(date, "Calendar")
        self.assertIs(popup.styles["text_font", 0], selected)
        calendar.set_style_text_font(child, 0)
        popup.set_style_text_font(child, 4)
        date.set_style_text_font(replacement, 0)
        date.emit(self.lv.EVENT.STYLE_CHANGED)
        self.assertIs(popup.styles["text_font", 0], replacement)
        self.assertIs(calendar.styles["text_font", 0], child)
        self.assertIs(popup.styles["text_font", 4], child)
        ui.close_date_picker(date)
        ui.open_date_picker(date)
        self.assertIs(popup.styles["text_font", 0], replacement)
        ui.deinit()

    def test_radio_exclusivity_disabled_and_root_events(self):
        ui = self.UI(document()).load()
        radio = ui.get_object(0, 1)
        events = []
        ui._on(radio, lambda event: events.append(ui.get_advanced_value(radio)), self.lv.EVENT.VALUE_CHANGED)
        ui.get_advanced_part(radio, "Option1").emit(self.lv.EVENT.CLICKED)
        self.assertEqual(ui.get_advanced_value(radio), 1)
        self.assertEqual(events, [1])
        self.assertFalse(ui.get_advanced_part(radio, "Option0").has_state(self.lv.STATE.CHECKED))
        with self.assertRaises(ValueError): ui.set_advanced_value(radio, 2)
        self.assertEqual(ui.get_advanced_value(radio), 1)
        ui.deinit()

    def test_checkbox_card_label_and_native_checkbox_share_state(self):
        ui = self.UI(document()).load()
        checkbox, nested = ui.get_object(0, 2), ui.get_object(0, 3)
        self.assertFalse(ui.get_advanced_value(checkbox))
        self.assertTrue(ui.get_advanced_value(nested))
        nested.emit(self.lv.EVENT.CLICKED)
        self.assertFalse(ui.get_advanced_value(nested))
        native = ui.get_advanced_part(nested, "Checkbox")
        native.add_state(self.lv.STATE.CHECKED)
        native.emit(self.lv.EVENT.VALUE_CHANGED)
        self.assertTrue(ui.get_advanced_value(nested))
        self.assertEqual(ui.get_advanced_part(nested, "Description").text, "Breakfast included")
        ui.deinit()

    def test_leap_date_first_weekday_selection_range_and_popup_dismissal(self):
        ui = self.UI(document()).load()
        date = ui.get_object(0, 4)
        self.assertIsNone(ui.get_advanced_part(date, "Popup"))
        self.assertEqual(ui.get_advanced_part(date, "Label").text, "29/02/2028")
        with self.assertRaises(ValueError): ui.set_advanced_value(date, "2028-02-30")
        with self.assertRaises(ValueError): ui.set_advanced_value(date, "2029-01-01")
        self.assertEqual(ui.get_advanced_value(date), "2028-02-29")
        ui.open_date_picker(date)
        popup = ui.get_advanced_part(date, "Popup")
        matrix = ui.get_advanced_part(date, "Days")
        state = ui._advanced._find(date)[1]
        self.assertEqual(matrix.map[0].str_val, "Mo")
        self.assertEqual(state["dates"][8], "2028-02-01")  # February begins Tuesday.
        matrix.selected = state["dates"].index("2028-02-16")
        matrix.emit(self.lv.EVENT.VALUE_CHANGED)
        self.assertEqual(ui.get_advanced_value(date), "2028-02-16")
        self.assertTrue(popup.has_flag(Obj.FLAG.HIDDEN))
        ui.open_date_picker(date)
        popup.emit(self.lv.EVENT.CLICKED)
        self.assertTrue(popup.has_flag(Obj.FLAG.HIDDEN))
        ui.open_date_picker(date)
        matrix.emit(self.lv.EVENT.KEY)
        self.assertTrue(popup.has_flag(Obj.FLAG.HIDDEN))
        root_count = len(ui._resources)
        for unused in range(12): ui.get_advanced_part(date, "Next").emit(self.lv.EVENT.CLICKED)
        self.assertEqual(len(ui._resources), root_count)
        ui.deinit()
        self.assertTrue(popup.deleted)

    def test_menu_nested_navigation_disabled_selection_and_back(self):
        ui = self.UI(document()).load()
        menu = ui.get_object(0, 5)
        leaf = ui.get_advanced_part(menu, "Item3")
        self.assertTrue(leaf.has_flag(Obj.FLAG.HIDDEN))
        ui.get_advanced_part(menu, "Item2").emit(self.lv.EVENT.CLICKED)
        self.assertFalse(leaf.has_flag(Obj.FLAG.HIDDEN))
        ui.get_advanced_part(menu, "Item4").emit(self.lv.EVENT.CLICKED)
        self.assertEqual(ui.get_advanced_value(menu), 1)
        leaf.emit(self.lv.EVENT.CLICKED)
        self.assertEqual(ui.get_advanced_value(menu), 3)
        ui.get_advanced_part(menu, "Back").emit(self.lv.EVENT.CLICKED)
        self.assertTrue(leaf.has_flag(Obj.FLAG.HIDDEN))
        ui.deinit()

    def test_date_popup_fits_a_small_device_screen(self):
        project = document()
        project["canvas"] = {"width": 320, "height": 240}
        ui = self.UI(project).load()
        date = ui.get_object(0, 4)
        ui.open_date_picker(date)
        calendar = ui.get_advanced_part(date, "Calendar")
        self.assertEqual(calendar.width, 280)
        self.assertEqual(calendar.height, 224)
        self.assertEqual(ui.get_advanced_part(date, "Days").grow, 1)
        ui.deinit()

    def test_invalid_model_rolls_back_every_created_object(self):
        project = document()
        project["obj"][4]["menu"]["items"][1]["parent"] = 3
        ui = self.UI(project)
        with self.assertRaises(ValueError): ui.load()
        self.assertFalse(ui.screens)
        self.assertTrue(all(obj.deleted for obj in Obj.created if obj is not self.lv.current))

    def test_two_way_bindings_reject_invalid_changes_before_history_or_fanout(self):
        ui = self.UI(document()).load()
        radio, date, menu = ui.get_object(0, 1), ui.get_object(0, 4), ui.get_object(0, 5)
        ui.set_variable("radioSelection", 1)
        self.assertEqual(ui.get_advanced_value(radio), 1)
        history = ui.get_history("radioSelection")
        with self.assertRaises(ValueError): ui.set_variable("radioSelection", 2)
        self.assertEqual(ui.get_variable("radioSelection"), 1)
        self.assertEqual(ui.get_history("radioSelection"), history)
        ui.set_variable("chosenDate", "2028-03-15")
        self.assertEqual(ui.get_advanced_value(date), "2028-03-15")
        with self.assertRaises(ValueError): ui.set_variable("chosenDate", "2028-02-30")
        self.assertEqual(ui.get_variable("chosenDate"), "2028-03-15")
        ui.set_variable("menuSelection", 3)
        self.assertFalse(ui.get_advanced_part(menu, "Item3").has_flag(Obj.FLAG.HIDDEN))
        ui.get_advanced_part(menu, "Item1").emit(self.lv.EVENT.CLICKED)
        self.assertEqual(ui.get_variable("menuSelection"), 1)
        checkbox = ui.get_object(0, 2)
        checkbox.emit(self.lv.EVENT.CLICKED)
        self.assertTrue(ui.get_variable("checkboxValue"))
        ui.deinit()


if __name__ == "__main__": unittest.main()
