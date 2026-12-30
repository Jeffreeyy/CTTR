install(FILES PLAY.txt DESTINATION .)
if(WIN32)
    # Use the project relay on fresh checkouts. A local deployment takes precedence.
    set(lobby_endpoint "${ROOT}/lobby/lobby.txt")
    if(EXISTS "${ROOT}/local/lobby.txt")
        set(lobby_endpoint "${ROOT}/local/lobby.txt")
    endif()
    configure_file("${lobby_endpoint}" "${CMAKE_CURRENT_BINARY_DIR}/lobby.txt" COPYONLY)
    install(FILES "${lobby_endpoint}" DESTINATION .)
endif()
install(FILES "${ROOT}/native/kenney/License.txt" DESTINATION licenses/Kenney)
install(FILES "${ROOT}/LICENSE" LICENSE-MIT.txt NOTICE.txt ORIGINS.md DESTINATION licenses)
install(FILES runtime/src/ipu/NOTICE DESTINATION licenses/runtime/src/ipu)
install(FILES "${sdl2_SOURCE_DIR}/LICENSE.txt" DESTINATION licenses/SDL2)
if(CTTR_HARDWARE)
    install(DIRECTORY pcsx2-gs/ DESTINATION licenses/pcsx2-gs FILES_MATCHING
        PATTERN "bin" EXCLUDE PATTERN "common" EXCLUDE PATTERN "pcsx2" EXCLUDE
        PATTERN "LICENSE*" PATTERN "NOTICE*" PATTERN "COPYING*" PATTERN "VERSION.txt"
        PATTERN "CHANGES.txt" PATTERN "xxhash.h" PATTERN "vk_mem_alloc.h" PATTERN "IconsFontAwesome.h")
    if(PS2_GS_PCSX2_VULKAN)
        set(CTTR_SHADERC_ARCHIVE "" CACHE FILEPATH "Optional offline Silk.NET.Shaderc.Native 2.23.0 package")
        set(compiler_url "https://api.nuget.org/v3-flatcontainer/silk.net.shaderc.native/2.23.0/silk.net.shaderc.native.2.23.0.nupkg")
        if(CTTR_SHADERC_ARCHIVE)
            set(compiler_url "${CTTR_SHADERC_ARCHIVE}")
        endif()
        FetchContent_Declare(cttr_shaderc URL "${compiler_url}" DOWNLOAD_NAME shaderc.zip
            URL_HASH SHA256=50f67d5ebaefe97bd55f9b0eed4044f57c925675d55100d35a51718ccab948be)
        FetchContent_MakeAvailable(cttr_shaderc)
        set(shaderc "${cttr_shaderc_SOURCE_DIR}/runtimes")
        if(WIN32)
            configure_file("${shaderc}/win-x64/native/shaderc_shared.dll"
                "${CMAKE_CURRENT_BINARY_DIR}/shaderc_shared.dll" COPYONLY)
            install(FILES "${shaderc}/win-x64/native/shaderc_shared.dll" DESTINATION .)
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            set_target_properties(CTTR PROPERTIES INSTALL_RPATH "$ORIGIN/lib"
                BUILD_RPATH "${shaderc}/linux-x64/native")
            install(FILES "${shaderc}/linux-x64/native/libshaderc_shared.so" DESTINATION lib RENAME libshaderc_shared.so.1)
        endif()
        install(FILES pcsx2-gs/shaderc/LICENSE "${cttr_shaderc_SOURCE_DIR}/Silk.NET.Shaderc.Native.nuspec"
            DESTINATION licenses/shaderc-runtime)
    endif()
else()
    install(FILES pcsx2-gs/3rdparty/include/xxhash.h DESTINATION licenses/xxhash)
endif()
