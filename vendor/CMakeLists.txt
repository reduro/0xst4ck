cmake_minimum_required(VERSION 3.20)
project(ClemtoutNatives LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(CLEMTOUT_OUT_DIR "${CMAKE_BINARY_DIR}/out" CACHE PATH "Final artifact dir")
file(MAKE_DIRECTORY "${CLEMTOUT_OUT_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CLEMTOUT_OUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CLEMTOUT_OUT_DIR}")
foreach(cfg RELEASE DEBUG RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${CLEMTOUT_OUT_DIR}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${cfg} "${CLEMTOUT_OUT_DIR}")
endforeach()

if(MSVC)
    cmake_policy(SET CMP0091 NEW)
    # Dynamic CRT (/MD). Matches the pre-built PayloadIl2cpp.obj and
    # keeps DLL size down. vcredist 2015-2022 is already on every Windows box.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    add_compile_options(/EHsc /W3 /wd4100 /wd4996 /wd4267 /wd4244 /utf-8 /Zc:__cplusplus /bigobj)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0601)
endif()

option(CLEMTOUT_BUILD_FUSED_DLL   "Build the unified ClemtoutHook.dll"                    ON)
option(CLEMTOUT_BUILD_STEAMBRIDGE "Build SteamBridge.exe"                                  ON)
option(CLEMTOUT_BUILD_LUXON       "Build luxon_server_lib into ClemtoutHook.dll"           ON)
option(CLEMTOUT_BUILD_LEGACY      "Also build pre-merge Payload.dll + OnlineFix.dll"       OFF)
option(CLEMTOUT_WITH_TESTS        "Build OnlineFix's Photon protocol tests"                OFF)

add_library(minhook STATIC
    photon/minhook/src/buffer.c
    photon/minhook/src/hook.c
    photon/minhook/src/trampoline.c
    photon/minhook/src/hde/hde64.c
    photon/minhook/src/hde/hde32.c
)
target_include_directories(minhook PUBLIC photon/minhook/include)
set_target_properties(minhook PROPERTIES FOLDER "thirdparty")

include(FetchContent)
FetchContent_Declare(
    detours
    GIT_REPOSITORY https://github.com/microsoft/Detours.git
    GIT_TAG        1dbd4ea281d73d478aa8d09a8b83fbd265f715f7
)
FetchContent_MakeAvailable(detours)
if(NOT TARGET detours)
    file(GLOB DETOURS_SRC "${detours_SOURCE_DIR}/src/*.cpp")
    list(FILTER DETOURS_SRC EXCLUDE REGEX "uimports\\.cpp$")
    add_library(detours STATIC ${DETOURS_SRC})
    target_include_directories(detours PUBLIC "${detours_SOURCE_DIR}/src")
    set_target_properties(detours PROPERTIES FOLDER "thirdparty")
endif()

if(CLEMTOUT_BUILD_LUXON)
    set(LUXON_SERVER_ENABLE_MULTIPROCESSING OFF CACHE BOOL "" FORCE)
    set(LUXON_SERVER_ENABLE_WEBSERVER       OFF CACHE BOOL "" FORCE)
    set(LUXON_SERVER_ENABLE_PLUGINS         ON  CACHE BOOL "" FORCE)
    set(LUXON_PLUGINS "${CMAKE_CURRENT_SOURCE_DIR}/photon/plugins/fusion_noop" CACHE STRING "" FORCE)
    add_subdirectory(photon/LuxonCore)
endif()

if(CLEMTOUT_BUILD_STEAMBRIDGE)
    add_executable(SteamBridge photon/SteamBridge.cpp)
    target_link_libraries(SteamBridge PRIVATE ws2_32)
    set_target_properties(SteamBridge PROPERTIES
        OUTPUT_NAME "SteamBridge"
        FOLDER "clemtout"
    )
endif()

# Loader.exe kept during transition so existing Rust flow in loader.rs keeps working.
# It will be retired once the Rust side drives extraction + injection directly.
add_executable(Loader
    photon/main.cpp
    photon/ProcessHelper.cpp
    photon/ManualMapper.cpp
)
target_link_libraries(Loader PRIVATE minhook user32)
set_target_properties(Loader PROPERTIES OUTPUT_NAME "Loader" FOLDER "clemtout")

if(CLEMTOUT_BUILD_FUSED_DLL)
    set(OFIX_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/onlinefix/src")
    set(PLOAD_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/photon")
    set(GLUE_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/natives/src")

    set(OFIX_SOURCES
        ${OFIX_DIR}/dllmain.cpp
        ${OFIX_DIR}/Hook.cpp
        ${OFIX_DIR}/EosBridge.cpp
        ${OFIX_DIR}/PlayFabBridge.cpp
        ${OFIX_DIR}/MonoBridge.cpp
        ${OFIX_DIR}/TlsIntercept.cpp
        ${OFIX_DIR}/PhotonBridge.cpp
        ${OFIX_DIR}/PhotonServer.cpp
        ${OFIX_DIR}/PhotonEmulator.cpp
        ${OFIX_DIR}/PhotonProtocol.cpp
        ${OFIX_DIR}/PhotonEnet.cpp
        ${OFIX_DIR}/SteamRelay.cpp
        ${OFIX_DIR}/SteamApi.cpp
        ${OFIX_DIR}/SteamEnv.cpp
        ${OFIX_DIR}/SteamOwnershipSpoof.cpp
        ${OFIX_DIR}/AppIdStrategy.cpp
        ${OFIX_DIR}/PayloadLog.cpp
    )

    # PayloadIl2cpp.cpp source is corrupted upstream. We link the pre-built
    # x64 .obj (static CRT) from vendor/photon/prebuilt instead. If the .obj
    # is missing, fall back to the nullptr stubs in natives/src/il2cpp_stub.cpp.
    set(PLOAD_SOURCES
        ${PLOAD_DIR}/Payload.cpp
        ${PLOAD_DIR}/PayloadFusion.cpp
        ${PLOAD_DIR}/TcpBridge.cpp
        ${PLOAD_DIR}/ManualMapper.cpp
        ${PLOAD_DIR}/SteamBridge.cpp
    )
    set(PAYLOAD_IL2CPP_OBJ "${PLOAD_DIR}/prebuilt/PayloadIl2cpp.obj")
    if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND EXISTS "${PAYLOAD_IL2CPP_OBJ}")
        set_source_files_properties("${PAYLOAD_IL2CPP_OBJ}" PROPERTIES EXTERNAL_OBJECT TRUE)
        list(APPEND PLOAD_SOURCES "${PAYLOAD_IL2CPP_OBJ}")
        message(STATUS "  Using prebuilt PayloadIl2cpp.obj")
        set(CLEMTOUT_HAS_IL2CPP_OBJ TRUE)
    else()
        message(STATUS "  PayloadIl2cpp.obj not present, falling back to nullptr stubs")
        set(CLEMTOUT_HAS_IL2CPP_OBJ FALSE)
    endif()

    # DllMain in Payload.cpp must be guarded out when fused:
    # add `#ifndef PAYLOAD_SKIP_DLLMAIN ... #endif` around its DllMain body.
    set_source_files_properties(${PLOAD_DIR}/Payload.cpp PROPERTIES
        COMPILE_DEFINITIONS "PAYLOAD_SKIP_DLLMAIN=1;PAYLOAD_FUSED_BUILD=1"
    )

    file(GLOB_RECURSE GLUE_SOURCES CONFIGURE_DEPENDS "${GLUE_DIR}/*.cpp")
    if(CLEMTOUT_HAS_IL2CPP_OBJ)
        list(REMOVE_ITEM GLUE_SOURCES "${GLUE_DIR}/il2cpp_stub.cpp")
    endif()

    add_library(ClemtoutHook SHARED
        ${OFIX_SOURCES}
        ${PLOAD_SOURCES}
        ${GLUE_SOURCES}
    )

    target_include_directories(ClemtoutHook PRIVATE
        ${OFIX_DIR}
        ${PLOAD_DIR}
        ${GLUE_DIR}
        "${CMAKE_CURRENT_SOURCE_DIR}/natives/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/photon/LuxonCore/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/photon/LuxonCore/Luxon/include"
    )

    target_compile_definitions(ClemtoutHook PRIVATE
        OPENSTEAMTOOL_LOGGING_ENABLED
        CLEMTOUT_FUSED_BUILD=1
        STEAMBRIDGE_NO_MAIN=1
    )

    target_link_libraries(ClemtoutHook PRIVATE
        detours minhook
        ws2_32 user32 psapi advapi32 winhttp
    )

    if(CLEMTOUT_BUILD_LUXON AND TARGET luxon_server_lib)
        target_link_libraries(ClemtoutHook PRIVATE luxon_server_lib)
        if(TARGET fusion_noop)
            target_link_libraries(ClemtoutHook PRIVATE fusion_noop)
            if(MSVC)
                target_link_options(ClemtoutHook PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:fusion_noop>")
            endif()
        endif()
        target_compile_definitions(ClemtoutHook PRIVATE CLEMTOUT_WITH_LUXON=1)
    endif()

    set_target_properties(ClemtoutHook PROPERTIES
        OUTPUT_NAME "ClemtoutHook"
        PREFIX ""
        FOLDER "clemtout"
    )
endif()

if(CLEMTOUT_BUILD_LEGACY)
    add_library(PayloadLegacy SHARED
        photon/Payload.cpp photon/PayloadFusion.cpp
        photon/PayloadIl2cpp.cpp photon/TcpBridge.cpp
    )
    target_link_libraries(PayloadLegacy PRIVATE minhook ws2_32 user32)
    if(TARGET luxon_server_lib)
        target_link_libraries(PayloadLegacy PRIVATE luxon_server_lib)
    endif()
    set_target_properties(PayloadLegacy PROPERTIES
        OUTPUT_NAME "Payload" PREFIX "" FOLDER "legacy"
    )

    add_library(OnlineFixLegacy SHARED ${OFIX_SOURCES})
    target_include_directories(OnlineFixLegacy PRIVATE ${OFIX_DIR})
    target_link_libraries(OnlineFixLegacy PRIVATE detours ws2_32 psapi advapi32 winhttp)
    set_target_properties(OnlineFixLegacy PROPERTIES
        OUTPUT_NAME "OnlineFix" PREFIX "" FOLDER "legacy"
    )
endif()

if(CLEMTOUT_WITH_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/onlinefix/test")
    enable_testing()
    add_executable(PhotonProtocolTest
        onlinefix/test/PhotonProtocolTest.cpp
        onlinefix/src/PhotonProtocol.cpp
        onlinefix/src/PhotonEnet.cpp
    )
    target_include_directories(PhotonProtocolTest PRIVATE ${OFIX_DIR})
    target_link_libraries(PhotonProtocolTest PRIVATE ws2_32)
    add_test(NAME PhotonProtocol COMMAND PhotonProtocolTest)
endif()

message(STATUS "--- ClemtoutNatives ---")
message(STATUS "  Fused DLL (ClemtoutHook) : ${CLEMTOUT_BUILD_FUSED_DLL}")
message(STATUS "  SteamBridge.exe          : ${CLEMTOUT_BUILD_STEAMBRIDGE}")
message(STATUS "  luxon_server.exe         : ${CLEMTOUT_BUILD_LUXON}")
message(STATUS "  Legacy parallel builds   : ${CLEMTOUT_BUILD_LEGACY}")
message(STATUS "  Output directory         : ${CLEMTOUT_OUT_DIR}")
message(STATUS "-----------------------")
