# Final Project 2 gates. Disabled course deletion tests are explicitly enabled.
set(BUSTUB_P2_TEST_TARGETS
        b_plus_tree_page_test b_plus_tree_insert_test b_plus_tree_split_regression_test
        b_plus_tree_delete_test b_plus_tree_delete_integration_test
        p2_quality_iterator_test b_plus_tree_latch_test
        b_plus_tree_concurrent_test b_plus_tree_concurrent_integration_test)
add_custom_target(build-p2-tests DEPENDS ${BUSTUB_P2_TEST_TARGETS})
add_custom_target(check-p2
        COMMAND $<TARGET_FILE:b_plus_tree_page_test>
        COMMAND $<TARGET_FILE:b_plus_tree_insert_test>
        COMMAND $<TARGET_FILE:b_plus_tree_split_regression_test>
        COMMAND $<TARGET_FILE:b_plus_tree_delete_test> --gtest_also_run_disabled_tests
        COMMAND $<TARGET_FILE:b_plus_tree_delete_integration_test>
        COMMAND $<TARGET_FILE:p2_quality_iterator_test>
        COMMAND $<TARGET_FILE:b_plus_tree_latch_test>
        COMMAND $<TARGET_FILE:b_plus_tree_concurrent_test>
        COMMAND $<TARGET_FILE:b_plus_tree_concurrent_integration_test>
        DEPENDS build-p2-tests
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL VERBATIM)
add_custom_target(check-p2-stress
        COMMAND $<TARGET_FILE:b_plus_tree_latch_test> --gtest_repeat=20 --gtest_break_on_failure
        COMMAND $<TARGET_FILE:b_plus_tree_concurrent_test> --gtest_repeat=20 --gtest_break_on_failure
        COMMAND $<TARGET_FILE:b_plus_tree_concurrent_integration_test> --gtest_repeat=20 --gtest_break_on_failure
        COMMAND $<TARGET_FILE:b_plus_tree_delete_integration_test> --gtest_repeat=20 --gtest_break_on_failure
        DEPENDS build-p2-tests
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL VERBATIM)
add_custom_target(check-p2-contention
        COMMAND $<TARGET_FILE:b_plus_tree_contention_test>
        DEPENDS b_plus_tree_contention_test
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL VERBATIM)
add_custom_target(check-p2-format
        COMMAND ${CLANG_FORMAT_BIN} --dry-run --Werror ${P2_FILES}
        test/storage/b_plus_tree_page_test.cpp
        test/storage/b_plus_tree_split_regression_test.cpp
        test/storage/b_plus_tree_latch_test.cpp
        test/storage/b_plus_tree_concurrent_integration_test.cpp
        test/storage/b_plus_tree_delete_integration_test.cpp
        test/p2_quality/p2_quality_iterator_test.cpp
        tools/b_plus_tree_printer/p2_demo.cpp
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        VERBATIM)
