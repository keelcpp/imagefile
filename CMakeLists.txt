cmake_minimum_required(VERSION 3.21)
project(keel_imagefile VERSION 1.2.1 LANGUAGES CXX)

option(KEEL_IMAGEFILE_WITH_HIGHWAY "Enable Google Highway SIMD acceleration in keel_imagefile" ON)
option(KEEL_IMAGEFILE_NO_EXCEPTIONS_RTTI "Compile keel_imagefile without C++ exceptions and RTTI" OFF)
option(KEEL_IMAGEFILE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in keel_imagefile" ${PROJECT_IS_TOP_LEVEL})
option(KEEL_IMAGEFILE_BUILD_TESTS "Build keel_imagefile unit tests and header purity checks" ${PROJECT_IS_TOP_LEVEL})
option(KEEL_IMAGEFILE_UNITY_BUILD "Enable unity build on keel_imagefile" OFF)

if(NOT TARGET keel::keel)
    find_package(keel QUIET CONFIG)
endif()
if(NOT TARGET keel::keel)
    include(FetchContent)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../keel/CMakeLists.txt" AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_KEEL)
        set(FETCHCONTENT_SOURCE_DIR_KEEL "${CMAKE_CURRENT_SOURCE_DIR}/../keel" CACHE PATH "Local keel checkout")
    endif()
    if(KEEL_IMAGEFILE_NO_EXCEPTIONS_RTTI)
        set(KEEL_NO_EXCEPTIONS_RTTI ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(
        keel
        GIT_REPOSITORY https://github.com/keelcpp/keel.git
        GIT_TAG        befcdeb5e42861791535c3a22948cf14f3b50241
    )
    FetchContent_MakeAvailable(keel)
endif()

if(NOT TARGET keel::compress)
    find_package(keel_compress QUIET CONFIG)
    if(TARGET keel::keel_compress AND NOT TARGET keel::compress)
        add_library(keel::compress ALIAS keel::keel_compress)
    endif()
endif()
if(NOT TARGET keel::compress)
    include(FetchContent)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../compress/CMakeLists.txt" AND NOT DEFINED FETCHCONTENT_SOURCE_DIR_KEEL_COMPRESS)
        set(FETCHCONTENT_SOURCE_DIR_KEEL_COMPRESS "${CMAKE_CURRENT_SOURCE_DIR}/../compress" CACHE PATH "Local keel_compress checkout")
    endif()
    if(KEEL_IMAGEFILE_NO_EXCEPTIONS_RTTI)
        set(KEEL_COMPRESS_NO_EXCEPTIONS_RTTI ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(
        keel_compress
        GIT_REPOSITORY https://github.com/keelcpp/compress.git
        GIT_TAG        b16f1b5483c91e95f695c4875217a49ef800617f
    )
    FetchContent_MakeAvailable(keel_compress)
endif()

if(KEEL_IMAGEFILE_WITH_HIGHWAY)
    if(NOT TARGET hwy)
        find_package(hwy QUIET CONFIG)
        if(TARGET hwy::hwy AND NOT TARGET hwy)
            add_library(hwy ALIAS hwy::hwy)
        endif()
    endif()
    if(NOT TARGET hwy)
        include(FetchContent)
        set(HWY_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
        set(HWY_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(HWY_ENABLE_INSTALL ON CACHE BOOL "" FORCE)
        set(HWY_ENABLE_CONTRIB OFF CACHE BOOL "" FORCE)
        set(_keel_imagefile_saved_warn_deprecated "${CMAKE_WARN_DEPRECATED}")
        set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            highway
            GIT_REPOSITORY https://github.com/google/highway.git
            GIT_TAG        1.2.0
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(highway)
        if(DEFINED _keel_imagefile_saved_warn_deprecated AND NOT "${_keel_imagefile_saved_warn_deprecated}" STREQUAL "")
            set(CMAKE_WARN_DEPRECATED "${_keel_imagefile_saved_warn_deprecated}" CACHE BOOL "" FORCE)
        endif()
    endif()
endif()

set(KEEL_IMAGEFILE_SOURCES
    src/image.cpp
    src/png.cpp
    src/jpeg.cpp
    src/tiff.cpp
    src/bmp.cpp
    src/tga.cpp
    src/pnm.cpp
    src/gif.cpp
    src/webp.cpp
)
if(KEEL_IMAGEFILE_WITH_HIGHWAY)
    list(APPEND KEEL_IMAGEFILE_SOURCES src/jpeg_highway.cpp)
else()
    list(APPEND KEEL_IMAGEFILE_SOURCES src/jpeg_portable.cpp)
endif()

add_library(keel_imagefile STATIC ${KEEL_IMAGEFILE_SOURCES})
add_library(keel::imagefile ALIAS keel_imagefile)

target_link_libraries(keel_imagefile
    PUBLIC  keel::keel
    PRIVATE keel::compress
)
if(KEEL_IMAGEFILE_WITH_HIGHWAY)
    target_link_libraries(keel_imagefile PRIVATE hwy)
    target_compile_definitions(keel_imagefile PRIVATE KEEL_IMAGEFILE_WITH_HIGHWAY=1)
    get_target_property(_keel_imagefile_hwy_inc hwy INTERFACE_INCLUDE_DIRECTORIES)
    if(_keel_imagefile_hwy_inc)
        target_include_directories(keel_imagefile SYSTEM PRIVATE ${_keel_imagefile_hwy_inc})
    endif()
endif()

target_compile_features(keel_imagefile PUBLIC cxx_std_20)
set_target_properties(keel_imagefile PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)

if(KEEL_IMAGEFILE_UNITY_BUILD)
    set_target_properties(keel_imagefile PROPERTIES UNITY_BUILD ON)
endif()

target_include_directories(keel_imagefile
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(MSVC)
    target_compile_options(keel_imagefile PRIVATE /bigobj)
    if(KEEL_IMAGEFILE_NO_EXCEPTIONS_RTTI)
        string(REGEX REPLACE "/EH[a-z]+" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        string(REGEX REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        target_compile_options(keel_imagefile PUBLIC /EHs-c- /GR-)
        target_compile_definitions(keel_imagefile PUBLIC _HAS_EXCEPTIONS=0)
    endif()
else()
    if(KEEL_IMAGEFILE_NO_EXCEPTIONS_RTTI)
        target_compile_options(keel_imagefile PUBLIC -fno-exceptions -fno-rtti)
    endif()
endif()

if(KEEL_IMAGEFILE_BUILD_TESTS)
    enable_testing()
endif()

keel_enforce_guidelines(keel_imagefile
    SCOPE ALL
    BAN_STL ON
    BAN_RAW_INTS ALL
    BAN_RAW_FLOATS ALL
    BAN_ARITHMETIC_STATIC_CAST ALL
    ALLOW_STDEXCEPT OFF
    HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
    SCAN_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ALLOWED_ANGLE_PREFIXES "hwy/"
    STANDALONE_HEADERS ${KEEL_IMAGEFILE_BUILD_TESTS}
    TEST_NAME test_guidelines_headers
    WARNINGS ON
    WARNINGS_AS_ERRORS ${KEEL_IMAGEFILE_WARNINGS_AS_ERRORS}
)

include(CMakePackageConfigHelpers)
install(TARGETS keel_imagefile EXPORT keel_imagefileTargets
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)
install(DIRECTORY include/keel DESTINATION include)
install(EXPORT keel_imagefileTargets
    FILE keel_imagefileTargets.cmake
    NAMESPACE keel::
    DESTINATION lib/cmake/keel_imagefile
)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/keel_imagefileConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/keel_imagefileConfig.cmake"
    INSTALL_DESTINATION lib/cmake/keel_imagefile
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/keel_imagefileConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/keel_imagefileConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/keel_imagefileConfigVersion.cmake"
    DESTINATION lib/cmake/keel_imagefile
)

if(KEEL_IMAGEFILE_BUILD_TESTS)
    add_executable(test_imagefile tests/test_imagefile.cpp)
    target_link_libraries(test_imagefile PRIVATE keel::imagefile keel::compress)
    target_compile_definitions(test_imagefile PRIVATE
        KEEL_IMAGEFILE_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    )
    keel_enforce_guidelines(test_imagefile
        SCOPE ALL
        BAN_STL ON
        BAN_RAW_INTS ALL
        BAN_RAW_FLOATS ALL
        BAN_ARITHMETIC_STATIC_CAST ALL
        ALLOW_STDEXCEPT OFF
        WARNINGS ON
        WARNINGS_AS_ERRORS ${KEEL_IMAGEFILE_WARNINGS_AS_ERRORS}
    )
    add_test(NAME test_imagefile COMMAND test_imagefile)

    get_target_property(KEEL_CORE_INC_DIRS keel::keel INTERFACE_INCLUDE_DIRECTORIES)
    set(KEEL_CORE_INC_CLEAN "")
    foreach(IDIR IN LISTS KEEL_CORE_INC_DIRS)
        string(REGEX REPLACE "\\$<BUILD_INTERFACE:([^>]+)>" "\\1" IDIR_STRIPPED "${IDIR}")
        if(NOT IDIR_STRIPPED MATCHES "\\$<INSTALL_INTERFACE:" AND EXISTS "${IDIR_STRIPPED}")
            list(APPEND KEEL_CORE_INC_CLEAN "${IDIR_STRIPPED}")
        endif()
    endforeach()
    string(REPLACE ";" "|" KEEL_DEP_INC_JOINED "${KEEL_CORE_INC_CLEAN}")
    string(REPLACE ";" "|" KEEL_STD_INC_JOINED "${CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES}")

    add_test(
        NAME test_header_purity
        COMMAND ${CMAKE_COMMAND}
            "-DKEEL_INCLUDE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/include"
            "-DKEEL_DEP_INC_DIRS=${KEEL_DEP_INC_JOINED}"
            "-DCOMPILER_PATH=${CMAKE_CXX_COMPILER}"
            "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DSTD_INC_DIRS=${KEEL_STD_INC_JOINED}"
            "-DCMAKE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckHeaderPurity.cmake"
    )
endif()
