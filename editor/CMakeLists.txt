# The editor: a program on top of the engine. Nothing in engine/ or runtime/ may include or link anything from here.
# All of it but the start is a library, so that the tests can run it without a window.
file(GLOB_RECURSE sources CONFIGURE_DEPENDS Editor/*.cpp Editor/*.h)
list(REMOVE_ITEM sources ${CMAKE_CURRENT_SOURCE_DIR}/Editor/Main.cpp)
add_library(editor_core STATIC ${sources})
ApplyProjectOptions(editor_core)
target_include_directories(editor_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(WIN32)
	target_link_libraries(editor_core PRIVATE bc7enc)
endif()
target_link_libraries(editor_core PUBLIC engine editor_plugin_api PRIVATE imgui $<$<BOOL:${WIN32}>:ws2_32> $<$<BOOL:${WIN32}>:dwmapi> $<$<BOOL:${WIN32}>:shlwapi>)
AddShader(editor_core Editor/Window/Shaders/Interface.hlsl vs VertexMain)
AddShader(editor_core Editor/Window/Shaders/Interface.hlsl ps PixelMain)
AddShader(editor_core Editor/Window/Shaders/Shrink.hlsl vs CornerMain)
AddShader(editor_core Editor/Window/Shaders/Shrink.hlsl ps AverageMain)
EmbedFile(editor_core ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-Regular.ttf InterRegular)
EmbedFile(editor_core ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-Medium.ttf InterMedium)
EmbedFile(editor_core ${PROJECT_SOURCE_DIR}/engine/Fonts/Inter-SemiBold.ttf InterSemiBold)
# Shaders that are made in the editor are compiled there, with the sources, the options and the compiler of the engine's.
set(shaders ${PROJECT_SOURCE_DIR}/engine/Engine/Render/Shaders)
foreach(name Common SharedTypes Scene Surface Lighting ProbeTypes Probes Reflect Clusters Fog ShownSurface Decals DecalBox
		SeenPlace UvTurn CloudShadow PlacedShadow PlacedBox SeenClouds)
	EmbedFile(editor_core ${shaders}/${name}.hlsli ${name})
endforeach()
EmbedFile(editor_core ${shaders}/Graph.hlsli GraphParts)
EmbedFile(editor_core ${shaders}/Graph.hlsl Graph)
EmbedFile(editor_core ${shaders}/GraphDecal.hlsl GraphDecal)
EmbedFile(editor_core ${shaders}/NodePicture.hlsl NodePicture)
if(DXC_LIBRARY)
	list(JOIN SHADER_FLAGS " " flags)
	set_source_files_properties(Editor/ShaderGraph/ShaderCompiler.cpp PROPERTIES
		COMPILE_DEFINITIONS "HAS_DXC_LIBRARY;ENGINE_SHADER_FLAGS=\"${flags}\"")
	target_include_directories(editor_core SYSTEM PRIVATE ${DXC_INCLUDE_FOLDER})
endif()
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${sources})

add_executable(editor Editor/Main.cpp)
if(WIN32)
	target_sources(editor PRIVATE Editor/Editor.manifest Editor/Editor.rc)
endif()
ApplyProjectOptions(editor)
target_link_libraries(editor PRIVATE editor_core)
if(DXC_LIBRARY)
	add_custom_command(TARGET editor POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different ${DXC_LIBRARY} $<TARGET_FILE_DIR:editor> VERBATIM)
endif()

# Pictures and starters that lie beside the program, in Resources, because they are too large to be built into it. A target of
# its own, so that a changed picture is copied also when the program itself is not linked again.
add_custom_target(editor_resources
	COMMAND ${CMAKE_COMMAND} -DFROM=${CMAKE_CURRENT_SOURCE_DIR}/Resources -DTO=$<TARGET_FILE_DIR:editor>/Resources
		-P ${PROJECT_SOURCE_DIR}/cmake/CopyResources.cmake
	COMMENT "Copying the editor's resources" VERBATIM)
add_dependencies(editor editor_resources runtime) # An export copies that one.

# A new project that begins with a starter has its shaders compiled already. They fit the engine's own shader files, so
# every build makes them anew when those have changed.
add_custom_target(starter_shaders ALL)
add_dependencies(starter_shaders editor)
if(DXC_LIBRARY)
	if(ENGINE_ASAN AND NOT MSVC)
		set(withoutLeaks ${CMAKE_COMMAND} -E env ASAN_OPTIONS=detect_leaks=0) # Of the compiler, which is not ours.
	endif()
	file(GLOB starters RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS Resources/Starters/*/Scenes/Main.scene)
	foreach(scene IN LISTS starters)
		cmake_path(GET scene PARENT_PATH starter)
		cmake_path(GET starter PARENT_PATH starter)
		add_custom_command(TARGET starter_shaders POST_BUILD
			COMMAND ${withoutLeaks} $<TARGET_FILE:editor> --compile-shaders $<TARGET_FILE_DIR:editor>/${starter}
			COMMENT "Compiling the shaders of ${starter}" VERBATIM)
	endforeach()
endif()
