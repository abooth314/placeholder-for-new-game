target_sources(curved_domain PRIVATE
  src/sim/actor_controls.cpp src/content/bot_content.cpp
  src/bots/package.cpp src/bots/lua_vm.cpp src/bots/runtime.cpp)
add_executable(curved_bot_policy_tests tests/bot_policy_tests.cpp)
target_link_libraries(curved_bot_policy_tests PRIVATE curved_domain nlohmann_json::nlohmann_json)
if(TARGET curved_gulch_domain)
  target_link_libraries(curved_bot_policy_tests PRIVATE curved_gulch_domain)
  target_compile_definitions(curved_bot_policy_tests PRIVATE CURVED_BOT_GULCH=1)
endif()
add_test(NAME bot_policies COMMAND curved_bot_policy_tests "${CMAKE_SOURCE_DIR}"
  "${CMAKE_SOURCE_DIR}/experiments/bot-scripting" "${CMAKE_BINARY_DIR}/bot-policy-fixtures")
set_tests_properties(bot_policies PROPERTIES TIMEOUT 120)
add_custom_target(curved_bot_qualification DEPENDS curved_bot_policy_tests curved_tests
  curved_content_foundation_tests curved_combat_content_tests curved_content_matches_tests
  curved_weapon_input_tests curved_class_ability_tests curved_team_chat_tests)
if(TARGET curved_world)
  add_dependencies(curved_bot_qualification curved_world)
endif()
if(TARGET curved_match_family_tests)
  add_dependencies(curved_bot_qualification curved_match_family_tests)
endif()
