add_library(cttr_core INTERFACE)
target_include_directories(cttr_core INTERFACE "${RECOMP}")
add_library(cttr_config INTERFACE)
target_link_libraries(cttr_config INTERFACE cttr_core)
target_include_directories(cttr_config INTERFACE runtime/src host "${ROOT}")
target_compile_options(cttr_core INTERFACE -ffp-contract=off -fno-strict-aliasing)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    target_compile_options(cttr_core INTERFACE -msse4.1)
endif()
if(WIN32)
    target_link_options(cttr_core INTERFACE -static)
endif()

option(CTTR_PORTABLE "Prepare a player that compiles locally on first use" OFF)
if(CTTR_PORTABLE AND (CTTR_ISO OR NOT hardware_default OR NOT CTTR_HARDWARE))
    message(FATAL_ERROR "The portable package requires Windows or Linux x64 hardware rendering and no build-time ISO")
endif()
if(CTTR_ISO OR CTTR_PORTABLE)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    add_executable(cttr_catalog "${RECOMP}/vu_catalog.cpp" "${RECOMP}/vector_programs.cpp")
    target_link_libraries(cttr_catalog PRIVATE cttr_core)
endif()
if(CTTR_ISO)
    set(gen "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(ee "${gen}/program_table.cpp")
    foreach(i RANGE 0 257)
        list(APPEND ee "${gen}/ee_${i}.cpp")
    endforeach()
    set(elf "${gen}/disc/SLUS_211.91")
    add_custom_command(OUTPUT ${ee} "${elf}"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/generate.py" "${CTTR_ISO}" "${gen}"
        DEPENDS generate.py "${CTTR_ISO}" "${RECOMP}/translate.py" "${RECOMP}/operations.py"
            "${RECOMP}/ee_opcodes.inc" VERBATIM)
    set(vu "${gen}/vector_table.cpp")
    foreach(i RANGE 0 15)
        list(APPEND vu "${gen}/vectors_${i}.cpp")
    endforeach()
    set(catalog_args --disc-only)
    if(CTTR_RECORDINGS)
        file(GLOB images CONFIGURE_DEPENDS "${CTTR_RECORDINGS}/vu[01]/*.bin")
        set(catalog_args --recordings "${CTTR_RECORDINGS}")
    endif()
    add_custom_command(OUTPUT ${vu}
        COMMAND cttr_catalog "${gen}" "${gen}/catalog.txt" ${catalog_args}
        COMMAND Python3::Interpreter "${RECOMP}/vectors.py" "${gen}/catalog.txt" "${gen}"
        DEPENDS cttr_catalog "${elf}" ${images} "${RECOMP}/vectors.py" "${RECOMP}/vector_ops.py" VERBATIM)
    add_library(cttr_code OBJECT ${ee})
    add_library(cttr_microcode OBJECT ${vu})
    target_link_libraries(cttr_microcode PRIVATE cttr_core)
else()
    add_library(cttr_code OBJECT host/interpreted.cpp)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(patches "${CMAKE_CURRENT_BINARY_DIR}/disc_hooks.inc")
    add_custom_command(OUTPUT "${patches}"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/generate.py" --hooks "${patches}"
        DEPENDS generate.py "${RECOMP}/translate.py" VERBATIM)
    set_source_files_properties("${RECOMP}/ee_execute.cpp" PROPERTIES
        OBJECT_DEPENDS "${patches}" INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
    set(disc_sources host/start.cpp runtime/src/kernel.cpp "${RECOMP}/ee_interpreter.cpp" "${RECOMP}/ee_execute.cpp")
    set_source_files_properties(${disc_sources} PROPERTIES COMPILE_DEFINITIONS
        "$<$<NOT:$<STREQUAL:$<TARGET_PROPERTY:NAME>,cttr_offline>>:CTTR_INTERPRETED_DISC>")
endif()
target_link_libraries(cttr_code PRIVATE cttr_core)

# Only these device implementations are part of the player. Generated code
# and the offline catalog have no access to the private device headers.
set(services
    runtime/src/cop.cpp runtime/src/iso.cpp runtime/src/dmac.cpp runtime/src/hw.cpp
    runtime/src/kernel.cpp runtime/src/memory.cpp runtime/src/watch.cpp runtime/src/os.cpp runtime/src/system.cpp runtime/src/saves.cpp runtime/src/vif.cpp
    runtime/src/gs/gif.cpp runtime/src/gs/gs.cpp runtime/src/gs/queue.cpp runtime/src/gs/raster.cpp
    runtime/src/ipu/idct.cpp runtime/src/ipu/ipu.cpp
    runtime/src/iop/cdvd.cpp runtime/src/iop/cdvdfsv.cpp runtime/src/iop/cpu.cpp runtime/src/iop/hw.cpp
    runtime/src/iop/io.cpp runtime/src/iop/kernel.cpp runtime/src/iop/libs.cpp runtime/src/iop/mcfs.cpp
    runtime/src/iop/romdir.cpp runtime/src/iop/sif.cpp runtime/src/iop/sio2.cpp runtime/src/iop/spu2.cpp)
add_executable(CTTR WIN32 MACOSX_BUNDLE ${services}
    host/main.cpp host/crash.cpp host/cpu_check.cpp host/window.cpp host/keymap.cpp
    host/quickmenu.cpp host/lobby.cpp host/stretch.cpp host/switch_file.cpp host/start.cpp host/tracks.cpp
    runtime/src/vector_port.cpp)
set(prompt_art "${ROOT}/native/kenney")
set(prompt_data "${CMAKE_CURRENT_BINARY_DIR}/input_prompts.cpp")
add_custom_command(OUTPUT "${prompt_data}"
    COMMAND Python3::Interpreter "${prompt_art}/pack.py" "${prompt_data}"
    DEPENDS "${prompt_art}/pack.py" "${prompt_art}/input-prompts.pak" "${prompt_art}/flags.pak" VERBATIM)
add_library(cttr_prompts STATIC "${prompt_data}" "${ROOT}/native/prompt_textures.cpp" "${ROOT}/native/control_cards.cpp"
    "${ROOT}/native/garage.cpp")
target_link_libraries(cttr_prompts PRIVATE cttr_config)
add_library(cttr_execution OBJECT
    "${RECOMP}/boot.cpp" "${RECOMP}/program.cpp" "${RECOMP}/dispatch.cpp"
    "${RECOMP}/ee_decode.cpp" "${RECOMP}/ee_execute.cpp" "${RECOMP}/ee_interpreter.cpp"
    "${RECOMP}/vector_programs.cpp" "${RECOMP}/vector_dispatch.cpp" "${RECOMP}/vector_interpreter.cpp"
    "${RECOMP}/vector_efu.cpp" "${RECOMP}/vector_packets.cpp")
target_link_libraries(cttr_execution PRIVATE cttr_core)
target_compile_definitions(CTTR PRIVATE SDL_MAIN_HANDLED CTTR_VERSION="${PROJECT_VERSION}")
target_link_libraries(CTTR PRIVATE cttr_execution cttr_code cttr_config SDL2-static Threads::Threads)
if(CTTR_ISO)
    target_link_libraries(CTTR PRIVATE cttr_microcode)
endif()
if(CTTR_HARDWARE)
    target_compile_definitions(CTTR PRIVATE PS2_GS_PCSX2)
    ps2_link_pcsx2_gs(CTTR)
endif()
target_link_libraries(CTTR PRIVATE cttr_prompts)
if(WIN32)
    target_link_options(CTTR PRIVATE -Wl,--stack,16777216)
    target_sources(CTTR PRIVATE host/lobby_lan.cpp)
    target_link_libraries(CTTR PRIVATE winmm ole32 shell32 version comdlg32 synchronization winhttp ws2_32 bcrypt)
elseif(APPLE)
    target_sources(CTTR PRIVATE host/choose.mm)
    target_link_libraries(CTTR PRIVATE "-framework Cocoa")
    set_target_properties(CTTR PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "org.cttr.player"
                          OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
endif()
install(TARGETS CTTR BUNDLE DESTINATION . RUNTIME DESTINATION .)

if(CTTR_PORTABLE)
    # Reuse the disc-free device implementations. Only these four translation
    # units differ between the interpreter and the accelerated player. Never
    # include cttr_code, generated objects, or any previous training data.
    if(WIN32)
        target_sources(CTTR PRIVATE host/optimize.cpp)
    else()
        target_sources(CTTR PRIVATE host/optimize_linux.cpp)
    endif()
    set_property(SOURCE host/start.cpp APPEND PROPERTY COMPILE_DEFINITIONS
        "$<$<STREQUAL:$<TARGET_PROPERTY:NAME>,CTTR>:CTTR_PORTABLE>")
    add_library(cttr_offline STATIC ${disc_sources}
        "$<FILTER:$<TARGET_OBJECTS:CTTR>,EXCLUDE,/(host/(start|optimize|optimize_linux)|runtime/src/kernel)\\.cpp\\.(o|obj)$>"
        "$<FILTER:$<TARGET_OBJECTS:cttr_execution>,EXCLUDE,/(ee_interpreter|ee_execute)\\.cpp\\.(o|obj)$>")
    target_compile_definitions(cttr_offline PRIVATE SDL_MAIN_HANDLED PS2_GS_PCSX2 CTTR_VERSION="${PROJECT_VERSION}")
    target_link_libraries(cttr_offline PRIVATE cttr_config SDL2-static)
    install(TARGETS cttr_offline cttr_catalog SDL2-static cttr_prompts ps2pcsx2gs
        ARCHIVE DESTINATION optimizer/lib RUNTIME DESTINATION optimizer/lib)
endif()
