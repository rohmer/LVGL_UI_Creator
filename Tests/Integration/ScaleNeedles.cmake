if(TARGET UICreatorScaleNeedlesBackendTests OR NOT TARGET UICreatorCodeGeneration)
    return()
endif()
add_executable(UICreatorScaleNeedlesBackendTests "${CMAKE_CURRENT_LIST_DIR}/ScaleNeedles.cpp")
target_link_libraries(UICreatorScaleNeedlesBackendTests PRIVATE UICreatorCodeGeneration LVGLRuntime::Runtime LVSerial)
target_compile_features(UICreatorScaleNeedlesBackendTests PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(UICreatorScaleNeedlesBackendTests PRIVATE /utf-8)
endif()
set(scale_needles_output "${PROJECT_BINARY_DIR}/scale-needles")
add_custom_command(OUTPUT "${scale_needles_output}/c/ui.c" "${scale_needles_output}/c/ui_assets.c" "${scale_needles_output}/c/ui.h"
    COMMAND UICreatorScaleNeedlesBackendTests "${scale_needles_output}"
    DEPENDS UICreatorScaleNeedlesBackendTests VERBATIM)
add_executable(UICreatorScaleNeedlesGeneratedTests "${CMAKE_CURRENT_LIST_DIR}/ScaleNeedlesGenerated.c"
    "${scale_needles_output}/c/ui.c" "${scale_needles_output}/c/ui_assets.c")
target_include_directories(UICreatorScaleNeedlesGeneratedTests PRIVATE "${scale_needles_output}/c")
target_link_libraries(UICreatorScaleNeedlesGeneratedTests PRIVATE lvgl::lvgl)
set_target_properties(UICreatorScaleNeedlesGeneratedTests PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
add_test(NAME UICreatorScaleNeedlesBackend COMMAND UICreatorScaleNeedlesBackendTests "${scale_needles_output}")
add_test(NAME UICreatorScaleNeedlesGenerated COMMAND UICreatorScaleNeedlesGeneratedTests)
set_tests_properties(UICreatorScaleNeedlesBackend UICreatorScaleNeedlesGenerated PROPERTIES
    TIMEOUT 90 LABELS "functional;properties;serialization;runtime;export;images")
if(Python3_EXECUTABLE)
    add_test(NAME UICreatorScaleNeedlesMicroPython COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/MicroPython/test_scale_needles.py")
    set_tests_properties(UICreatorScaleNeedlesMicroPython PROPERTIES
        TIMEOUT 45 LABELS "properties;images;profile;micropython;unit")
endif()
