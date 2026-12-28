cmake_minimum_required(VERSION 3.21)
if(CMAKE_HOST_APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4" CACHE STRING "Minimum supported macOS version")
endif()
project(OrangeEncoder VERSION 0.8.1 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
if(MSVC)
  add_compile_options(/utf-8 /W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network)
add_library(orange_core STATIC src/media.cpp src/encode.cpp src/estimate.cpp src/runner.cpp)
target_include_directories(orange_core PUBLIC src)
target_link_libraries(orange_core PUBLIC Qt6::Core)
target_compile_definitions(orange_core PUBLIC OE_VERSION="${PROJECT_VERSION}")
add_library(orange_updates STATIC src/updateclient.cpp src/packagedownload.cpp src/updatesignature.cpp)
target_include_directories(orange_updates PUBLIC src)
target_link_libraries(orange_updates PUBLIC Qt6::Network)
add_library(orange_widgets STATIC
  src/mainwindow.cpp src/settingspanel.cpp src/ui.cpp src/choice.cpp src/updatedialog.cpp
  src/glass.cpp src/material.cpp src/landscape.cpp src/quality.cpp src/preview.cpp)
target_link_libraries(orange_widgets PUBLIC orange_core orange_updates Qt6::Widgets)
add_executable(OrangeEncoder WIN32 MACOSX_BUNDLE src/main.cpp)
target_link_libraries(OrangeEncoder PRIVATE orange_widgets)
qt_add_resources(OrangeEncoder branding PREFIX "/" FILES assets/orange.ico)
if(WIN32)
  target_link_libraries(orange_updates PRIVATE crypt32 bcrypt)
  target_sources(orange_widgets PRIVATE src/winframe.cpp src/fluent.cpp src/fluentstyle.cpp
    src/queuecard.cpp src/contentdialog.cpp src/winupdate.cpp)
  # Xiaomi permits app embedding, not standalone font redistribution.
  # Keep the original font files outside the source tree and Git archives.
  set(misans_dir "${CMAKE_CURRENT_SOURCE_DIR}/.tools/misans")
  if(EXISTS "${misans_dir}/MiSans-Regular.ttf")
    qt_add_resources(orange_widgets orange_misans BIG_RESOURCES
      PREFIX "/fonts" BASE "${misans_dir}" OPTIONS -no-compress
      FILES "${misans_dir}/MiSans-Regular.ttf" "${misans_dir}/MiSans-Medium.ttf"
            "${misans_dir}/MiSans-Demibold.ttf" "${misans_dir}/MiSans字体知识产权许可协议.pdf")
    target_compile_definitions(orange_widgets PRIVATE OE_EMBED_MISANS)
  else()
    message(STATUS "Using system fonts. To embed MiSans, run scripts/fetch-misans.py and reconfigure.")
  endif()
  target_link_libraries(orange_widgets PRIVATE dwmapi runtimeobject shell32 ole32 uuid)
  target_sources(OrangeEncoder PRIVATE assets/windows.rc)
  target_include_directories(OrangeEncoder PRIVATE assets)
  if(MINGW AND CMAKE_RC_COMPILER MATCHES "windres")
    # Avoid a broken implicit preprocessor path when MinGW lives under a path with spaces.
    set_source_files_properties(assets/windows.rc PROPERTIES COMPILE_OPTIONS
      "--preprocessor=gcc;--preprocessor-arg=-E;--preprocessor-arg=-xc;--preprocessor-arg=-DRC_INVOKED")
  endif()
endif()
if(APPLE)
  enable_language(OBJCXX)
  set_property(TARGET orange_updates PROPERTY OBJCXX_STANDARD 17)
  target_sources(orange_updates PRIVATE src/macupdate.mm)
  set_source_files_properties(src/macupdate.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(orange_updates PRIVATE "-framework Security" "-framework CoreFoundation"
    "-framework Foundation" "-framework CoreServices")
  set_property(TARGET orange_widgets PROPERTY OBJCXX_STANDARD 17)
  target_sources(orange_widgets PRIVATE src/macglass.mm)
  set_source_files_properties(src/macglass.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(orange_widgets PRIVATE "-framework AppKit" "-framework QuartzCore")
  set(artwork "${CMAKE_CURRENT_BINARY_DIR}/artwork")
  set(icon "${artwork}/Orange.icns")
  add_custom_command(OUTPUT "${icon}" "${artwork}/install.png" "${artwork}/install@2x.png"
    COMMAND /usr/bin/swift -module-cache-path "${CMAKE_CURRENT_BINARY_DIR}/swift-cache"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/macos/artwork.swift" "${artwork}"
    COMMAND /usr/bin/iconutil -c icns "${artwork}/Orange.iconset" -o "${icon}"
    DEPENDS scripts/macos/artwork.swift VERBATIM)
  set_source_files_properties("${icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  target_sources(OrangeEncoder PRIVATE "${icon}")
  set_target_properties(OrangeEncoder PROPERTIES
    OUTPUT_NAME "Orange Encoder"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/assets/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.chocoorange27.orange-encoder"
    MACOSX_BUNDLE_BUNDLE_NAME "Orange Encoder"
    MACOSX_BUNDLE_ICON_FILE "Orange.icns"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    BUILD_RPATH "@executable_path/../Frameworks")
endif()
include(CTest)
if(BUILD_TESTING)
  add_executable(orange_tests tests/core.cpp)
  target_link_libraries(orange_tests PRIVATE orange_core)
  add_test(NAME core COMMAND orange_tests)
  add_executable(orange_update_tests tests/updates.cpp)
  target_link_libraries(orange_update_tests PRIVATE orange_updates)
  add_test(NAME updates COMMAND orange_update_tests)
  add_executable(orange_download_tests tests/packagedownload.cpp)
  target_link_libraries(orange_download_tests PRIVATE orange_updates)
  add_test(NAME update_ranges COMMAND orange_download_tests)
  add_executable(orange_http_tests tests/download-http.cpp)
  target_link_libraries(orange_http_tests PRIVATE orange_updates)
  add_test(NAME update_http COMMAND orange_http_tests)
  set_tests_properties(update_http PROPERTIES TIMEOUT 30)
  if(APPLE OR WIN32)
    add_executable(orange_signature_tests tests/updatesignature.cpp)
    target_link_libraries(orange_signature_tests PRIVATE orange_updates)
    add_test(NAME signatures COMMAND orange_signature_tests)
  endif()
  add_executable(orange_ui_tests tests/gui.cpp)
  if(NOT WIN32)
    target_sources(orange_ui_tests PRIVATE tests/optics.cpp)
  endif()
  target_link_libraries(orange_ui_tests PRIVATE orange_widgets)
  qt_add_resources(orange_ui_tests test_branding PREFIX "/" FILES assets/orange.ico)
  if(WIN32)
    # Requires a real Windows desktop. Run with the packaged Qt plug-ins on release.
    add_executable(orange_winframe_tests tests/winframe.cpp)
    target_link_libraries(orange_winframe_tests PRIVATE orange_widgets gdi32 dwmapi)
    qt_add_resources(orange_winframe_tests frame_branding PREFIX "/" FILES assets/orange.ico)
    add_executable(orange_winupdate_tests tests/winupdate.cpp)
    target_link_libraries(orange_winupdate_tests PRIVATE orange_widgets)
    qt_add_resources(orange_winupdate_tests update_branding PREFIX "/" FILES assets/orange.ico)
  endif()
  if(APPLE)
    add_executable(orange_macupdate_tests tests/macupdate.mm)
    target_link_libraries(orange_macupdate_tests PRIVATE orange_updates)
    set_property(TARGET orange_macupdate_tests PROPERTY OBJCXX_STANDARD 17)
    add_test(NAME macupdate COMMAND orange_macupdate_tests)
    target_sources(orange_ui_tests PRIVATE tests/macglass.mm)
    set_property(TARGET orange_ui_tests PROPERTY OBJCXX_STANDARD 17)
    set_source_files_properties(tests/macglass.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_target_properties(orange_tests orange_ui_tests orange_update_tests orange_download_tests orange_http_tests
                          PROPERTIES BUILD_RPATH "@executable_path/../Frameworks")
  endif()
endif()
