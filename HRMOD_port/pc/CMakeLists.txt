# HR Redux — PC-порт (Windows, MSVC). Тот же движок, что в app/src/main/cpp; NDK заменён слоем pc/. Автор: dimobox
cmake_minimum_required(VERSION 3.20)
project(hrpc CXX C)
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
target_include_directories(DimoboxHRRedux PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/compat ${CMAKE_CURRENT_SOURCE_DIR} ${ENG} ${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/include)
target_compile_definitions(DimoboxHRRedux PRIVATE HR_PC _USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
target_compile_options(DimoboxHRRedux PRIVATE /FIpc_prelude.h /O2 /utf-8 /EHsc /bigobj /W3 /wd4244 /wd4267 /wd4305 /wd4018 /wd4996 /wd4146 /wd4838 /wd4309)
target_link_libraries(DimoboxHRRedux squirrel opengl32 winmm ole32 mfplat mfuuid wmcodecdspuuid shell32 user32 gdi32
                      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/openxr_loader.lib delayimp)
target_link_options(DimoboxHRRedux PRIVATE /DELAYLOAD:openxr_loader.dll)   # загрузчик OpenXR нужен только в VR
add_custom_command(TARGET DimoboxHRRedux POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory ${ENG}/../assets $<TARGET_FILE_DIR:DimoboxHRRedux>/assets
                   COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/openxr_loader.dll $<TARGET_FILE_DIR:DimoboxHRRedux>/)
