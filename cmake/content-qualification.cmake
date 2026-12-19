add_executable(curved_content_qualification_tests tests/content_qualification_tests.cpp)
target_link_libraries(curved_content_qualification_tests PRIVATE curved_domain nlohmann_json::nlohmann_json)
add_test(NAME content_qualification COMMAND curved_content_qualification_tests
    "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/out/content-migration-20261118/qualification/native")
set_tests_properties(content_qualification PROPERTIES TIMEOUT 90)
if(TARGET curved_presentation)
  add_executable(curved_content_qualification_render tests/content_qualification_render.cpp)
  target_link_libraries(curved_content_qualification_render PRIVATE curved_presentation nlohmann_json::nlohmann_json)
endif()
