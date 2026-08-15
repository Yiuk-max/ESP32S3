cmake_minimum_required(VERSION 3.16)

project(Esp32TelemetryPanel VERSION 1.0.0 LANGUAGES CXX)

# 自动处理 Qt 的 moc / uic / rcc
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 优先 Qt6，找不到则回退 Qt5（代码里已做 Qt5/Qt6 API 兼容处理）
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Network)

add_executable(Esp32TelemetryPanel
    main.cpp
    Autostart.h
    Autostart.cpp
    LocalConfig.h
    LocalConfig.cpp
    MainWindow.h
    MainWindow.cpp
    MainWindowControlPage.cpp
    MainWindowWifiPage.cpp
    MainWindowGifPage.cpp
    MainWindowAiPage.cpp
    MainWindowSensorPage.h
    MainWindowSensorPage.cpp
    SensorPanelPreview.h
    SensorPanelPreview.cpp
    SensorFetcher.h
    SensorFetcher.cpp
    ChatPage.h
    ChatPage.cpp
    TelemetryClient.h
    TelemetryClient.cpp
    resources.qrc
)

target_link_libraries(Esp32TelemetryPanel PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Windows：开机自启动用 COM(IShellLink) + SHGetKnownFolderPath 创建“启动”文件夹快捷方式
# （不修改注册表），需要 shell32 / ole32 / uuid
if(WIN32)
    target_link_libraries(Esp32TelemetryPanel PRIVATE shell32 ole32 uuid)
endif()

# 把 tools/（gif_prepare.py + run.bat）复制到构建目录，运行时按可执行文件所在目录查找
add_custom_command(TARGET Esp32TelemetryPanel POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/tools ${CMAKE_BINARY_DIR}/tools
    COMMENT "Copying tools/ (gif_prepare.py) to build dir"
)

# Windows：GUI 子系统（无黑框控制台）+ 可执行文件图标
if(WIN32)
    set_target_properties(Esp32TelemetryPanel PROPERTIES
        WIN32_EXECUTABLE TRUE            # GUI 子系统：启动不弹 cmd 黑窗，关窗即正常退出
        RC_ICONS "${CMAKE_CURRENT_SOURCE_DIR}/app.ico"
    )
endif()

# MSVC 下强制 UTF-8 源码编码（源码含中文注释，避免乱码/警告）
if(MSVC)
    target_compile_options(Esp32TelemetryPanel PRIVATE /utf-8)
endif()
