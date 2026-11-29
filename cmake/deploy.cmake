# Copies a freshly built DLL into VIctory's mods folder, also while the game runs.
# Usage: cmake -DSRC=<built file> -DDST=<installed file> -P deploy.cmake
#
# A DLL the game has loaded cannot be overwritten, but it can be renamed: the installed one is
# moved aside to <name>.dll.old (VIctory and the SDK host only load *.dll), then the new one is
# copied in. Press F9 in game to hot reload a mod; a new host takes effect at the next start.
cmake_minimum_required(VERSION 3.24)

if(NOT SRC OR NOT DST)
    message(FATAL_ERROR "deploy.cmake needs -DSRC=... and -DDST=...")
endif()

get_filename_component(directory "${DST}" DIRECTORY)
file(MAKE_DIRECTORY "${directory}")

if(EXISTS "${DST}")
    file(SHA256 "${SRC}" new_hash)
    file(SHA256 "${DST}" old_hash)
    if(new_hash STREQUAL old_hash)
        return()
    endif()
    # A previous .old may still be loaded by a running game: then keep it and pick a fresh name.
    # Quiet: a failure here is expected while the game holds the old DLL, and MSBuild fails the
    # build on any output line that says "error".
    execute_process(COMMAND "${CMAKE_COMMAND}" -E rm -f "${DST}.old" RESULT_VARIABLE ignored OUTPUT_QUIET ERROR_QUIET)
    file(GLOB stale "${DST}.*.old")
    foreach(old IN LISTS stale)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E rm -f "${old}" RESULT_VARIABLE ignored OUTPUT_QUIET ERROR_QUIET)
    endforeach()
    file(RENAME "${DST}" "${DST}.old" RESULT moved NO_REPLACE)
    if(NOT moved EQUAL 0)
        string(TIMESTAMP stamp "%Y%m%d-%H%M%S")
        file(RENAME "${DST}" "${DST}.${stamp}.old" RESULT moved NO_REPLACE)
        if(NOT moved EQUAL 0)
            message(FATAL_ERROR "Could not move the installed ${DST} aside: ${moved}")
        endif()
    endif()
endif()

file(COPY_FILE "${SRC}" "${DST}")
message(STATUS "Deployed ${DST}")
