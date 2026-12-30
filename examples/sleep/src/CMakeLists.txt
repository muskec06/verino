# The board folder follows the chip: esp32 is esp32dev, the others have the chip's name.
if(IDF_TARGET STREQUAL "esp32")
  set(BOARD_DIR "../boards/esp32dev")
else()
  set(BOARD_DIR "../boards/${IDF_TARGET}")
endif()
idf_component_register(SRCS "app.cpp" INCLUDE_DIRS "${BOARD_DIR}")
