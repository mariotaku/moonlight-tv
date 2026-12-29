add_unit_test(test_known_hosts test_known_hosts.c)
# Apple's linker has no --wrap
if (NOT APPLE)
    add_unit_test(test_quit_app test_quit_app.c)
    target_link_libraries(test_quit_app PRIVATE moonlight-test-e2e)
    # The test answers the quit request itself, there is no host to send it to
    target_link_options(test_quit_app PRIVATE "LINKER:--wrap=gs_quit_app")
endif ()

add_subdirectory(discovery)
