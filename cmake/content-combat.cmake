target_sources(curved_domain PRIVATE
  src/content/combat_content.cpp src/content/combat_lua.cpp
  src/sim/composed_abilities.cpp src/sim/content_status.cpp)
target_compile_definitions(curved_domain PUBLIC CURVED_CONTENT_COMBAT=1)
if(BUILD_TESTING OR NOT DEFINED BUILD_TESTING)
  add_executable(curved_combat_content_tests tests/combat_content_tests.cpp)
  target_link_libraries(curved_combat_content_tests PRIVATE curved_domain nlohmann_json::nlohmann_json)
  add_test(NAME combat_content COMMAND curved_combat_content_tests "${CMAKE_SOURCE_DIR}")
  set_tests_properties(combat_content PROPERTIES TIMEOUT 90)
endif()
