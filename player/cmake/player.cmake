add_library(cttr_config INTERFACE)
target_include_directories(cttr_config INTERFACE runtime/include runtime/src host "${ROOT}" "${RECOMP}")
target_compile_options(cttr_config INTERFACE -ffp-contract=off -fno-strict-aliasing)
target_compile_definitions(cttr_config INTERFACE CTTR_RECOMP)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    target_compile_options(cttr_config INTERFACE -msse4.1)
endif()
if(WIN32)
    target_link_options(cttr_config INTERFACE -static)
endif()

if(CTTR_ISO)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    add_executable(cttr_catalog "${RECOMP}/vu_catalog.cpp" "${RECOMP}/vector_programs.cpp")
    target_link_libraries(cttr_catalog PRIVATE cttr_config)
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
    add_library(cttr_code OBJECT ${ee} ${vu})
else()
    add_library(cttr_code OBJECT host/interpreted.cpp)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(patches "${CMAKE_CURRENT_BINARY_DIR}/disc_hooks.inc")
    add_custom_command(OUTPUT "${patches}"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/generate.py" --hooks "${patches}"
        DEPENDS generate.py "${RECOMP}/translate.py" VERBATIM)
    set_source_files_properties("${RECOMP}/ee_execute.cpp" PROPERTIES
        OBJECT_DEPENDS "${patches}" INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
    set_source_files_properties(host/start.cpp runtime/src/kernel.cpp "${RECOMP}/ee_interpreter.cpp"
        "${RECOMP}/ee_execute.cpp" PROPERTIES COMPILE_DEFINITIONS CTTR_INTERPRETED_DISC)
endif()
target_link_libraries(cttr_code PRIVATE cttr_config)

file(GLOB services CONFIGURE_DEPENDS runtime/src/*.cpp runtime/src/gs/*.cpp runtime/src/iop/*.cpp runtime/src/ipu/*.cpp)
add_executable(CTTR WIN32 MACOSX_BUNDLE ${services}
    host/main.cpp host/crash.cpp host/cpu_check.cpp host/window.cpp host/keymap.cpp
    host/quickmenu.cpp host/stretch.cpp host/switch_file.cpp host/start.cpp host/tracks.cpp
    "${RECOMP}/boot.cpp" "${RECOMP}/program.cpp" "${RECOMP}/dispatch.cpp"
    "${RECOMP}/ee_decode.cpp" "${RECOMP}/ee_execute.cpp" "${RECOMP}/ee_interpreter.cpp"
    "${RECOMP}/vector_programs.cpp" "${RECOMP}/vector_dispatch.cpp" "${RECOMP}/vector_interpreter.cpp"
    "${RECOMP}/vector_state.cpp" "${RECOMP}/vector_packets.cpp")
target_compile_definitions(CTTR PRIVATE PS2_WINDOW SDL_MAIN_HANDLED CTTR_VERSION="${PROJECT_VERSION}")
target_link_libraries(CTTR PRIVATE cttr_code cttr_config SDL2-static Threads::Threads)
if(CTTR_HARDWARE)
    target_compile_definitions(CTTR PRIVATE PS2_GS_PCSX2)
    ps2_link_pcsx2_gs(CTTR)
endif()
if(WIN32)
    target_link_options(CTTR PRIVATE -Wl,--stack,16777216)
    target_link_libraries(CTTR PRIVATE winmm ole32 shell32 version comdlg32 synchronization)
elseif(APPLE)
    enable_language(OBJCXX)
    target_sources(CTTR PRIVATE host/choose.mm)
    target_link_libraries(CTTR PRIVATE "-framework Cocoa")
    set_target_properties(CTTR PROPERTIES MACOSX_BUNDLE_GUI_IDENTIFIER "org.cttr.player")
endif()
install(TARGETS CTTR BUNDLE DESTINATION . RUNTIME DESTINATION .)
