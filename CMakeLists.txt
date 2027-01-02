cmake_minimum_required(VERSION 3.20)
project(openvantage VERSION 0.0.1 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)
find_package(Qt6 REQUIRED COMPONENTS Core DBus Widgets)
find_package(KF6WidgetsAddons REQUIRED)
find_package(KF6Screen QUIET)
find_package(Intl REQUIRED)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(BUILD_HELPER "Build the optional privileged Lenovo firmware service" OFF)

add_library(firmware STATIC src/firmware.cpp src/firmware.h)
target_compile_features(firmware PUBLIC cxx_std_17)
target_include_directories(firmware PUBLIC src)
target_link_libraries(firmware PUBLIC Qt6::Core)

set(core_files src/advanced.cpp src/advanced.h
    src/keyboard.cpp src/keyboard.h
    src/status.cpp src/status.h src/power.cpp src/power.h
    src/upower.cpp src/profiles.cpp src/bus.cpp src/bus.h src/i18n.h)
add_library(status STATIC ${core_files})
target_link_libraries(status PUBLIC firmware Qt6::DBus Intl::Intl)

set(ui_files src/firmware-panel.cpp src/firmware-panel.h
    src/keyboard-panel.cpp src/keyboard-panel.h
    src/display.h src/display-panel.cpp src/display-panel.h src/kscreen.cpp src/kscreen.h
    src/window.cpp src/window.h src/tray.cpp)
add_library(desktop STATIC ${ui_files})
target_link_libraries(desktop PUBLIC status Qt6::Widgets KF6::WidgetsAddons)
if(KF6Screen_FOUND)
    target_compile_features(desktop PRIVATE cxx_std_20)
    target_compile_definitions(desktop PRIVATE HAVE_KSCREEN)
    target_link_libraries(desktop PRIVATE KF6::Screen)
else()
    message(STATUS "libkscreen was not found. Refresh rate controls are disabled.")
endif()

add_executable(openvantage src/main.cpp data/resources.qrc)
target_compile_definitions(openvantage PRIVATE
    LOCALEDIR="${CMAKE_INSTALL_FULL_LOCALEDIR}"
    PACKAGE_STRING="${PROJECT_NAME} ${PROJECT_VERSION}")
target_link_libraries(openvantage PRIVATE desktop)
set(app_id io.github.shakthirohanr.openvantage)
install(TARGETS openvantage RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/${app_id}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/${app_id}.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES data/${app_id}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES data/openvantage.1 DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)

set(helper_files helper/service.cpp helper/service.h)
set(auth_files helper/authorization.cpp helper/authorization.h)
set(helper_id ${app_id}.Firmware1)
if(BUILD_HELPER)
    find_package(PolkitQt6-1 REQUIRED)
    add_library(firmware-service STATIC ${helper_files})
    target_include_directories(firmware-service PUBLIC helper)
    target_link_libraries(firmware-service PUBLIC firmware Qt6::DBus)
    add_executable(openvantage-helper helper/main.cpp ${auth_files})
    target_link_libraries(openvantage-helper PRIVATE firmware-service PolkitQt6-1::Core)
    configure_file(helper/${helper_id}.service.in ${helper_id}.service @ONLY)
    install(TARGETS openvantage-helper RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${helper_id}.service"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/system-services)
    install(FILES helper/${helper_id}.conf DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/system.d)
    install(FILES helper/${app_id}.policy
        DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions)
endif()

if(BUILD_TESTING)
    find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_library(fake STATIC tests/fake.cpp tests/fake.h)
    target_link_libraries(fake PUBLIC status Qt6::Test)
    add_executable(status-test tests/status-test.cpp)
    target_link_libraries(status-test PRIVATE fake)
    add_dependencies(status-test openvantage)
    add_executable(window-test tests/window-test.cpp data/resources.qrc)
    target_link_libraries(window-test PRIVATE desktop fake)
    add_executable(display-test tests/display-test.cpp)
    target_link_libraries(display-test PRIVATE desktop fake)
    add_executable(keyboard-test tests/keyboard-test.cpp)
    target_link_libraries(keyboard-test PRIVATE desktop fake)
    if(KF6Screen_FOUND)
        target_compile_features(display-test PRIVATE cxx_std_20)
        target_compile_definitions(display-test PRIVATE HAVE_KSCREEN)
        target_link_libraries(display-test PRIVATE KF6::Screen)
    endif()
    set(suites status window display keyboard)
    if(BUILD_HELPER)
        add_executable(helper-test tests/helper-test.cpp)
        target_link_libraries(helper-test PRIVATE firmware-service fake)
        add_dependencies(helper-test openvantage)
        add_executable(policy-test tests/policy-test.cpp ${auth_files})
        target_link_libraries(policy-test PRIVATE fake firmware-service PolkitQt6-1::Core)
        list(APPEND suites helper policy)
    endif()
    foreach(test IN LISTS suites)
        add_test(NAME ${test}
            COMMAND "${DBUS_RUN_SESSION}" -- sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh"
                    "$<TARGET_FILE:${test}-test>"
            WORKING_DIRECTORY "$<TARGET_FILE_DIR:openvantage>")
        set_tests_properties(${test} PROPERTIES TIMEOUT 60
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
endif()

# Package only the source files explicitly listed here.
set(dist_name "${PROJECT_NAME}-${PROJECT_VERSION}")
set(dist_files CMakeLists.txt LICENSE README.md
    src/firmware.cpp src/firmware.h helper/main.cpp ${helper_files} ${auth_files}
    helper/${helper_id}.service.in helper/${helper_id}.conf helper/${app_id}.policy
    src/main.cpp ${core_files} ${ui_files}
    data/resources.qrc data/${app_id}.svg data/${app_id}.desktop data/${app_id}.metainfo.xml
    data/openvantage.1 packaging/README.md packaging/hardware.md
    tests/run.sh tests/policy-test.cpp tests/helper-test.cpp tests/status-test.cpp tests/window-test.cpp
    tests/display-test.cpp tests/keyboard-test.cpp tests/fake.cpp tests/fake.h)
set(dist_dir "${CMAKE_CURRENT_BINARY_DIR}/dist")
foreach(file IN LISTS dist_files)
    get_filename_component(dir "${file}" DIRECTORY)
    list(APPEND dist_dirs "${dist_dir}/${dist_name}/${dir}")
    list(APPEND copy_commands COMMAND "${CMAKE_COMMAND}" -E copy_if_different
         "${CMAKE_CURRENT_SOURCE_DIR}/${file}" "${dist_dir}/${dist_name}/${file}")
    list(APPEND archive_files "${dist_name}/${file}")
endforeach()
list(REMOVE_DUPLICATES dist_dirs)
add_custom_target(dist
    COMMAND "${CMAKE_COMMAND}" -E make_directory ${dist_dirs}
    ${copy_commands}
    COMMAND "${CMAKE_COMMAND}" -E chdir "${dist_dir}"
            "${CMAKE_COMMAND}" -E tar czf
            "${CMAKE_CURRENT_BINARY_DIR}/${dist_name}.tar.gz" ${archive_files}
    VERBATIM)
