# The default profile contains only the English source distributed here.
function(gb_profile target)
  if(DEFINED GB_OVERLAY AND NOT "${GB_OVERLAY}" STREQUAL "")
    if(NOT IS_ABSOLUTE "${GB_OVERLAY}" OR
       NOT EXISTS "${GB_OVERLAY}/gb_overlay.h" OR
       NOT EXISTS "${GB_OVERLAY}/glyphs.h")
      message(FATAL_ERROR "GB_OVERLAY must be an absolute path to a complete private UI pack")
    endif()
    target_include_directories(${target} PUBLIC "${GB_OVERLAY}")
    target_compile_definitions(${target} PUBLIC GB_CUSTOM_UI=1)
  endif()
endfunction()
