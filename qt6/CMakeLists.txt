cmake_minimum_required(VERSION 3.21)
project(BigFishReplyQt VERSION 0.1.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

# /utf-8 是硬要求：源码里有大量中文字面量，缺了这个 MSVC 会按 GBK 解析，
# 编出来全是乱码甚至编译失败。
if(MSVC)
    # /showIncludes 是 CMake 用来做依赖跟踪的，会把日志刷满中文乱码，
    # 编译日志要看报错时关掉它更清爽
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "")
    add_compile_options(/utf-8 /EHsc /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Svg)

set(BF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../src")
set(BF_LIB  "${CMAKE_CURRENT_SOURCE_DIR}/../release")

# 业务层沿用原来的 DLL，不重写：core/bili/ai/engine/report 都已经验证过，
# Qt 只负责界面这一层，改动面最小。
add_executable(BigFishReplyQt WIN32
    main.cpp
    LoginDialog.cpp
    MainWindow.cpp
    Bridge.cpp
    Theme.cpp
    Pages_Overview.cpp
    Pages_Settings.cpp
    Pages_Misc.cpp
    Pages_Post.cpp
    Pages_Server.cpp
    RemoteClient.cpp
    SshRunner.cpp
    ServerProbe.cpp
    ${BF_ROOT}/qrcodegen.cpp
    # 头文件也要列进来：AUTOMOC 只扫源文件列表里的头文件，
    # 漏了 Pages.h 就会缺 BasePage 的 staticMetaObject 和 toast 信号
    LoginDialog.h
    MainWindow.h
    Bridge.h
    Theme.h
    Pages.h
    Pages_Server.h
    RemoteClient.h
    SshRunner.h
    ServerProbe.h
)

target_include_directories(BigFishReplyQt PRIVATE
    "${BF_ROOT}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(BigFishReplyQt PRIVATE
    Qt6::Widgets
    Qt6::Network
    Qt6::Svg
    "${BF_LIB}/bf_core.lib"
    "${BF_LIB}/bf_bili.lib"
    "${BF_LIB}/bf_ai.lib"
    "${BF_LIB}/bf_engine.lib"
    "${BF_LIB}/bf_report.lib"
    "${BF_LIB}/bf_net.lib"
    advapi32.lib
    shell32.lib
    ole32.lib
)

# 界面资源
qt_add_resources(BigFishReplyQt "assets"
    PREFIX "/"
    FILES
        res/theme.qss
        res/icon.png
)

# 可执行文件图标（Windows 资源段）
if(WIN32)
    set(APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/res/icon.ico")
    if(EXISTS "${APP_ICON}")
        configure_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/res/app.rc.in"
            "${CMAKE_CURRENT_BINARY_DIR}/app.rc"
            @ONLY)
        target_sources(BigFishReplyQt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
    endif()
endif()

install(TARGETS BigFishReplyQt RUNTIME DESTINATION .)
