cmake_minimum_required(VERSION 3.22)
project(ProjectPortable VERSION 1.0.0 LANGUAGES CXX)
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(PP_TESTS "Build the unit tests" ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup()

if(NOT MSVC)
    add_compile_options(-Wall -Wextra)
endif()

qt_add_library(ppcore STATIC
    src/core/worktime.cpp src/core/worktime.h
    src/core/model.cpp src/core/model.h
    src/core/scheduler.cpp src/core/scheduler.h
    src/core/mspdi.cpp src/core/mspdi.h
    src/core/xlsx.cpp src/core/xlsx.h
    src/core/merge.cpp src/core/merge.h
    src/core/filestore.cpp src/core/filestore.h
    src/core/document.cpp src/core/document.h)
target_include_directories(ppcore PUBLIC src)
target_link_libraries(ppcore PUBLIC Qt6::Core)

qt_add_library(ppui STATIC
    src/ui/common.cpp src/ui/common.h
    src/ui/taskmodel.cpp src/ui/taskmodel.h
    src/ui/tasktable.cpp src/ui/tasktable.h
    src/ui/ganttchart.cpp src/ui/ganttchart.h
    src/ui/wbsview.cpp src/ui/wbsview.h
    src/ui/resourceview.cpp src/ui/resourceview.h
    src/ui/dialogs.cpp src/ui/dialogs.h
    src/ui/mainwindow.cpp src/ui/mainwindow.h
    src/ui/excelexport.cpp src/ui/excelexport.h
    src/ui/theme.cpp src/ui/theme.h)
target_compile_definitions(ppui PUBLIC PP_VERSION="${PROJECT_VERSION}")
target_link_libraries(ppui PUBLIC ppcore Qt6::Gui Qt6::Widgets)
# Shown by About > Licenses, so that the single executable always carries them.
qt_add_resources(ppui licenses PREFIX "/licenses" FILES COPYING.LESSER COPYING THIRD-PARTY-NOTICES.txt)

qt_add_executable(ProjectPortable src/main.cpp)
target_link_libraries(ProjectPortable PRIVATE ppui)
if(MINGW)
    target_link_options(ProjectPortable PRIVATE -static)
endif()
if(UNIX AND NOT APPLE)
    option(PP_PORTABLE "Link the C++ runtime statically" OFF)
    if(PP_PORTABLE)
        target_link_options(ProjectPortable PRIVATE -static-libstdc++ -static-libgcc)
    endif()
endif()
if(WIN32)
    target_sources(ProjectPortable PRIVATE packaging/app.rc)
endif()
set_target_properties(ProjectPortable PROPERTIES WIN32_EXECUTABLE ON MACOSX_BUNDLE ON)
if(APPLE)
    set(PP_MACOS_MINIMUM "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT PP_MACOS_MINIMUM)
        set(PP_MACOS_MINIMUM 10.15)
    endif()
    target_sources(ProjectPortable PRIVATE packaging/app.icns)
    set_source_files_properties(packaging/app.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(ProjectPortable PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/Info.plist.in")
endif()

if(PP_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    qt_add_executable(pp_tests tests/tests.cpp)
    target_link_libraries(pp_tests PRIVATE ppcore Qt6::Test)
    add_test(NAME pp_tests COMMAND pp_tests)
    qt_add_executable(pp_uitests tests/uitests.cpp)
    target_link_libraries(pp_uitests PRIVATE ppui Qt6::Test)
    target_compile_definitions(pp_tests PRIVATE PP_MSPROJECT="${CMAKE_SOURCE_DIR}/tests/msproject.xml")
    target_compile_definitions(pp_uitests PRIVATE PP_EXAMPLE="${CMAKE_SOURCE_DIR}/examples/new-office.prjp")
    add_test(NAME pp_uitests COMMAND pp_uitests)
    if(TARGET Qt6::QOffscreenIntegrationPlugin)
        qt_import_plugins(pp_uitests INCLUDE Qt6::QOffscreenIntegrationPlugin) # a static Qt has only what is linked in
    endif()
    set_tests_properties(pp_uitests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
