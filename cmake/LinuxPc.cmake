file(STRINGS "${CMAKE_SOURCE_DIR}/cmake/PcSources.txt" B5_PC_RELATIVE_SOURCES)
set(B5_PC_SOURCES)
foreach (B5_PC_RELATIVE_SOURCE IN LISTS B5_PC_RELATIVE_SOURCES)
    list(APPEND B5_PC_SOURCES "${CMAKE_SOURCE_DIR}/${B5_PC_RELATIVE_SOURCE}")
endforeach()
list(APPEND B5_PC_SOURCES "${CMAKE_SOURCE_DIR}/src/linux/Win32Ini.cpp")

set(B5_PC_MISSING_SOURCES)
foreach (B5_PC_SOURCE IN LISTS B5_PC_SOURCES)
    if (NOT EXISTS "${B5_PC_SOURCE}")
        list(APPEND B5_PC_MISSING_SOURCES "${B5_PC_SOURCE}")
    endif()
endforeach()
if (B5_PC_MISSING_SOURCES)
    list(JOIN B5_PC_MISSING_SOURCES "\n  " B5_PC_MISSING_SOURCE_TEXT)
    message(FATAL_ERROR "Canonical PC sources missing on disk:\n  ${B5_PC_MISSING_SOURCE_TEXT}")
endif()

list(LENGTH B5_PC_SOURCES B5_PC_SOURCE_COUNT)
message(STATUS "Linux PC object build: ${B5_PC_SOURCE_COUNT} canonical translation units")

add_library(Burnout5Pc OBJECT ${B5_PC_SOURCES})
target_compile_features(Burnout5Pc PRIVATE cxx_std_17)
target_compile_definitions(Burnout5Pc PRIVATE _WIN64)
target_compile_options(Burnout5Pc PRIVATE
    -fms-extensions
    -Wno-deprecated-literal-operator
    -Wno-inconsistent-missing-override
    -Wno-invalid-offsetof
    -Wno-nonportable-include-path
    -Wno-tautological-constant-out-of-range-compare)
target_include_directories(Burnout5Pc PRIVATE
    "${CMAKE_SOURCE_DIR}/src/linux/include"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/vendor/EABase/include/Common"
    "${CMAKE_SOURCE_DIR}/vendor/EASTL/include"
    "${CMAKE_SOURCE_DIR}/vendor/EAThread/include"
    "${CMAKE_SOURCE_DIR}/vendor/renderware/include"
    "${CMAKE_SOURCE_DIR}/vendor/PPMalloc/include"
    "${CMAKE_SOURCE_DIR}/vendor/coreallocator/include"
    "${CMAKE_SOURCE_DIR}/vendor/zlib/src"
    "${CMAKE_SOURCE_DIR}/vendor/lua/src"
    "${CMAKE_SOURCE_DIR}/src/GameShared/GameClasses/Development"
    "${CMAKE_SOURCE_DIR}/vendor/dirtysdk/include"
    "${CMAKE_SOURCE_DIR}/vendor/zlib/include"
    "${CMAKE_SOURCE_DIR}/vendor/SDL/include")
target_link_libraries(Burnout5Pc PRIVATE EABase EASTL EAThread)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/PcSources.txt")
