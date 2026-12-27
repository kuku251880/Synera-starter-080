cmake_minimum_required(VERSION 3.16)
project(Synera_Starter VERSION 1.0)

# CXX configuration
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# QT configuration
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# QT6 dependency
find_package(Qt6 COMPONENTS Core Widgets Gui REQUIRED)

# The application and the tests use the same implementation.
add_library(SyneraCore STATIC
    src/core/board.cpp
    src/core/game.cpp
    src/core/game_combat.cpp
    src/core/game_economy.cpp
    src/core/game_persistence.cpp
    src/core/game_rules.cpp
    src/core/gameconstants.h
    src/core/savegame.cpp
    src/entity/equipment.cpp
    src/entity/player.cpp
    src/entity/skill.cpp
    src/entity/unit.cpp
    src/gui/battleoverlay.cpp
    src/gui/game_panel.cpp
    src/gui/game_scene.cpp
    src/gui/gamewindow.cpp
    src/gui/griditem.cpp
    src/gui/unititem.cpp
)
target_include_directories(SyneraCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(SyneraCore PUBLIC Qt6::Core Qt6::Widgets Qt6::Gui)

add_executable(Synera_Starter src/main.cpp README.md)
target_link_libraries(Synera_Starter PRIVATE SyneraCore)

option(BUILD_TESTING "Build the Qt regression suite" OFF)
include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(SyneraTests tests/game_test.cpp)
    target_link_libraries(SyneraTests PRIVATE SyneraCore Qt6::Test)
    add_test(NAME SyneraTests COMMAND SyneraTests -platform offscreen)
    set_tests_properties(SyneraTests PROPERTIES TIMEOUT 120)
endif()

if(WIN32)
    set_target_properties(Synera_Starter PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(UNIX)
    target_link_libraries(Synera_Starter PRIVATE pthread)
endif()

if(APPLE)
    set_target_properties(Synera_Starter PROPERTIES MACOSX_BUNDLE TRUE)
endif()
