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

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)

qt_add_executable(FloatingBall WIN32
    main.cpp
    floatingball.h
    floatingball.cpp
    iconfactory.h
    iconfactory.cpp
)

target_link_libraries(FloatingBall PRIVATE Qt6::Widgets)

if(WIN32)
    target_link_libraries(FloatingBall PRIVATE user32 shell32)
endif()

set_target_properties(FloatingBall PROPERTIES
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME "FloatingBall"
)
