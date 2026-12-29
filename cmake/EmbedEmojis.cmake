# EmbedEmojis(target archive): makes "Embedded/Emojis.h", which has all pictures of Twemoji and the characters that each of them
# stands for. A game with them inside needs no file beside it, and cannot lack one.
function(EmbedEmojis target archive)
	set(header ${CMAKE_CURRENT_BINARY_DIR}/Embedded/Embedded/Emojis.h)
	add_custom_command(OUTPUT ${header}
		COMMAND ${CMAKE_COMMAND} -DARCHIVE=${archive} -DFOLDER=${CMAKE_BINARY_DIR}/Twemoji -DHEADER=${header}
			-P ${CMAKE_CURRENT_FUNCTION_LIST_FILE}
		DEPENDS ${archive} ${CMAKE_CURRENT_FUNCTION_LIST_FILE} COMMENT "Packing the emojis" VERBATIM)
	target_sources(${target} PRIVATE ${header})
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/Embedded)
endfunction()

if(NOT CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
	return()
endif()

# Two configurations of a build folder may be built at the same time, and both need the one header: the second one waits and
# finds it. It is complete if it is there, because it gets its name last.
file(LOCK ${FOLDER}.lock GUARD PROCESS)
if(EXISTS ${HEADER} AND ${HEADER} IS_NEWER_THAN ${ARCHIVE} AND ${HEADER} IS_NEWER_THAN ${CMAKE_CURRENT_LIST_FILE})
	return()
endif()

file(REMOVE_RECURSE ${FOLDER})
file(ARCHIVE_EXTRACT INPUT ${ARCHIVE} DESTINATION ${FOLDER} PATTERNS "*/assets/72x72/*.png")
file(GLOB files ${FOLDER}/*/assets/72x72/*.png)
if(NOT files)
	message(FATAL_ERROR "There are no pictures in ${ARCHIVE}")
endif()

# The pictures lie one behind the other as numbers of eight bytes, which a compiler reads much faster than single ones. Behind
# the end of a PNG there may be anything, so each is filled up with zeros.
set(names)
set(entries)
set(count 0) # Of those numbers.
set(numbers)
file(WRITE ${HEADER}.tmp "#pragma once\n#include <cstdint>\n\nnamespace Embedded\n{\n\ninline constexpr uint64_t s_EmojiPictures[] = {\n")
string(REPEAT "([0-9a-f][0-9a-f])" 8 eight)
foreach(file IN LISTS files)
	get_filename_component(name ${file} NAME_WE)
	if(name STREQUAL "e50a") # The logo of Twitter, at a place where other fonts have pictures of their own.
		continue()
	endif()
	if(NOT name MATCHES "^[0-9a-f]+(-[0-9a-f]+)*$")
		message(FATAL_ERROR "${name}.png is not named after characters")
	endif()
	string(REPLACE "-fe0f" "" name ${name}) # It says that a picture is meant, and is not there in every text.
	list(APPEND names ${name})
	string(REPLACE "-" "\\x" characters ${name})
	string(APPEND entries "\t{U\"\\x${characters}\", ${count}},\n")

	file(READ ${file} bytes HEX)
	string(LENGTH ${bytes} length)
	math(EXPR missing "(16 - ${length} % 16) % 16")
	string(REPEAT "0" ${missing} zeros)
	math(EXPR count "${count} + (${length} + ${missing}) / 16")
	string(REGEX REPLACE "${eight}" "0x\\8\\7\\6\\5\\4\\3\\2\\1," bytes "${bytes}${zeros}")
	string(APPEND numbers "${bytes}\n")
	string(LENGTH "${numbers}" length)
	if(length GREATER 500000)
		file(APPEND ${HEADER}.tmp "${numbers}")
		set(numbers)
	endif()
endforeach()
list(LENGTH names all)
list(REMOVE_DUPLICATES names)
list(LENGTH names different)
if(NOT all EQUAL different)
	message(FATAL_ERROR "Two pictures in ${ARCHIVE} stand for the same characters")
endif()
file(APPEND ${HEADER}.tmp "${numbers}};\n
struct EmojiEntry
{
	const char32_t* Characters; // Without U+FE0F.
	uint32_t First;             // Of its picture, a PNG.
};
// The last one is only the end of the one before.
inline constexpr EmojiEntry s_Emojis[] = {\n${entries}\t{U\"\", ${count}},\n};\n\n}\n")
file(REMOVE_RECURSE ${FOLDER})
file(RENAME ${HEADER}.tmp ${HEADER})
