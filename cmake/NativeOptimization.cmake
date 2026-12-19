# Keep interprocedural optimization local to this project's native domain.
# Third-party dependency builds and their compatible caches are unchanged.
option(CURVED_NATIVE_IPO "Enable supported native Release interprocedural optimization" ON)
set(curved_native_ipo_supported FALSE)
if(CURVED_NATIVE_IPO AND WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  include(CheckIPOSupported)
  check_ipo_supported(RESULT curved_native_ipo_supported OUTPUT curved_native_ipo_reason LANGUAGES CXX)
  if(curved_native_ipo_supported)
    message(STATUS "Native Release ThinLTO enabled; one linker/backend worker per Ninja job")
  else()
    message(STATUS "Native interprocedural optimization unavailable: ${curved_native_ipo_reason}")
  endif()
endif()

function(curved_enable_native_optimization target)
  if(NOT curved_native_ipo_supported)
    return()
  endif()
  set_property(TARGET ${target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
  target_link_options(${target} INTERFACE
    "$<$<CONFIG:Release>:-flto=thin>"
    "$<$<CONFIG:Release>:-Wl,--thinlto-jobs=1>"
    "$<$<CONFIG:Release>:-Wl,--threads=1>"
    "$<$<CONFIG:Release>:-Wl,--thinlto-cache-dir=${CMAKE_BINARY_DIR}/native-thinlto-cache>")
endfunction()
