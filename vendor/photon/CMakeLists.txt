cmake_minimum_required(VERSION 3.16)

project(PhotonLoader CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# LuxonCore — local Photon server (builds luxon_server.exe + luxon_server_lib)
set(LUXON_SERVER_ENABLE_PLUGINS ON CACHE BOOL "" FORCE)
set(LUXON_PLUGINS "${CMAKE_CURRENT_SOURCE_DIR}/plugins/fusion_noop" CACHE STRING "" FORCE)
add_subdirectory(LuxonCore)

# MinHook — IL2CPP/Mono method hooking
add_library(minhook STATIC
    minhook/src/buffer.c
    minhook/src/hook.c
    minhook/src/trampoline.c
    minhook/src/hde/hde64.c
    minhook/src/hde/hde32.c
)
target_include_directories(minhook PUBLIC minhook/include)

# Payload.dll — in-game hooks (Photon redirect + ownership bypass)
add_library(Payload SHARED Payload.cpp PayloadFusion.cpp TcpBridge.cpp "E:/photon/Loader - Copie/build/winhttp.dir/Release/PayloadIl2cpp.obj")
target_link_libraries(Payload PRIVATE minhook luxon_server_lib ws2_32 user32)
add_custom_command(TARGET Payload POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:Payload> "${CMAKE_CURRENT_SOURCE_DIR}/Payload.dll"
)

# Loader.exe — orchestrator (launches LuxonCore + SteamBridge + game)
add_executable(Loader main.cpp ProcessHelper.cpp ManualMapper.cpp)
target_link_libraries(Loader PRIVATE minhook user32)

# SteamBridge.exe — Steam P2P tunnel (standalone, loads steam_api64.dll dynamically)
add_executable(SteamBridge SteamBridge.cpp)
target_link_libraries(SteamBridge PRIVATE ws2_32)

# Copy luxon_server.exe and config.yml next to Loader.exe after build
add_custom_command(TARGET Loader POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:luxon_server> $<TARGET_FILE_DIR:Loader>/luxon_server.exe
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/config.yml $<TARGET_FILE_DIR:Loader>/config.yml
)
