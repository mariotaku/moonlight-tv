add_unit_test(test_stats_pin test_stats_pin.c)
target_link_libraries(test_stats_pin PRIVATE moonlight-test-e2e)
add_unit_test(test_stream_close test_stream_close.c)
target_link_libraries(test_stream_close PRIVATE moonlight-test-e2e)
