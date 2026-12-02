# SPDX-FileCopyrightText: 2026 Jan Claußen <jan.claussen10@web.de>
#
# SPDX-License-Identifier: BSD-2-Clause

find_package(Qt6 REQUIRED COMPONENTS Test Qml)

# Besides the usual output, each test writes its results as JUnit XML here;
# CI turns them into a summary with tests/test-summary.py.
set(flimmer_test_results ${CMAKE_BINARY_DIR}/test-results)
file(MAKE_DIRECTORY ${flimmer_test_results})

# Measures which lines of src/ the tests run (GCC/Clang); see
# tests/coverage-summary.py.
option(FLIMMER_COVERAGE "Build the tests with coverage measurement" OFF)

if(FLIMMER_COVERAGE)
    # The app as well, which no test runs: code that only the app builds then
    # counts as not covered instead of being left out of the total.
    target_compile_options(flimmer PRIVATE --coverage -O0)
    target_link_options(flimmer PRIVATE --coverage)
endif()

# Each test builds the sources it needs, so it runs without the QML module and
# without a server.
function(flimmer_add_test name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;LIBRARIES")
    qt_add_executable(${name} ${name}.cpp ${arg_SOURCES})
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(${name} PRIVATE Qt6::Test ${arg_LIBRARIES})
    if(FLIMMER_COVERAGE)
        # Unoptimised, so every line counts where it is written.
        target_compile_options(${name} PRIVATE --coverage -O0)
        target_link_options(${name} PRIVATE --coverage)
    endif()
    add_test(
        NAME ${name}
        COMMAND ${name} -o -,txt -o ${flimmer_test_results}/${name}.xml,junitxml
    )
    # No display or user settings are touched.
    set_tests_properties(
        ${name}
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endfunction()

flimmer_add_test(
    test_serverconfig
    SOURCES ${PROJECT_SOURCE_DIR}/src/serverconfig.cpp
    LIBRARIES Qt6::Core
)

flimmer_add_test(
    test_m3u
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/m3u.cpp
        ${PROJECT_SOURCE_DIR}/src/epgstore.cpp
    LIBRARIES Qt6::Core
)

flimmer_add_test(
    test_xmltv
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/xmltv.cpp
        ${PROJECT_SOURCE_DIR}/src/epgstore.cpp
    LIBRARIES Qt6::Core
)

flimmer_add_test(
    test_epgstore
    SOURCES ${PROJECT_SOURCE_DIR}/src/epgstore.cpp
    LIBRARIES Qt6::Core
)

flimmer_add_test(
    test_channelmodel
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/channelmodel.h
        ${PROJECT_SOURCE_DIR}/src/channelmodel.cpp
        ${PROJECT_SOURCE_DIR}/src/epgstore.cpp
    LIBRARIES Qt6::Core Qt6::Qml
)

flimmer_add_test(
    test_epgdatabase
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/epgdatabase.cpp
        ${PROJECT_SOURCE_DIR}/src/epgstore.cpp
    LIBRARIES Qt6::Core Qt6::Sql
)

flimmer_add_test(
    test_streambuffer
    SOURCES ${PROJECT_SOURCE_DIR}/src/streambuffer.cpp
    LIBRARIES Qt6::Core
)

flimmer_add_test(
    test_streamproxy
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/streamproxy.cpp
        ${PROJECT_SOURCE_DIR}/src/streambuffer.cpp
        ${PROJECT_SOURCE_DIR}/src/networkauth.cpp
        ${PROJECT_SOURCE_DIR}/src/serverconfig.cpp
    LIBRARIES Qt6::Core Qt6::Network
)

flimmer_add_test(
    test_streamrecorder
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/streamrecorder.h
        ${PROJECT_SOURCE_DIR}/src/streamrecorder.cpp
        ${PROJECT_SOURCE_DIR}/src/streamproxy.cpp
        ${PROJECT_SOURCE_DIR}/src/streambuffer.cpp
        ${PROJECT_SOURCE_DIR}/src/networkauth.cpp
        ${PROJECT_SOURCE_DIR}/src/serverconfig.cpp
    LIBRARIES Qt6::Core Qt6::Network Qt6::Qml
)

flimmer_add_test(
    test_sourceconfig
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/sources/sourceconfig.cpp
        ${PROJECT_SOURCE_DIR}/src/serverconfig.cpp
    LIBRARIES Qt6::Core
)

flimmer_add_test(
    test_tvhapi
    SOURCES
        ${PROJECT_SOURCE_DIR}/src/tvhapi.h
        ${PROJECT_SOURCE_DIR}/src/tvhapi.cpp
        ${PROJECT_SOURCE_DIR}/src/networkauth.cpp
        ${PROJECT_SOURCE_DIR}/src/serverconfig.cpp
    LIBRARIES Qt6::Core Qt6::Network
)

# The sources and what they use; Source::create() needs all of them.
set(flimmer_source_files
    ${PROJECT_SOURCE_DIR}/src/sources/source.h
    ${PROJECT_SOURCE_DIR}/src/sources/source.cpp
    ${PROJECT_SOURCE_DIR}/src/sources/sourceconfig.cpp
    ${PROJECT_SOURCE_DIR}/src/sources/tvheadendsource.h
    ${PROJECT_SOURCE_DIR}/src/sources/tvheadendsource.cpp
    ${PROJECT_SOURCE_DIR}/src/sources/m3usource.h
    ${PROJECT_SOURCE_DIR}/src/sources/m3usource.cpp
    ${PROJECT_SOURCE_DIR}/src/serverconfig.cpp
    ${PROJECT_SOURCE_DIR}/src/tvhapi.h
    ${PROJECT_SOURCE_DIR}/src/tvhapi.cpp
    ${PROJECT_SOURCE_DIR}/src/networkauth.cpp
    ${PROJECT_SOURCE_DIR}/src/epgstore.cpp
    ${PROJECT_SOURCE_DIR}/src/m3u.cpp
    ${PROJECT_SOURCE_DIR}/src/xmltv.cpp
    ${PROJECT_SOURCE_DIR}/src/streamproxy.cpp
    ${PROJECT_SOURCE_DIR}/src/streambuffer.cpp
)

foreach(test test_source test_tvheadendsource test_m3usource)
    flimmer_add_test(
        ${test}
        SOURCES ${flimmer_source_files}
        LIBRARIES Qt6::Core Qt6::Network
    )
endforeach()

add_subdirectory(integration)
