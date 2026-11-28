# The board folder follows the chip: esp32 (esp32dev), esp32s3 or esp32c3.
if(IDF_TARGET STREQUAL "esp32s3")
  set(BOARD_DIR "../boards/esp32s3")
elseif(IDF_TARGET STREQUAL "esp32c3")
  set(BOARD_DIR "../boards/esp32c3")
else()
  set(BOARD_DIR "../boards/esp32dev")
endif()
idf_component_register(SRCS "app.cpp" INCLUDE_DIRS "${BOARD_DIR}")
