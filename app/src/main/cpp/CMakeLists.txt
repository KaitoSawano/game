cmake_minimum_required(VERSION 3.22.1)
project(nativefps LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Oboe is provided as an Android prefab package (see buildFeatures.prefab in app/build.gradle.kts).
find_package(oboe REQUIRED CONFIG)

add_library(nativefps SHARED
        native-lib.cpp
        GameEngine.cpp
        Renderer.cpp
        World.cpp
        Player.cpp
        Weapon.cpp
        NetworkClient.cpp
        SoundManager.cpp)

target_compile_options(nativefps PRIVATE -Wall -Wextra)

# Keep native libraries compatible with 16 KB memory page devices.
target_link_options(nativefps PRIVATE -Wl,-z,max-page-size=16384)

# BSD sockets live in libc, so no extra network library is required.
target_link_libraries(nativefps PRIVATE
        android
        log
        EGL
        GLESv3
        oboe::oboe)
