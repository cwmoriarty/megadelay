# Build-time timestamp generator for MegaDelay MD-1 (UTC, reproducible with SOURCE_DATE_EPOCH).
# Writes MegaDelayBuildStamp.h only when the formatted timestamp changes.
if(NOT DEFINED STAMP_HEADER)
    message(FATAL_ERROR "STAMP_HEADER must be defined")
endif()

string(TIMESTAMP NOW_STAMP "%Y-%m-%d" UTC)
set(STAMP_CONTENT "#pragma once\n#ifndef MEGADELAY_BUILD_TIME\n#define MEGADELAY_BUILD_TIME \"${NOW_STAMP}\"\n#endif\n")

get_filename_component(STAMP_DIR "${STAMP_HEADER}" DIRECTORY)
file(MAKE_DIRECTORY "${STAMP_DIR}")

if(EXISTS "${STAMP_HEADER}")
    file(READ "${STAMP_HEADER}" EXISTING_CONTENT)
    if("${EXISTING_CONTENT}" STREQUAL "${STAMP_CONTENT}")
        return()
    endif()
endif()

file(WRITE "${STAMP_HEADER}" "${STAMP_CONTENT}")
