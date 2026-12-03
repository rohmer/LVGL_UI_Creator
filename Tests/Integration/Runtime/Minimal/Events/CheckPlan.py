"""Validate the generated event fixture's actual source/feature closure."""
import json
from pathlib import Path
import sys

root=Path(sys.argv[1])
plan=json.loads((root/'features.json').read_text())
assert set(plan['enabledFeatures'])=={'BUTTON','LABEL','TEXTAREA','FLEX'},plan['enabledFeatures']
assert set(plan['customFeatures'])=={'LVSERIAL_USE_TEXTBOX'},plan['customFeatures']
sources=(root/'cmake/project_sources.cmake').read_text()
for required in ('/widgets/button/','/widgets/label/','/widgets/textarea/','/layouts/flex/',
                 'Serialization/InteractionActions.cpp','Runtime/common/Runtime.cpp','AdvancedKeyboard/src/TextareaInputMode.c'):
    assert required in sources,required
for excluded in ('/widgets/chart/','/widgets/slider/','/widgets/dropdown/','/widgets/keyboard/',
                 '/widgets/buttonmatrix/','/widgets/checkbox/','/widgets/table/','/widgets/image/',
                 '/libs/qrcode/','AdvancedKeyboard/src/Keyboard.cpp','PredictionModel.cpp','Xml.cpp'):
    assert excluded not in sources,excluded
assert (root/'vendor/LVSerial/Serialization/InteractionEvents.h').is_file()
print('Only button/label/textarea/flex plus Text box and native event infrastructure are selected')
