# Refresh even when Git advances without touching renderer.cpp.
execute_process(COMMAND git rev-parse --verify HEAD WORKING_DIRECTORY "${ROOT}"
    OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    set(revision "unversioned")
else()
    # Track edits to inputs that can change the binary or its runtime resources.
    execute_process(COMMAND git status --porcelain --untracked-files=normal --
        CMakeLists.txt CMakePresets.json cmake src assets third_party
        WORKING_DIRECTORY "${ROOT}" OUTPUT_VARIABLE changes OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE status)
    if(NOT status EQUAL 0 OR NOT changes STREQUAL "")
        string(APPEND revision "-dirty")
    endif()
endif()
get_filename_component(generated_dir "${OUTPUT}" DIRECTORY)
set(candidate_marker "${generated_dir}/../candidate-configured.txt")
if(EXISTS "${candidate_marker}")
    file(STRINGS "${candidate_marker}" expected LIMIT_COUNT 1)
    if(NOT revision STREQUAL expected)
        file(REMOVE "${candidate_marker}")
        message(FATAL_ERROR "Candidate compile requested ${expected}, source is ${revision}")
    endif()
endif()
file(CONFIGURE OUTPUT "${OUTPUT}" CONTENT "#pragma once\n#define RENDERLAB_SOURCE_REVISION \"@revision@\"\n" @ONLY)
