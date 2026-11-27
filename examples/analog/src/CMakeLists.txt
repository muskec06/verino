# The board folder follows the chip: esp32 (esp32dev) or esp32s3.
if(IDF_TARGET STREQUAL "esp32s3")
  set(BOARD_DIR "../boards/esp32s3")
else()
  set(BOARD_DIR "../boards/esp32dev")
endif()
idf_component_register(SRCS "app.cpp" INCLUDE_DIRS "${BOARD_DIR}")
