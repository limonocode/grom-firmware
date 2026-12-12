idf_component_register(SRCS "captions.c" "controls.c" "emotion_map.c" "power_timers.c" "screen.c" "silence_guard.c" "ui.c" "voice.c" INCLUDE_DIRS "include" "../../boards/sp-esp32-s3-1.28-box")
include("${CMAKE_CURRENT_LIST_DIR}/profile.cmake")
gb_profile(${COMPONENT_LIB})
