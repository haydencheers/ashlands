cmake_minimum_required(VERSION 3.24)
project(AshFormats LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(ash_formats STATIC
    src/esm/EsmFile.cpp
    src/esm/WorldRecords.cpp
    src/esm/WorldDatabase.cpp
    src/esm/Plugins.cpp
    src/esm/Actors.cpp
    src/esm/Ground.cpp
    src/bsa/BsaArchive.cpp
    src/vfs/Sha256.cpp
    src/vfs/Install.cpp
    src/vfs/FileSystem.cpp
    src/vfs/Ownership.cpp
    src/nif/NifFile.cpp
    src/nif/NifScene.cpp
    src/nif/NifSkeleton.cpp
    src/nif/Particles.cpp
    src/nif/Show.cpp
    src/nif/Smooth.cpp
    src/nif/NifBending.cpp
    src/nif/NifAnimation.cpp
    src/image/Image.cpp
    src/image/Bc7.cpp
    src/image/Encode.cpp
    src/nif/Relief.cpp
    src/nif/Joints.cpp
    src/nif/Flesh.cpp
    src/image/Png.cpp
    src/pack/Json.cpp
    src/pack/Glb.cpp
    src/pack/Pack.cpp
    src/pack/Solid.cpp
    src/pack/LeakGate.cpp
    src/audio/Loudness.cpp
    src/audio/Wav.cpp
    src/audio/Reach.cpp
    src/dialogue/Dialogue.cpp
    src/dialogue/Session.cpp
    src/quest/Targets.cpp
    src/quest/QuestItems.cpp
    src/quest/TargetFile.cpp
    src/quest/Wording.cpp
    src/items/Items.cpp
    src/items/Craft.cpp
    src/items/Weight.cpp
    src/character/Character.cpp
    src/character/Limp.cpp
    src/combat/Combat.cpp
    src/combat/Crime.cpp
    src/script/Lexer.cpp
    src/script/Parser.cpp
    src/script/Ast.cpp
    src/script/Functions.cpp
    src/script/Compiler.cpp
    src/script/Vm.cpp
    src/script/Format.cpp
    src/script/FakeHost.cpp
    src/social/Social.cpp
    src/lua/State.cpp
    src/lua/OpenMw.cpp
    src/magic/Magic.cpp
    src/magic/Alchemy.cpp
    src/magic/Making.cpp
    src/nav/PathGrid.cpp
    src/lively/Lively.cpp
    src/scatter/Scatter.cpp
    src/map/Painter.cpp
    src/text/Book.cpp
    src/text/FontFile.cpp
    src/world/Bodies.cpp
    src/world/Moons.cpp
    src/world/LandEdges.cpp
    src/world/SeaFloor.cpp
)
target_include_directories(ash_formats PUBLIC include)
# Mods in Lua, where LuaJIT has been fetched (tools/build-luajit.sh).
set(LUAJIT ${CMAKE_CURRENT_SOURCE_DIR}/../../Ashlands/Plugins/AshImport/Source/ThirdParty/LuaJIT)
if (WIN32)
    set(LUAJIT_LIB ${LUAJIT}/Win64/lua51.lib)
elseif (APPLE)
    set(LUAJIT_LIB ${LUAJIT}/Mac/libluajit.a)
else()
    set(LUAJIT_LIB ${LUAJIT}/Linux/libluajit.a)
endif()
if (EXISTS ${LUAJIT_LIB})
    target_compile_definitions(ash_formats PRIVATE ASH_WITH_LUA=1)
    target_include_directories(ash_formats PRIVATE ${LUAJIT}/include)
    target_link_libraries(ash_formats PUBLIC ${LUAJIT_LIB} ${CMAKE_DL_LIBS})
    if (UNIX)
        target_link_libraries(ash_formats PUBLIC m)
    endif()
endif()
if (MSVC)
    # Mirror Unreal's build constraints: no exceptions required by this code.
    target_compile_options(ash_formats PRIVATE /W4 /permissive- /utf-8)
    target_compile_definitions(ash_formats PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(ash_formats PRIVATE -Wall -Wextra -fno-exceptions)
endif()

add_executable(esmdump tools/esmdump.cpp tools/esmdump_scripts.cpp tools/esmdump_inventory.cpp)
add_executable(nifsurvey tools/nifsurvey.cpp)
add_executable(dialsurvey tools/dialsurvey.cpp)
add_executable(sweep tools/sweep.cpp)
add_executable(questcheck tools/questcheck.cpp)
add_executable(mappaint tools/mappaint.cpp)
add_executable(leakgate tools/leakgate.cpp)
add_executable(refexport tools/refexport.cpp)
add_executable(packcheck tools/packcheck.cpp)
add_executable(livelycheck tools/livelycheck.cpp)
add_executable(scattercheck tools/scattercheck.cpp)
add_executable(makemods tools/makemods.cpp)
add_executable(plugincheck tools/plugincheck.cpp)
add_executable(reliefcheck tools/reliefcheck.cpp)
add_executable(bodycheck tools/bodycheck.cpp)
target_link_libraries(bodycheck PRIVATE ash_formats)
add_executable(enhancecheck tools/enhancecheck.cpp)
target_link_libraries(enhancecheck PRIVATE ash_formats)
target_link_libraries(reliefcheck PRIVATE ash_formats)
target_link_libraries(plugincheck PRIVATE ash_formats)
target_link_libraries(scattercheck PRIVATE ash_formats)
target_link_libraries(livelycheck PRIVATE ash_formats)
target_link_libraries(mappaint PRIVATE ash_formats)
target_link_libraries(leakgate PRIVATE ash_formats)
target_link_libraries(refexport PRIVATE ash_formats)
target_link_libraries(packcheck PRIVATE ash_formats)
target_link_libraries(sweep PRIVATE ash_formats)
target_link_libraries(questcheck PRIVATE ash_formats)
target_link_libraries(dialsurvey PRIVATE ash_formats)
target_link_libraries(nifsurvey PRIVATE ash_formats)
target_link_libraries(esmdump PRIVATE ash_formats)

enable_testing()
add_executable(ash_formats_tests tests/test_main.cpp tests/test_esm.cpp tests/test_plugins.cpp tests/test_bsa.cpp tests/test_nif.cpp tests/test_image.cpp tests/test_actor.cpp tests/test_anim.cpp tests/test_dialogue.cpp tests/test_session.cpp tests/test_script.cpp tests/test_script_vm.cpp tests/test_lua.cpp tests/test_openmw.cpp tests/test_items.cpp tests/test_questitems.cpp tests/test_character.cpp tests/test_combat.cpp tests/test_vfs.cpp tests/test_audio.cpp tests/test_social.cpp tests/test_magic.cpp tests/test_nav.cpp tests/test_quest.cpp tests/test_quest_file.cpp tests/test_alchemy.cpp tests/test_making.cpp tests/test_pack.cpp tests/test_packset.cpp tests/test_solid.cpp tests/test_map.cpp tests/test_smooth.cpp tests/test_particles.cpp tests/test_show.cpp tests/test_lively.cpp tests/test_scatter.cpp tests/test_text.cpp tests/test_world.cpp tests/test_limp.cpp)
target_link_libraries(ash_formats_tests PRIVATE ash_formats)
add_test(NAME ash_formats_tests COMMAND ash_formats_tests)
