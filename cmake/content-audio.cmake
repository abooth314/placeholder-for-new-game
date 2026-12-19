# Audio preparation is pure content work; SDL/device mixing stays in presentation.
target_sources(curved_domain PRIVATE
  src/content/audio_content.cpp src/content/audio_recipes.cpp src/audio/score.cpp)
if(TARGET curved_presentation)
  add_executable(curved_audio_content_tests src/audio/content_tests.cpp)
  target_link_libraries(curved_audio_content_tests PRIVATE curved_presentation)
  add_test(NAME content_audio COMMAND curved_audio_content_tests "${CMAKE_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/out/content-migration-20261118/audio/native")
  set_tests_properties(content_audio PROPERTIES TIMEOUT 90 ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
  add_executable(curved_battleground_audio_tests src/audio/battleground_tests.cpp)
  target_link_libraries(curved_battleground_audio_tests PRIVATE curved_presentation curved_gulch_domain)
  # This acceptance case exercises the complete eight-pack distribution.
  if(CURVED_BUILD_COPPERMERE AND CURVED_BUILD_CINDERLOCK AND CURVED_BUILD_KILNWATER
     AND CURVED_BUILD_TIDEGLASS AND CURVED_BUILD_STORMGLASS AND CURVED_BUILD_SALTWAKE
     AND EXISTS "${CMAKE_SOURCE_DIR}/src/modes/coppermere/content/pack.json")
    add_test(NAME battleground_audio COMMAND curved_battleground_audio_tests "${CMAKE_SOURCE_DIR}")
    set_tests_properties(battleground_audio PROPERTIES TIMEOUT 240 ENVIRONMENT "SDL_AUDIO_DRIVER=dummy")
  endif()
endif()
