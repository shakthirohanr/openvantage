cmake_minimum_required(VERSION 3.20)
project(openvantage VERSION 0.0.1 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)
find_package(Qt6 REQUIRED COMPONENTS Core DBus Widgets)
find_package(Intl REQUIRED)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(firmware STATIC src/firmware.cpp src/firmware.h)
target_compile_features(firmware PUBLIC cxx_std_17)
target_include_directories(firmware PUBLIC src)
target_link_libraries(firmware PUBLIC Qt6::Core)

set(core_files src/status.cpp src/status.h src/power.cpp src/power.h
    src/upower.cpp src/profiles.cpp src/bus.cpp src/bus.h src/i18n.h)
add_library(status STATIC ${core_files})
target_link_libraries(status PUBLIC firmware Qt6::DBus Intl::Intl)

set(ui_files src/window.cpp src/window.h src/tray.cpp)
add_library(desktop STATIC ${ui_files})
target_link_libraries(desktop PUBLIC status Qt6::Widgets)

add_executable(openvantage src/main.cpp data/resources.qrc)
target_compile_definitions(openvantage PRIVATE
    LOCALEDIR="${CMAKE_INSTALL_FULL_LOCALEDIR}"
    PACKAGE_STRING="${PROJECT_NAME} ${PROJECT_VERSION}")
target_link_libraries(openvantage PRIVATE desktop)
set(app_id io.github.shakthirohanr.openvantage)
install(TARGETS openvantage RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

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
    set(suites status window)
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
    src/firmware.cpp src/firmware.h
    src/main.cpp ${core_files} ${ui_files}
    data/resources.qrc data/${app_id}.svg
    tests/run.sh tests/status-test.cpp tests/window-test.cpp tests/fake.cpp tests/fake.h)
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
