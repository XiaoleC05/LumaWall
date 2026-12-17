cmake_minimum_required(VERSION 3.21)
project(LumaWall VERSION 1.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network)

add_library(lumawall_core STATIC
    src/core/models.cpp
    src/core/settings.cpp
    src/core/steamimporter.cpp
    src/core/securityscanner.cpp
    src/core/rotation.cpp
    src/core/autostart.cpp
    src/core/workerarguments.cpp
    src/core/scenecompat.cpp
)
target_include_directories(lumawall_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(lumawall_core PUBLIC Qt6::Core)
target_compile_options(lumawall_core PRIVATE -Wall -Wextra -Wno-unused-parameter)

add_executable(lumawall_tests tests/test_main.cpp)
target_link_libraries(lumawall_tests PRIVATE lumawall_core Qt6::Core)

# UI target is added when the native shell sources are present.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/main.cpp")
    add_executable(LumaWall WIN32
        src/app/main.cpp
        src/app/theme.cpp
        src/app/uiwidgets.cpp
        src/app/enginemanager.cpp
        src/app/mainwindow.cpp
        src/app/resources.qrc
    )
    target_include_directories(LumaWall PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/app)
    target_link_libraries(LumaWall PRIVATE lumawall_core Qt6::Widgets Qt6::Concurrent Qt6::Network psapi dwmapi dwmapi uxtheme)
    target_compile_definitions(LumaWall PRIVATE LUMAWALL_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_options(LumaWall PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

enable_testing()
add_test(NAME core_tests COMMAND lumawall_tests)
