# HR Redux — PC-порт (Windows, MSVC). Тот же движок, что в app/src/main/cpp; NDK заменён слоем pc/. Автор: dimobox
cmake_minimum_required(VERSION 3.20)
project(hrpc CXX C)

set(HR_OPENXR_SDK "" CACHE PATH "Extracted OpenXR.Loader 1.1.65 SDK package")
if(NOT HR_OPENXR_SDK)
    set(HR_OPENXR_SDK "${CMAKE_CURRENT_BINARY_DIR}/OpenXR")
    if(NOT EXISTS "${HR_OPENXR_SDK}/include/openxr/openxr.h")
        set(OPENXR_ARCHIVE "${CMAKE_CURRENT_BINARY_DIR}/OpenXR.Loader.1.1.65.nupkg")
        file(DOWNLOAD
            "https://github.com/KhronosGroup/OpenXR-SDK/releases/download/release-1.1.65/OpenXR.Loader.1.1.65.nupkg"
            "${OPENXR_ARCHIVE}"
            EXPECTED_HASH SHA256=05638c526f07ba3a5f1084bbc3308d654d5167f844ffa1e35515325cb72e0c34
            TLS_VERIFY ON)
        file(ARCHIVE_EXTRACT INPUT "${OPENXR_ARCHIVE}" DESTINATION "${HR_OPENXR_SDK}")
    endif()
endif()
set(OPENXR_LIBRARY "${HR_OPENXR_SDK}/native/x64/release/lib/openxr_loader.lib")
set(OPENXR_DLL "${HR_OPENXR_SDK}/native/x64/release/bin/openxr_loader.dll")
if(NOT EXISTS "${OPENXR_LIBRARY}" OR NOT EXISTS "${OPENXR_DLL}")
    message(FATAL_ERROR "The OpenXR.Loader 1.1.65 x64 SDK package is incomplete")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(ENG ${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/cpp)
file(GLOB SQ_SRC ${ENG}/third_party/squirrel/*.cpp)
add_library(squirrel STATIC ${SQ_SRC})
target_compile_definitions(squirrel PUBLIC _SQ64 _CRT_SECURE_NO_WARNINGS)
target_compile_options(squirrel PRIVATE /O2 /w /utf-8)
target_include_directories(squirrel PUBLIC ${ENG}/third_party/squirrel)

set(SRC main.cpp game_vr.cpp archive.cpp dds.cpp level.cpp collision.cpp script.cpp hkt.cpp anim.cpp skinned.cpp game.cpp hud.cpp audio.cpp
        mp2.cpp font.cpp menu.cpp ragdoll.cpp loading.cpp world.cpp screens.cpp combatmusic.cpp)
list(TRANSFORM SRC PREPEND ${ENG}/)
add_executable(DimoboxHRRedux WIN32 ${SRC} platform_win.cpp video_pc.cpp music_pc.cpp vr_win.cpp)
target_include_directories(DimoboxHRRedux PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/compat ${CMAKE_CURRENT_SOURCE_DIR} ${ENG} "${HR_OPENXR_SDK}/include")
target_compile_definitions(DimoboxHRRedux PRIVATE HR_PC _USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
target_compile_options(DimoboxHRRedux PRIVATE /FIpc_prelude.h /O2 /utf-8 /EHsc /bigobj /W3 /wd4244 /wd4267 /wd4305 /wd4018 /wd4996 /wd4146 /wd4838 /wd4309)
target_link_libraries(DimoboxHRRedux squirrel opengl32 winmm ole32 mfplat mfuuid wmcodecdspuuid shell32 user32 gdi32
                      "${OPENXR_LIBRARY}" delayimp)
target_link_options(DimoboxHRRedux PRIVATE /DELAYLOAD:openxr_loader.dll)   # загрузчик OpenXR нужен только в VR
add_custom_command(TARGET DimoboxHRRedux POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory ${ENG}/../assets $<TARGET_FILE_DIR:DimoboxHRRedux>/assets
                   COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OPENXR_DLL}" $<TARGET_FILE_DIR:DimoboxHRRedux>/)
