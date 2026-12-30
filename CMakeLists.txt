cmake_minimum_required(VERSION 3.20)
project(openvantage VERSION 0.0.1 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)
find_package(Qt6 REQUIRED COMPONENTS Core DBus)

set(CMAKE_CXX_EXTENSIONS OFF)
add_library(status STATIC src/status.cpp src/status.h)
target_compile_features(status PUBLIC cxx_std_17)
target_include_directories(status PUBLIC src)
target_link_libraries(status PUBLIC Qt6::Core Qt6::DBus)

add_executable(openvantage src/main.cpp)
target_compile_definitions(openvantage PRIVATE
    PACKAGE_STRING="${PROJECT_NAME} ${PROJECT_VERSION}")
target_link_libraries(openvantage PRIVATE status)
install(TARGETS openvantage RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
    find_program(DBUS_RUN_SESSION dbus-run-session REQUIRED)
    add_executable(status-test tests/status-test.cpp)
    target_link_libraries(status-test PRIVATE status)
    add_dependencies(status-test openvantage)
    add_test(NAME status
        COMMAND "${DBUS_RUN_SESSION}" -- sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/run.sh"
                "$<TARGET_FILE:status-test>"
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:openvantage>")
    set_tests_properties(status PROPERTIES TIMEOUT 30)
endif()

# Package only the source files explicitly listed here.
set(dist_name "${PROJECT_NAME}-${PROJECT_VERSION}")
set(dist_files CMakeLists.txt LICENSE README.md
    src/main.cpp src/status.cpp src/status.h tests/run.sh tests/status-test.cpp)
set(dist_dir "${CMAKE_CURRENT_BINARY_DIR}/dist")
foreach(file IN LISTS dist_files)
    list(APPEND copy_commands COMMAND "${CMAKE_COMMAND}" -E copy_if_different
         "${CMAKE_CURRENT_SOURCE_DIR}/${file}" "${dist_dir}/${dist_name}/${file}")
    list(APPEND archive_files "${dist_name}/${file}")
endforeach()
add_custom_target(dist
    COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${dist_dir}/${dist_name}/src" "${dist_dir}/${dist_name}/tests"
    ${copy_commands}
    COMMAND "${CMAKE_COMMAND}" -E chdir "${dist_dir}"
            "${CMAKE_COMMAND}" -E tar czf
            "${CMAKE_CURRENT_BINARY_DIR}/${dist_name}.tar.gz" ${archive_files}
    VERBATIM)
