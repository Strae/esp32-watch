idf_component_register(SRCS "sdwriter.c" PRIV_REQUIRES fatfs sdmmc esp_driver_sdmmc esp_driver_usb_serial_jtag vfs esp_rom)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
