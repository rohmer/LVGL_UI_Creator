if(UICREATOR_TEST_LVGL_VERSIONS)
    add_test(NAME LVGLClockExport COMMAND "${CMAKE_COMMAND}"
        "-DCOMPILER=$<TARGET_FILE:LVGLCompiler>"
        "-DLVGL_BUILD_DIR=${PROJECT_BINARY_DIR}/version-matrix/9.6"
        "-DBINARY_DIR=${PROJECT_BINARY_DIR}/clock-export"
        "-DSOURCE_ROOT=${PROJECT_SOURCE_DIR}"
        "-DPARENT_TOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}"
        "-DPARENT_EMULATOR_SETTINGS=${generator_parent_emulator_settings}"
        -P "${PROJECT_SOURCE_DIR}/Tests/Integration/ClockGenerated/Verify.cmake")
    set_tests_properties(LVGLClockExport PROPERTIES DEPENDS LVGLGenerator96
        TIMEOUT 180 LABELS "functional;export;clock;timers")
endif()
