cmake_minimum_required(VERSION 3.22)
# Assembler - Audiotools for HTL Spengergasse. Installs and updates the students' audio toolkit: plug-ins
# and apps from the vendors' websites and GitHub, and Bernd's REAPER files. One small app for macOS and Windows.
# macOS: Universal (Apple Silicon + Intel). Must be set before project().
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
# Windows: the C++ runtime built into Assembler.exe, so it runs on a PC without the Visual C++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(Assembler VERSION 0.1.24 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: -DJUCE_DIR=/path/to/JUCE (default: ../juce next to this folder). The same JUCE as Collector and Ahh!.
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../juce" CACHE PATH "JUCE source folder")
add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)

# Assembler's version, shown in the footer and compared with the newest Assembler release on GitHub
set(ADA_VERSION_SHOWN "0.1.24 beta" CACHE STRING "version as shown in the footer")

juce_add_gui_app(Assembler
  PRODUCT_NAME "Assembler"
  COMPANY_NAME "HTL Spengergasse"
  COMPANY_WEBSITE "https://www.spengergasse.at"
  BUNDLE_ID "at.spengergasse.ada"
  VERSION ${PROJECT_VERSION}
  ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/Assembler_icon_1024.png"
  HARDENED_RUNTIME_ENABLED FALSE)

# Built in: fonts (SIL Open Font License, see resources/fonts/*-OFL.txt), the Assembler icon, the school's logo, the icons of the
# dmajorsound tools, Collector's tools.json (how their installers are driven) and a list for the moment GitHub can't be reached.
juce_add_binary_data(AdaData NAMESPACE AdaData HEADER_NAME AdaData.h
  SOURCES
    resources/fonts/Mulish-Regular.ttf resources/fonts/Mulish-SemiBold.ttf resources/fonts/Mulish-Bold.ttf
    resources/fonts/RedHatMono-Medium.ttf
    resources/Assembler_icon.svg resources/icons/reaper.png resources/icons/reaperblue.png resources/icons/soundly.png resources/icons/soundlyplugins.png resources/icons/kilohearts.png resources/icons/tdrnova.png resources/icons/sws.png resources/HTL_Spengergasse_logo.png
    resources/icons/ahh.png resources/icons/alfred.png resources/icons/binocular.png resources/icons/olaaf.png
    resources/collector_tools.json resources/manifest_builtin.json)

# One list for the app and its tests (2026-12-23, Bernd's wish: tidy up the code; before, every target had its own copy)
#   the core    what Assembler does, without a window
#   the window  everything that is drawn and clicked
set(ADA_CORE src/Manifest.cpp src/Newest.cpp src/Catalog.cpp src/MacChip.cpp src/Net.cpp src/Installed.cpp src/Reaper.cpp
             src/Plan.cpp src/Runner.cpp src/RunnerFiles.cpp src/RunnerSetups.cpp src/RunnerRemove.cpp src/MacScript.cpp
             src/WinSetup.cpp src/Util.cpp src/Vault.cpp)
set(ADA_WINDOW src/MainComponent.cpp src/MainPaint.cpp src/MainRun.cpp src/MainTest.cpp src/SidePanel.cpp src/NoteLayer.cpp
               src/HelpLayer.cpp src/Draw.cpp src/Look.cpp src/ItemState.cpp src/Guides.cpp src/Licenses.cpp
               src/SupportLog.cpp src/SelfUpdate.cpp)
set(ADA_DEFS ADA_VERSION_SHOWN="${ADA_VERSION_SHOWN}" ADA_VERSION_FULL="${PROJECT_VERSION}"
             JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_APPLICATION_NAME_STRING="Assembler"
             JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}" JUCE_DISPLAY_SPLASH_SCREEN=0)
target_sources(Assembler PRIVATE src/Main.cpp ${ADA_WINDOW} ${ADA_CORE})
target_include_directories(Assembler PRIVATE src)
target_compile_definitions(Assembler PRIVATE ${ADA_DEFS})
target_link_libraries(Assembler PRIVATE AdaData juce::juce_gui_extra juce::juce_cryptography PUBLIC juce::juce_recommended_config_flags
                      juce::juce_recommended_warning_flags)
if(WIN32)
  target_link_libraries(Assembler PRIVATE shell32 advapi32)
endif()

# The build's self-test: downloads a file that is already released, with exactly Assembler's download code.
juce_add_console_app(ada_download_test PRODUCT_NAME "ada_download_test")
target_sources(ada_download_test PRIVATE tests/download_test.cpp src/Net.cpp src/Util.cpp)
target_include_directories(ada_download_test PRIVATE src)
target_compile_definitions(ada_download_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ADA_VERSION_FULL="0.0.0")
target_link_libraries(ada_download_test PRIVATE juce::juce_core juce::juce_data_structures PUBLIC juce::juce_recommended_config_flags)

# Not shipped: draws the window, then clicks its buttons where they are drawn. Runs on Linux, macOS and Windows.
# Why (2026-12-22, bug): in 0.1.20 and 0.1.21 beta no button of the "Activate REAPER" card worked, on both systems, and
# no test noticed, because the pictures looked right.
juce_add_console_app(ada_click_test PRODUCT_NAME "ada_click_test")
target_sources(ada_click_test PRIVATE tests/click_test.cpp ${ADA_WINDOW} ${ADA_CORE})
target_include_directories(ada_click_test PRIVATE src)
target_compile_definitions(ada_click_test PRIVATE ${ADA_DEFS})
if(UNIX AND NOT APPLE)
  target_compile_definitions(ada_click_test PRIVATE JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0)
endif()
target_link_libraries(ada_click_test PRIVATE AdaData juce::juce_gui_extra juce::juce_cryptography PUBLIC juce::juce_recommended_config_flags)
if(WIN32)
  target_link_libraries(ada_click_test PRIVATE shell32 advapi32)
endif()

# Linux only (not shipped): pictures of the window, and the checks of the manifest, the shortcut merge and the Mac script.
if(UNIX AND NOT APPLE)
  set(ADA_LINUX_DEFS ${ADA_DEFS} JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0)
  juce_add_console_app(ada_snapshot PRODUCT_NAME "ada_snapshot")
  target_sources(ada_snapshot PRIVATE tests/snapshot.cpp ${ADA_WINDOW} ${ADA_CORE})
  target_include_directories(ada_snapshot PRIVATE src)
  target_compile_definitions(ada_snapshot PRIVATE ${ADA_LINUX_DEFS})
  target_link_libraries(ada_snapshot PRIVATE AdaData juce::juce_gui_extra juce::juce_cryptography PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(ada_checks PRODUCT_NAME "ada_checks")
  target_sources(ada_checks PRIVATE tests/checks.cpp ${ADA_CORE})
  target_include_directories(ada_checks PRIVATE src)
  target_compile_definitions(ada_checks PRIVATE ${ADA_LINUX_DEFS})
  target_link_libraries(ada_checks PRIVATE AdaData juce::juce_gui_basics juce::juce_cryptography PUBLIC juce::juce_recommended_config_flags)
endif()
