# Games that find and reach each other through Steam: docs/NETWORKING.md. What lies above Valve's functions is always built,
# and tested against a stand-in for them. The plugin itself needs their SDK, which is not in this repository and must not be.
set(STEAMWORKS_SDK "" CACHE PATH "Valve's Steamworks SDK, unpacked: the folder with public and redistributable_bin. Empty: \
no Steam")

add_library(steam_client STATIC SteamClient.cpp SteamClient.h SteamLobbies.cpp SteamLobbies.h SteamPort.h)
ApplyProjectOptions(steam_client)
set_target_properties(steam_client PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(steam_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(steam_client PUBLIC engine_base)

if(NOT STEAMWORKS_SDK)
	return()
endif()
if(NOT EXISTS ${STEAMWORKS_SDK}/public/steam/steam_api.h)
	message(FATAL_ERROR "STEAMWORKS_SDK is ${STEAMWORKS_SDK}, and there is no public/steam/steam_api.h in it.")
endif()
set(binaries ${STEAMWORKS_SDK}/redistributable_bin)
add_library(steamworks SHARED IMPORTED)
set_target_properties(steamworks PROPERTIES INTERFACE_INCLUDE_DIRECTORIES ${STEAMWORKS_SDK}/public)
if(WIN32)
	set_target_properties(steamworks PROPERTIES IMPORTED_LOCATION ${binaries}/win64/steam_api64.dll
		IMPORTED_IMPLIB ${binaries}/win64/steam_api64.lib)
elseif(APPLE)
	set_target_properties(steamworks PROPERTIES IMPORTED_LOCATION ${binaries}/osx/libsteam_api.dylib)
else()
	set_target_properties(steamworks PROPERTIES IMPORTED_LOCATION ${binaries}/linux64/libsteam_api.so)
endif()

add_library(steam_sdk STATIC SteamSdk.cpp SteamSdk.h)
ApplyProjectOptions(steam_sdk)
set_target_properties(steam_sdk PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(steam_sdk PUBLIC steam_client PRIVATE steamworks)

# Their library lies beside whatever needs it.
function(AddSteamLibrary target)
	add_custom_command(TARGET ${target} POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:steamworks> $<TARGET_FILE_DIR:${target}> VERBATIM)
endfunction()

# An exported game needs their library too, and it has another name on each system.
get_target_property(steamLibrary steamworks IMPORTED_LOCATION)
get_filename_component(steamLibrary ${steamLibrary} NAME)
configure_file(Plugin.json.in Plugin.json @ONLY)

# Beside the editor, which finds it there.
AddEnginePlugin(Steam FOLDER $<TARGET_FILE_DIR:editor>/Plugins/Steam MANIFEST
	${CMAKE_CURRENT_BINARY_DIR}/Plugin.json RUNTIME Plugin.cpp)
target_link_libraries(SteamRuntime PRIVATE steam_sdk)
AddSteamLibrary(SteamRuntime)

add_executable(SteamTalk Talk.cpp)
target_link_libraries(SteamTalk PRIVATE engine steam_sdk)
# By itself in a folder, because it is copied to another computer.
set_target_properties(SteamTalk PROPERTIES RUNTIME_OUTPUT_DIRECTORY
	${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/SteamTalk)
ApplyProjectOptions(SteamTalk)
AddSteamLibrary(SteamTalk)
