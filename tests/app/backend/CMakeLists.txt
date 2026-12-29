add_unit_test(test_apploader test_apploader.c)
target_link_libraries(test_apploader PRIVATE moonlight-test-e2e)

# Apple's linker has no --wrap
if (NOT APPLE)
    add_unit_test(test_apploader_host_data test_apploader_host_data.c)
    target_link_libraries(test_apploader_host_data PRIVATE moonlight-test-e2e)
    # The test answers the app list request itself, there is no host to send it to
    target_link_options(test_apploader_host_data PRIVATE "LINKER:--wrap=gs_applist")
endif ()

add_subdirectory(pcmanager)