cmake_minimum_required(VERSION 3.16)

project(DesktopFloatingBall
    VERSION 1.0.0
    DESCRIPTION "A desktop floating ball built with Qt6"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg)
find_package(Qt6 QUIET COMPONENTS Test)

# Locate windeployqt next to the Qt6 that CMake just found; no hardcoded path.
if(WIN32)
    get_target_property(_qt_qmake_executable Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qt_qmake_executable}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt.exe
        HINTS "${_qt_bin_dir}" "${Qt6_DIR}/../../../bin"
    )
endif()

qt_add_executable(FloatingBall WIN32
    main.cpp
    floatingball.h
    floatingball.cpp
    comicmenu.h
    comicmenu.cpp
    iconfactory.h
    iconfactory.cpp
    actioncatalog.h
    actioncatalog.cpp
    physics.h
    physics.cpp
)

target_include_directories(FloatingBall PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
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

# Deploy only the Qt runtime matching the current build configuration next to
# the executable, so it can run without Qt in PATH:
#   Debug   -> windeployqt --debug   (Qt6Cored.dll, platforms/qwindowsd.dll, ...)
#   Release -> windeployqt --release (Qt6Core.dll,  platforms/qwindows.dll, ...)
if(WINDEPLOYQT_EXECUTABLE)
    add_custom_command(TARGET FloatingBall POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                $<IF:$<CONFIG:Debug>,--debug,--release>
                "$<TARGET_FILE:FloatingBall>"
        COMMENT "Deploying Qt runtime with windeployqt ($<CONFIG>)"
    )
else()
    message(WARNING "windeployqt.exe not found; Qt runtime will not be deployed automatically")
endif()

set_target_properties(FloatingBall PROPERTIES
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME "FloatingBall"
)

# 物理层单测（只用 Qt Core + Qt Test，不依赖 Widgets）：ctest --test-dir build -C Debug
if(TARGET Qt6::Test)
    enable_testing()
    add_executable(PhysicsTests
        physics_test.cpp
        physics.h
        physics.cpp
    )
    target_link_libraries(PhysicsTests PRIVATE Qt6::Core Qt6::Test)
    set_target_properties(PhysicsTests PROPERTIES
        OUTPUT_NAME "PhysicsTests"
        WIN32_EXECUTABLE FALSE
    )
    add_test(NAME PhysicsTests COMMAND PhysicsTests)
else()
    message(WARNING "Qt6::Test not found; physics unit tests will not be built")
endif()
