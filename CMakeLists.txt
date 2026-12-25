cmake_minimum_required(VERSION 3.20)
project(EinsteinGo LANGUAGES CXX)

# 本项目依赖 EasyX 的 MSVC 库与 MSVC 专用编译选项
if(NOT MSVC)
    message(FATAL_ERROR "EinsteinGo 仅支持 MSVC（Visual Studio 生成器）")
endif()

# ---- C++ 标准：所有目标统一 C++20 ----
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---- 定位 EasyX：默认去当前 Visual Studio 安装目录找 ----
# EasyX 安装后位于 <VS安装目录>/VC/Auxiliary/VS，里面有 include/graphics.h 与 lib/x64、lib/x86
set(EASYX_ROOT "" CACHE PATH "EasyX 所在目录（含 include 与 lib，一般是 <VS>/VC/Auxiliary/VS）")
if(NOT EASYX_ROOT)
    if(DEFINED ENV{VCINSTALLDIR} AND EXISTS "$ENV{VCINSTALLDIR}/Auxiliary/VS/include/graphics.h")
        file(TO_CMAKE_PATH "$ENV{VCINSTALLDIR}/Auxiliary/VS" _easyx_candidate)
    elseif(CMAKE_GENERATOR_INSTANCE AND EXISTS "${CMAKE_GENERATOR_INSTANCE}/VC/Auxiliary/VS/include/graphics.h")
        set(_easyx_candidate "${CMAKE_GENERATOR_INSTANCE}/VC/Auxiliary/VS")
    endif()
    if(_easyx_candidate AND EXISTS "${_easyx_candidate}/include/graphics.h")
        set(EASYX_ROOT "${_easyx_candidate}" CACHE PATH "EasyX 所在目录（含 include 与 lib）" FORCE)
    endif()
endif()
if(NOT EASYX_ROOT OR NOT EXISTS "${EASYX_ROOT}/include/graphics.h")
    message(FATAL_ERROR "找不到 EasyX。请加 -DEASYX_ROOT=<Visual Studio 的 VC/Auxiliary/VS 目录>")
endif()

# 按目标平台位数选 lib/x64 或 lib/x86
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(EASYX_LIB_DIR "${EASYX_ROOT}/lib/x64")
else()
    set(EASYX_LIB_DIR "${EASYX_ROOT}/lib/x86")
endif()

# ---- 目标：唯一可执行文件 EinsteinGo.exe ----
# 注意：不要把 src/judge.cpp 和 src/bot.cpp 加到这里！它们由 embedded.cpp include
add_executable(EinsteinGo
    src/main.cpp
    src/embedded.cpp
    src/engine.cpp
    src/ui.cpp
    thirdparty/jsoncpp.cpp
)

target_include_directories(EinsteinGo PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty"
    "${EASYX_ROOT}/include"
)

# graphics.h 会按 UNICODE 宏自动 #pragma comment(lib, "EasyXw.lib" 或 "EasyXa.lib")，
# 但 VS 默认库目录不含 EasyX 的 lib，所以必须把它加进链接器搜索目录
target_link_directories(EinsteinGo PRIVATE "${EASYX_LIB_DIR}")

# INCLUDE_CPP：阻止 json.h 自动包含实现（见 2.5）
# UNICODE/_UNICODE：选择 EasyX 的 Unicode 版库 EasyXw.lib，并让 Windows API 走宽字符
target_compile_definitions(EinsteinGo PRIVATE INCLUDE_CPP UNICODE _UNICODE)

# /utf-8：源码按 UTF-8 解析，保证中文注释/字符串正确
target_compile_options(EinsteinGo PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# 产物统一放到 build/bin/<Debug|Release>/EinsteinGo.exe
set_target_properties(EinsteinGo PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
