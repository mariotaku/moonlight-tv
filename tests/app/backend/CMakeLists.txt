add_unit_test(test_apploader test_apploader.c)
target_link_libraries(test_apploader PRIVATE moonlight-test-e2e)

add_subdirectory(pcmanager)