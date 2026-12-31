add_unit_test(test_vmouse_rest test_vmouse_rest.c)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND SDL2_VERSION VERSION_GREATER_EQUAL "2.0.14")
    add_unit_test(test_gamepad_hotplug test_gamepad_hotplug.c)
    target_link_options(test_gamepad_hotplug PRIVATE "-Wl,--wrap=LiSendControllerArrivalEvent" "-Wl,--wrap=LiSendMultiControllerEvent")
endif ()
