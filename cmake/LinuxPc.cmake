file(STRINGS "${CMAKE_SOURCE_DIR}/cmake/PcSources.txt" B5_PC_RELATIVE_SOURCES)
set(B5_PC_SOURCES)
foreach (B5_PC_RELATIVE_SOURCE IN LISTS B5_PC_RELATIVE_SOURCES)
    list(APPEND B5_PC_SOURCES "${CMAKE_SOURCE_DIR}/${B5_PC_RELATIVE_SOURCE}")
endforeach()
list(REMOVE_ITEM B5_PC_SOURCES
    "${CMAKE_SOURCE_DIR}/src/GameShared/GameClasses/System/PC/CgsHardwareInitPC.cpp"
    "${CMAKE_SOURCE_DIR}/src/GameShared/GameClasses/System/PC/CgsCrashHandlerPC.cpp"
    "${CMAKE_SOURCE_DIR}/src/GameShared/GameClasses/System/PC/CgsAudioOutputPC.cpp"
    "${CMAKE_SOURCE_DIR}/vendor/EAThread/source/pc/eathread_callstack_win64.cpp")
list(FILTER B5_PC_SOURCES EXCLUDE REGEX "/vendor/EAThread/")
list(APPEND B5_PC_SOURCES
    "${CMAKE_SOURCE_DIR}/vendor/EAThread/source/pc/eathread_x360align.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/Win32Ini.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/Win32System.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/Win32Crypto.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/Win32Text.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/LinuxKeyboardPC.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/LinuxHardwareInitSDL.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/LinuxCrashHandler.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/LinuxAudioOutputSDL.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/D3D9Listener.cpp"
    "${CMAKE_SOURCE_DIR}/src/linux/VulkanBackend.cpp")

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
target_compile_definitions(Burnout5Pc PRIVATE
    B5_HOST_X64
    EAT_ASSERT_ENABLED=1
    _stricmp=strcasecmp
    _strnicmp=strncasecmp
    strnicmp=strncasecmp
    _vsnprintf=vsnprintf
    "_TRUNCATE=((size_t)-1)")
target_compile_options(Burnout5Pc PRIVATE
    -fms-extensions
    -include strings.h
    -Wno-deprecated-literal-operator
    -Wno-inconsistent-missing-override
    -Wno-invalid-offsetof
    -Wno-nonportable-include-path
    -Wno-tautological-constant-out-of-range-compare)
find_path(B5_WINE_D3D9_INCLUDE_DIR d3d9.h PATHS /usr/include/wine/windows REQUIRED)
target_include_directories(Burnout5Pc PRIVATE
    "${CMAKE_SOURCE_DIR}/src/linux/include"
    "${B5_WINE_D3D9_INCLUDE_DIR}"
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
    "${CMAKE_SOURCE_DIR}/vendor/SDL/include"
    "${CMAKE_SOURCE_DIR}/vendor/FFmpeg"
    "${CMAKE_SOURCE_DIR}/vendor/ffmpeg-build/include"
    "${CMAKE_SOURCE_DIR}/vendor/vkd3d/include")
find_package(OpenSSL REQUIRED)
find_library(B5_OPENSSL_CRYPTO NAMES crypto PATHS /usr/lib64 /usr/lib/x86_64-linux-gnu REQUIRED)
find_package(SDL3 REQUIRED CONFIG)
find_package(Vulkan REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(B5_LUA REQUIRED IMPORTED_TARGET lua5.1)
set(B5_FFMPEG_ROOT "${CMAKE_SOURCE_DIR}/vendor/ffmpeg-build")
set(B5_FFMPEG_LIBRARIES
    "${B5_FFMPEG_ROOT}/lib/libavformat.a"
    "${B5_FFMPEG_ROOT}/lib/libavcodec.a"
    "${B5_FFMPEG_ROOT}/lib/libswscale.a"
    "${B5_FFMPEG_ROOT}/lib/libswresample.a"
    "${B5_FFMPEG_ROOT}/lib/libavutil.a")
target_link_libraries(Burnout5Pc PRIVATE ${B5_OPENSSL_CRYPTO} SDL3::SDL3 Vulkan::Vulkan)

add_executable(BurnoutPC $<TARGET_OBJECTS:Burnout5Pc>)
target_link_libraries(BurnoutPC PRIVATE
    Burnout5Pc EAThread PkgConfig::B5_LUA ${B5_FFMPEG_LIBRARIES}
    "${CMAKE_SOURCE_DIR}/vendor/vkd3d/lib/libvkd3d-shader.so" m pthread)
set_target_properties(BurnoutPC PROPERTIES BUILD_RPATH "$ORIGIN/vendor/vkd3d/lib")
file(CREATE_LINK "${CMAKE_SOURCE_DIR}/vendor/vkd3d" "${CMAKE_BINARY_DIR}/vendor/vkd3d" SYMBOLIC)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/cmake/PcSources.txt")
