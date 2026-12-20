cmake_minimum_required(VERSION 3.16)
project(dgx-indicator VERSION 0.1.0 LANGUAGES C CXX)

option(DGXI_BUILD_TESTS "Build unit and end-to-end tests" ON)
option(DGXI_BUILD_SIM "Build the dgxi-sim fake device" ON)
option(DGXI_STATIC_RUNTIME "Link libstdc++/libgcc statically (portable binary)" OFF)
option(DGXI_INSTALL_ETC "Install the config file to /etc (packages)" OFF)
set(DGXI_CONFIG_PATH "/etc/dgx-indicator/dgx-indicator.conf" CACHE STRING "Default config file path")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(GNUInstallDirs)

add_compile_options(-Wall -Wextra -Wpedantic -fstack-protector-strong)

# --------------------------------------------------------------------------
# Protocol codec (plain C, shared with the firmware)
# --------------------------------------------------------------------------
add_library(dgxi_protocol STATIC protocol/dgxi_codec.c)
target_include_directories(dgxi_protocol PUBLIC protocol)

# --------------------------------------------------------------------------
# Host core library + daemon
# --------------------------------------------------------------------------
configure_file(src/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h @ONLY)

add_library(dgxi_core STATIC
  src/util.cpp
  src/log.cpp
  src/config.cpp
  src/serializer.cpp
  src/serial.cpp
  src/device_link.cpp
  src/collector.cpp
  src/daemon.cpp
  src/collectors/cpu.cpp
  src/collectors/memory.cpp
  src/collectors/disk.cpp
  src/collectors/gpu.cpp
)
target_include_directories(dgxi_core PUBLIC src ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(dgxi_core PUBLIC dgxi_protocol ${CMAKE_DL_LIBS})

add_executable(dgx-indicatord src/main.cpp)
target_link_libraries(dgx-indicatord PRIVATE dgxi_core)
if(DGXI_STATIC_RUNTIME)
  target_link_options(dgx-indicatord PRIVATE -static-libstdc++ -static-libgcc)
endif()

# --------------------------------------------------------------------------
# Simulator / fake device
# --------------------------------------------------------------------------
add_library(dgxi_fake_device STATIC tools/fake_device.cpp)
target_include_directories(dgxi_fake_device PUBLIC tools)
target_link_libraries(dgxi_fake_device PUBLIC dgxi_protocol)

if(DGXI_BUILD_SIM)
  add_executable(dgxi-sim tools/dgxi_sim.cpp)
  target_link_libraries(dgxi-sim PRIVATE dgxi_fake_device)
endif()

# --------------------------------------------------------------------------
# Tests
# --------------------------------------------------------------------------
if(DGXI_BUILD_TESTS)
  enable_testing()

  add_executable(dgxi_unit_tests
    tests/test_main.cpp
    tests/test_codec.cpp
    tests/test_serializer.cpp
    tests/test_collectors.cpp
    tests/test_config.cpp
    tests/test_vectors.cpp
  )
  target_link_libraries(dgxi_unit_tests PRIVATE dgxi_core dgxi_fake_device)
  target_compile_definitions(dgxi_unit_tests PRIVATE
    DGXI_VECTORS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/protocol/vectors")
  add_test(NAME unit COMMAND dgxi_unit_tests)

  # Pure-C firmware-style decoder test against the golden vectors.
  add_executable(dgxi_protocol_c_test protocol/tests/test_protocol.c)
  target_link_libraries(dgxi_protocol_c_test PRIVATE dgxi_protocol)
  target_compile_options(dgxi_protocol_c_test PRIVATE -std=c11)
  add_test(NAME protocol_c COMMAND dgxi_protocol_c_test ${CMAKE_CURRENT_SOURCE_DIR}/protocol/vectors)

  # End-to-end: real daemon binary <-> fake device over a pty.
  add_executable(dgxi_e2e_test tests/test_e2e.cpp)
  target_link_libraries(dgxi_e2e_test PRIVATE dgxi_fake_device)
  add_test(NAME e2e COMMAND dgxi_e2e_test $<TARGET_FILE:dgx-indicatord>)
  set_tests_properties(e2e PROPERTIES TIMEOUT 60)
endif()

# --------------------------------------------------------------------------
# Install
# --------------------------------------------------------------------------
install(TARGETS dgx-indicatord RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

set(DGXI_BINARY_PATH ${CMAKE_INSTALL_FULL_BINDIR}/dgx-indicatord)
configure_file(packaging/dgx-indicator.service.in ${CMAKE_CURRENT_BINARY_DIR}/dgx-indicator.service @ONLY)
# systemd and udev both search <prefix>/lib/... for /usr and /usr/local
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/dgx-indicator.service DESTINATION lib/systemd/system)
install(FILES packaging/70-dgx-indicator.rules DESTINATION lib/udev/rules.d)
install(FILES packaging/dgx-indicator.conf DESTINATION ${CMAKE_INSTALL_DATADIR}/dgx-indicator)
install(FILES protocol/dgxi_protocol.h protocol/dgxi_codec.h protocol/dgxi_codec.c protocol/PROTOCOL.md
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dgx-indicator/protocol)
if(DGXI_INSTALL_ETC)
  get_filename_component(_cfgdir ${DGXI_CONFIG_PATH} DIRECTORY)
  install(FILES packaging/dgx-indicator.conf DESTINATION ${_cfgdir})
endif()

# --------------------------------------------------------------------------
# Debian package (cpack -G DEB), architecture follows the build host
# --------------------------------------------------------------------------
set(CPACK_PACKAGE_NAME dgx-indicator)
set(CPACK_PACKAGE_VENDOR "DGX-Indicator")
set(CPACK_PACKAGE_CONTACT "DGX-Indicator maintainers")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Host daemon streaming CPU/RAM/SSD/GPU utilisation to DGX-Indicator LED displays")
set(CPACK_DEBIAN_PACKAGE_SECTION utils)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "systemd")
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/conffiles;${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/postinst;${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/prerm;${CMAKE_CURRENT_SOURCE_DIR}/packaging/debian/postrm")
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
include(CPack)
