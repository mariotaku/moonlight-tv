add_unit_test(test_vmouse_rest test_vmouse_rest.c)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_unit_test(test_gamepad_rumble test_gamepad_rumble.c)
    target_link_options(test_gamepad_rumble PRIVATE "-Wl,--wrap=app_input_gamepad_rumble"
            "-Wl,--wrap=app_input_gamepad_rumble_triggers")
endif ()
