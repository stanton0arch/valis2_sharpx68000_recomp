# Makes the release archive (the valis2_release target runs it with cmake -P): the folder ready
# to play without the disk images, and without what the player made there (save/, the log). Only
# the entries listed below are taken, so that nothing personal goes in; the rom folder is left
# empty but for a note that says what to put in it.

foreach(var V2_PACKAGE_DIR V2_STAGE_DIR V2_ZIP)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "release.cmake: ${var} is not given")
    endif()
endforeach()
if(NOT EXISTS "${V2_PACKAGE_DIR}/valis2.exe")
    message(FATAL_ERROR "${V2_PACKAGE_DIR} is not made (target valis2_package)")
endif()

set(stage "${V2_STAGE_DIR}/Valis2")
file(REMOVE_RECURSE "${V2_STAGE_DIR}")
file(MAKE_DIRECTORY "${stage}/rom")

foreach(entry valis2.exe SDL3.dll README.txt recomplauncher.json fonts lang artwork licenses)
    if(EXISTS "${V2_PACKAGE_DIR}/${entry}")
        file(COPY "${V2_PACKAGE_DIR}/${entry}" DESTINATION "${stage}")
    elseif(entry MATCHES "^(valis2.exe|README.txt|recomplauncher.json|fonts|lang|licenses)$")
        message(FATAL_ERROR "${V2_PACKAGE_DIR}/${entry} is missing")
    endif()
endforeach()

file(CONFIGURE OUTPUT "${stage}/rom/README.txt"
     CONTENT "Put the five disk images of the game here (DIM files): their names and\nchecksums are in ../README.txt.\n"
     NEWLINE_STYLE CRLF)

# Never a disk image, whatever its name or its place.
file(GLOB_RECURSE images "${stage}/*.dim" "${stage}/*.DIM" "${stage}/*.xdf" "${stage}/*.XDF"
     "${stage}/*.hdm" "${stage}/*.d88" "${stage}/CGROM.DAT")
if(images)
    message(FATAL_ERROR "Disk images in the release: ${images}")
endif()

file(REMOVE "${V2_ZIP}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${V2_ZIP}" --format=zip -- Valis2
                WORKING_DIRECTORY "${V2_STAGE_DIR}"
                RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The archive ${V2_ZIP} could not be made")
endif()
file(REMOVE_RECURSE "${V2_STAGE_DIR}")
message(STATUS "Release archive: ${V2_ZIP}")
