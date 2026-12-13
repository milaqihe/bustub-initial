
set(B_PLUS_TREE_PRINTER_SOURCES b_plus_tree_printer.cpp)
add_executable(b_plus_tree_printer ${B_PLUS_TREE_PRINTER_SOURCES})

target_link_libraries(b_plus_tree_printer bustub)
set_target_properties(b_plus_tree_printer PROPERTIES OUTPUT_NAME b_plus_tree_printer)

add_executable(p2_demo p2_demo.cpp)
target_link_libraries(p2_demo bustub)
set_target_properties(p2_demo PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
add_custom_target(demo-p2
        COMMAND $<TARGET_FILE:p2_demo> "${CMAKE_BINARY_DIR}/p2-demo.json"
        DEPENDS p2_demo
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL VERBATIM)
