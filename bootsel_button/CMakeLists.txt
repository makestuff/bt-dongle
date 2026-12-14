# Reads the Pico's BOOTSEL button as a general-purpose input.
add_library(bootsel_button INTERFACE)
target_sources(bootsel_button INTERFACE ${CMAKE_CURRENT_LIST_DIR}/bootsel_button.c)
target_include_directories(bootsel_button INTERFACE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(bootsel_button INTERFACE hardware_gpio hardware_sync)
