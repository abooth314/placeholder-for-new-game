include(FetchContent)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/dependencies.lock.json")
file(READ "${CMAKE_CURRENT_LIST_DIR}/dependencies.lock.json" lock)
string(JSON count LENGTH "${lock}" dependencies)
math(EXPR last "${count}-1")
foreach(i RANGE ${last})
  foreach(key name archive url sha256)
    string(JSON ${key} GET "${lock}" dependencies ${i} ${key})
  endforeach()
  if(EXISTS "${CMAKE_SOURCE_DIR}/.dependencies/downloads/${archive}")
    set(url "${CMAKE_SOURCE_DIR}/.dependencies/downloads/${archive}")
  endif()
  if(name STREQUAL "lua" OR name STREQUAL "imgui")
    FetchContent_Declare(${name} URL "${url}" URL_HASH "SHA256=${sha256}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE SOURCE_SUBDIR _populate_only)
  else()
    FetchContent_Declare(${name} URL "${url}" URL_HASH "SHA256=${sha256}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE EXCLUDE_FROM_ALL)
  endif()
endforeach()
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(json lua)
set(lua_units lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio lauxlib lbaselib ltablib lstrlib lmathlib lutf8lib)
set(lua_files)
foreach(unit IN LISTS lua_units)
  list(APPEND lua_files "${lua_SOURCE_DIR}/src/${unit}.c")
endforeach()
add_library(curved_lua STATIC ${lua_files})
target_include_directories(curved_lua PUBLIC "${lua_SOURCE_DIR}/src")
if(UNIX)
  target_link_libraries(curved_lua PUBLIC m)
endif()
if(CURVED_BUILD_CLIENT)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(sdl imgui)
  add_library(curved_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp" "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp")
  target_include_directories(curved_imgui PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
  target_link_libraries(curved_imgui PUBLIC SDL3::SDL3-static)
  # The feedback form shares the reference's RML layout and native decorators.
  set(BUILD_SHARED_LIBS OFF)
  FetchContent_MakeAvailable(nanosvg)
  target_include_directories(nanosvg SYSTEM INTERFACE "$<BUILD_INTERFACE:${nanosvg_SOURCE_DIR}/src>")
  set(SKIP_INSTALL_ALL ON)
  foreach(feature ZLIB BZIP2 PNG HARFBUZZ BROTLI)
    set(FT_DISABLE_${feature} ON CACHE BOOL "" FORCE)
  endforeach()
  FetchContent_MakeAvailable(freetype)
  add_library(Freetype::Freetype ALIAS freetype)
  FetchContent_MakeAvailable(rmlui)
  add_library(curved_feedback_backend STATIC
    "${rmlui_SOURCE_DIR}/Backends/RmlUi_Renderer_GL3.cpp"
    "${rmlui_SOURCE_DIR}/Backends/RmlUi_Platform_SDL.cpp")
  target_include_directories(curved_feedback_backend SYSTEM PUBLIC "${rmlui_SOURCE_DIR}/Backends")
  target_compile_definitions(curved_feedback_backend PUBLIC RMLUI_SDL_VERSION_MAJOR=3)
  target_link_libraries(curved_feedback_backend PUBLIC RmlUi::Core SDL3::SDL3-static)
  # The application and the isolated workshop share the same generic package,
  # Lua and retained-document implementation. No fixture host enters the game.
  target_sources(curved_feedback_backend PRIVATE
    "${CMAKE_SOURCE_DIR}/src/ui/interface/package.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/interface/policy.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/interface/presentation.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/interface/immediate.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/interface/immediate_table.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/interface/immediate_host.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/rml_host.cpp"
    "${CMAKE_SOURCE_DIR}/src/ui/content_interface.cpp")
  target_include_directories(curved_feedback_backend PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(curved_feedback_backend PRIVATE curved_lua nanosvgrast curved_imgui PUBLIC nlohmann_json::nlohmann_json)
  function(curved_attach_content_interface)
    target_sources(curved_presentation PRIVATE
      "${CMAKE_SOURCE_DIR}/src/ui/interface_settings.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_models.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/file_picker.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_console.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_chat.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_score.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_debug.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_teams.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_council.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_hud.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_actor.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_spectator.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_sandbox.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_combat.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_world_labels.cpp"
      "${CMAKE_SOURCE_DIR}/src/ui/interface_session.cpp")
    target_sources(curved_world PRIVATE "${CMAKE_SOURCE_DIR}/src/app/content_front_menu.cpp")
    add_executable(curved_interface_integration_tests "${CMAKE_SOURCE_DIR}/tests/interface_integration_tests.cpp")
    target_link_libraries(curved_interface_integration_tests PRIVATE curved_presentation)
    add_test(NAME interface_integration COMMAND curved_interface_integration_tests "${CMAKE_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/out/ui-integration-20261120/contracts")
    set_tests_properties(interface_integration PROPERTIES TIMEOUT 120)
    add_executable(curved_controller_menu_tests "${CMAKE_SOURCE_DIR}/tests/controller_menu_tests.cpp")
    target_link_libraries(curved_controller_menu_tests PRIVATE curved_presentation)
    add_executable(curved_interface_contract_tests
      "${CMAKE_SOURCE_DIR}/experiments/interface-workshop/src/tests.cpp"
      "${CMAKE_SOURCE_DIR}/experiments/interface-workshop/src/fixture_host.cpp")
    target_include_directories(curved_interface_contract_tests PRIVATE "${CMAKE_SOURCE_DIR}/experiments/interface-workshop/src" "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(curved_interface_contract_tests PRIVATE curved_feedback_backend)
    add_test(NAME interface_contract COMMAND curved_interface_contract_tests "${CMAKE_SOURCE_DIR}/experiments/interface-workshop" "${CMAKE_SOURCE_DIR}/out/ui-integration-20261120/package-tests")
    set_tests_properties(interface_contract PROPERTIES TIMEOUT 30)
    add_custom_target(curved_interface_qualification DEPENDS curved_world curved_interface_integration_tests curved_interface_contract_tests curved_controller_menu_tests)
  endfunction()
  cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL curved_attach_content_interface)
  install(FILES "${rmlui_SOURCE_DIR}/LICENSE.txt" DESTINATION notices RENAME RMLUI-LICENSE.txt COMPONENT Runtime)
  install(FILES "${freetype_SOURCE_DIR}/docs/FTL.TXT" DESTINATION notices RENAME FREETYPE-LICENSE.txt COMPONENT Runtime)
  install(FILES "${rmlui_SOURCE_DIR}/Samples/assets/LICENSE.txt" DESTINATION notices RENAME RMLUI-SAMPLE-FONTS.txt COMPONENT Runtime)
  install(FILES "${rmlui_SOURCE_DIR}/Samples/assets/LatoLatin-Regular.ttf"
    "${rmlui_SOURCE_DIR}/Samples/assets/LatoLatin-Bold.ttf" DESTINATION assets/ui/fonts COMPONENT Runtime)
  install(FILES "${sdl_SOURCE_DIR}/LICENSE.txt" DESTINATION notices RENAME SDL3-LICENSE.txt COMPONENT Runtime)
  install(FILES "${imgui_SOURCE_DIR}/LICENSE.txt" DESTINATION notices RENAME IMGUI-LICENSE.txt COMPONENT Runtime)
  install(FILES "${nanosvg_SOURCE_DIR}/LICENSE.txt" DESTINATION notices RENAME NANOSVG-LICENSE.txt COMPONENT Runtime)
  install(FILES "${imgui_SOURCE_DIR}/imstb_rectpack.h" "${imgui_SOURCE_DIR}/imstb_truetype.h" "${imgui_SOURCE_DIR}/imstb_textedit.h" DESTINATION notices/stb COMPONENT Runtime)
endif()
install(FILES "${json_SOURCE_DIR}/LICENSE.MIT" DESTINATION notices RENAME JSON-LICENSE.txt COMPONENT Runtime)
install(FILES "${lua_SOURCE_DIR}/doc/readme.html" DESTINATION notices RENAME LUA-README.html COMPONENT Runtime)
