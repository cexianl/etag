cmake_minimum_required(VERSION 3.21)
project(cc2630 C)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(ti ${CMAKE_CURRENT_SOURCE_DIR}/vendor/cc26xxware)
set(src ${CMAKE_CURRENT_SOURCE_DIR}/vendor/source)
set(ld ${ti}/linker_files/cc26x0f128.lds)
function(firmware name)
  add_executable(${name} ${ARGN} ${src}/periph.c
    ${ti}/startup_files/startup_gcc.c ${ti}/startup_files/ccfg.c)
  set_target_properties(${name} PROPERTIES SUFFIX .elf LINK_DEPENDS "${ld};${CMAKE_SOURCE_DIR}/tools/check.py")
  target_include_directories(${name} PRIVATE ${ti} ${src} vendor/bb_epaper)
  target_compile_definitions(${name} PRIVATE gcc=1 CC2630F128RGZ=1 UART_DEBUG)
  target_compile_options(${name} PRIVATE -mcpu=cortex-m3 -mthumb -mfloat-abi=soft
    -std=c99 -ffunction-sections -fdata-sections -Wall $<$<CONFIG:Debug>:-Og>)
  target_link_options(${name} PRIVATE -mcpu=cortex-m3 -mthumb -nostartfiles
    --specs=nano.specs --specs=nosys.specs -T${ld} -Wl,--gc-sections,-Map=${name}.map)
  target_link_libraries(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/vendor/driverlib.a)
  add_custom_command(TARGET ${name} POST_BUILD
    COMMAND ${ARM_SIZE} $<TARGET_FILE:${name}>
    COMMAND ${ARM_COPY} -O binary --gap-fill 0xff $<TARGET_FILE:${name}> ${name}.bin
    COMMAND ${ARM_COPY} -O ihex $<TARGET_FILE:${name}> ${name}.hex
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/check.py ${name}.bin
    BYPRODUCTS ${name}.map ${name}.bin ${name}.hex VERBATIM)
endfunction()
firmware(diag app/main.c)
firmware(uart_display app/uart_display.c ${src}/epd.c)
firmware(nfc_diag app/nfc_diag.c app/nfc_i2c.c app/nfc_address_probe.c app/ndef.c)
target_compile_definitions(nfc_diag PRIVATE NFC_DIAG)
firmware(nfc_full_scan app/nfc_full_scan.c app/nfc_i2c.c app/nfc_address_probe.c)
target_compile_definitions(nfc_full_scan PRIVATE NFC_DIAG)
set(nfc_display_sources app/nfc_display.c app/nfc_i2c.c app/ndef.c
  app/ndef_text.c ${src}/epd.c)
firmware(nfc_display ${nfc_display_sources})
target_compile_definitions(nfc_display PRIVATE NFC_DISPLAY)
firmware(nfc_display_addr00 ${nfc_display_sources})
target_compile_definitions(nfc_display_addr00 PRIVATE NFC_DISPLAY NFC_I2C_ADDR=0x00u)
firmware(nfc_badge ${nfc_display_sources} app/badge_image.c)
target_compile_definitions(nfc_badge PRIVATE NFC_DISPLAY NFC_BADGE NFC_I2C_ADDR=0x00u)
firmware(nfc_lock_setup ${nfc_display_sources} app/nfc_lock_setup.c app/nfc_address_probe.c)
target_compile_definitions(nfc_lock_setup PRIVATE NFC_DISPLAY NFC_LOCK_SETUP)
firmware(oepl ${src}/Tag_FW_CC26xx.c ${src}/radio.c ${src}/powermgt.c
  ${src}/syncedproto.c ${src}/epd.c ${src}/eeprom.c)
target_compile_definitions(oepl PRIVATE TAG_DEBUG)
