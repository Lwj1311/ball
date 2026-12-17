cmake_minimum_required(VERSION 3.16)

project(DesktopFloatingBall
    VERSION 1.0.0
    DESCRIPTION "A desktop floating ball built with Qt 6.8.3"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg)

qt_add_executable(FloatingBall WIN32
    main.cpp
    floatingball.h
    floatingball.cpp
    iconfactory.h
    iconfactory.cpp
)

target_link_libraries(FloatingBall PRIVATE Qt6::Widgets Qt6::Svg)

if(WIN32)
    target_sources(FloatingBall PRIVATE resources/app.rc)
    target_link_libraries(FloatingBall PRIVATE user32 shell32)
endif()

# 把界面素材（悬浮球、星环图标）拷贝到可执行文件旁边，程序运行时从该目录加载。
add_custom_command(TARGET FloatingBall POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/resources"
            "$<TARGET_FILE_DIR:FloatingBall>/resources"
    COMMENT "Copying resources/ next to the executable"
)

set_target_properties(FloatingBall PROPERTIES
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME "FloatingBall"
)
