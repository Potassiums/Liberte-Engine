# Plays an exported project. It contains no editor code.
add_executable(runtime Main.cpp)
ApplyProjectOptions(runtime)
target_link_libraries(runtime PRIVATE engine)
if(WIN32)
	target_sources(runtime PRIVATE Runtime.manifest Runtime.rc)
	# A game has a window and no console. What it prints still goes to whoever starts it and listens.
	set_target_properties(runtime PROPERTIES WIN32_EXECUTABLE ON)
	target_link_options(runtime PRIVATE /ENTRY:mainCRTStartup)
endif()

# Whatever goes along with every exported game lies in one folder beside the editor, which copies all of it.
get_property(hasConfigurations GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
set(folder ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}$<$<BOOL:${hasConfigurations}>:/$<CONFIG>>/Player)
set_target_properties(runtime PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${folder})

# --- the licences that ask for it ---
set(licences "This game contains the following software, fonts and pictures.\n")
function(AddLicence name file)
	file(READ ${file} text)
	if(ARGN) # Only what this matches of it, which is a comment.
		string(REGEX MATCH "${ARGN}" text "${text}")
		string(REGEX REPLACE "(^|\n)\\* ?" "\\1" text "${text}")
	endif()
	string(STRIP "${text}" text)
	if(NOT text)
		message(FATAL_ERROR "There is no license of ${name} in ${file}")
	endif()
	string(REPEAT "=" 100 line)
	string(APPEND licences "\n${line}\n${name}\n${line}\n\n${text}\n")
	set(licences "${licences}" PARENT_SCOPE)
endfunction()
AddLicence("${PRODUCT_NAME}" ${PROJECT_SOURCE_DIR}/LICENSE)
FetchContent_GetProperties(jolt)
AddLicence("NVRHI" ${nvrhi_SOURCE_DIR}/LICENSE.txt)
AddLicence("What NVRHI contains" ${nvrhi_SOURCE_DIR}/ThirdPartyLicenses.txt)
AddLicence("Vulkan-Headers" ${vulkan_headers_SOURCE_DIR}/LICENSES/MIT.txt)
AddLicence("GLFW" ${glfw_SOURCE_DIR}/LICENSE.md)
AddLicence("glm" ${glm_SOURCE_DIR}/copying.txt)
AddLicence("EnTT" ${entt_SOURCE_DIR}/LICENSE)
AddLicence("Jolt Physics" ${jolt_SOURCE_DIR}/LICENSE)
AddLicence("stb_image" ${stb_SOURCE_DIR}/LICENSE)
AddLicence("ENet" ${enet_SOURCE_DIR}/LICENSE)
AddLicence("Lua" ${lua_SOURCE_DIR}/lua.h "\\* Copyright \\(C\\) 1994.*SOFTWARE\\.")
AddLicence("sol2" ${sol2_SOURCE_DIR}/LICENSE.txt)
AddLicence("miniaudio" ${miniaudio_SOURCE_DIR}/LICENSE)
AddLicence("Inter" ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-LICENSE.txt)
AddLicence("Twemoji" ${PROJECT_SOURCE_DIR}/engine/Fonts/Twemoji-LICENSE.txt)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/Licenses.txt "${licences}")
set(files ${CMAKE_CURRENT_BINARY_DIR}/Licenses.txt)

# --- the C++ library, which Windows does not have by itself ---
if(MSVC)
	set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP ON) # Only the list is wanted.
	set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)          # That one Windows has.
	include(InstallRequiredSystemLibraries)
	set(libraries ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS})
	list(FILTER libraries INCLUDE REGEX "/(msvcp140|msvcp140_atomic_wait|vcruntime140|vcruntime140_1)\\.dll$")
	list(LENGTH libraries count)
	if(NOT count EQUAL 4)
		message(FATAL_ERROR "Visual Studio's C++ libraries that go along with games were not found, only: ${libraries}")
	endif()
	# Those of a debug build may not be given away.
	list(APPEND files "$<$<NOT:$<CONFIG:Debug>>:${libraries}>")
endif()

# A target of its own, so that a changed file is copied also when the program itself is not linked again. Licences.txt is what
# Licenses.txt was called before. An export takes along whatever lies in the folder, so one from an older build has to go.
add_custom_target(player_files
	COMMAND ${CMAKE_COMMAND} -E make_directory ${folder}
	COMMAND ${CMAKE_COMMAND} -E rm -f ${folder}/Licences.txt
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "${files}" ${folder}
	COMMENT "Copying what goes along with exported games" COMMAND_EXPAND_LISTS VERBATIM)
add_dependencies(runtime player_files)
