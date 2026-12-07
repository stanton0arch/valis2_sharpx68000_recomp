# Makes the folder ready to play (the valis2_package target runs it with cmake -P): the game,
# SDL3.dll, the disk images, the fonts, the languages, the start menu's picture (V2_ARTWORK_FILE,
# when given), the licences, a README and RecompLauncher's manifest (V2_LAUNCHER_FILE). The
# release archive (release.cmake) is this folder without the disk images.
#
# What the player made there (save/, the log) is kept from one making to the next.

foreach(var V2_PACKAGE_DIR V2_EXE V2_ROM_DIR V2_FONT_DIR V2_LANG_DIR V2_SDL3_DIR V2_YMFM_DIR
        V2_README V2_LAUNCHER_FILE V2_VERSION)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "package.cmake: ${var} is not given")
    endif()
endforeach()

file(GLOB disks "${V2_ROM_DIR}/*.dim" "${V2_ROM_DIR}/*.DIM" "${V2_ROM_DIR}/*.xdf"
     "${V2_ROM_DIR}/*.XDF")
if(NOT disks)
    message(FATAL_ERROR "No disk images in ${V2_ROM_DIR}: the game needs them, and the build "
                        "translates the game's code from them (see README.md)")
endif()
if(NOT EXISTS "${V2_EXE}")
    message(FATAL_ERROR "${V2_EXE} is not built")
endif()
if(NOT EXISTS "${V2_LANG_DIR}/ja/language.txt")
    message(FATAL_ERROR "No languages in ${V2_LANG_DIR} (written by the build with the disk "
                        "images)")
endif()
if(NOT EXISTS "${V2_LANG_DIR}/en/language.txt")
    message(WARNING "No English in ${V2_LANG_DIR}: the build writes it from the translation "
                    "patch (V2_TRANSLATION_PATCH); the game will be in Japanese")
endif()

# What a previous making put there goes; the player's files stay.
foreach(old rom fonts lang artwork licenses)
    file(REMOVE_RECURSE "${V2_PACKAGE_DIR}/${old}")
endforeach()
file(REMOVE "${V2_PACKAGE_DIR}/valis2.exe" "${V2_PACKAGE_DIR}/SDL3.dll"
     "${V2_PACKAGE_DIR}/README.txt" "${V2_PACKAGE_DIR}/recomplauncher.json")
file(MAKE_DIRECTORY "${V2_PACKAGE_DIR}")

# The game and the library beside it.
get_filename_component(bin_dir "${V2_EXE}" DIRECTORY)
file(COPY "${V2_EXE}" DESTINATION "${V2_PACKAGE_DIR}")
if(EXISTS "${bin_dir}/SDL3.dll")
    file(COPY "${bin_dir}/SDL3.dll" DESTINATION "${V2_PACKAGE_DIR}")
elseif(WIN32 OR CMAKE_HOST_WIN32)
    message(FATAL_ERROR "SDL3.dll is not next to ${V2_EXE}")
endif()

# The disk images (a character ROM dump with them, if there is one).
file(COPY ${disks} DESTINATION "${V2_PACKAGE_DIR}/rom")
if(EXISTS "${V2_ROM_DIR}/CGROM.DAT")
    file(COPY "${V2_ROM_DIR}/CGROM.DAT" DESTINATION "${V2_PACKAGE_DIR}/rom")
endif()

# The fonts the character ROM image is built from: the three Shinonome fonts the game uses
# when they are there, else every BDF font of the directory.
set(fonts "")
foreach(name shnmk16.bdf shnm8x16r.bdf shnm8x16a.bdf)
    if(EXISTS "${V2_FONT_DIR}/${name}")
        list(APPEND fonts "${V2_FONT_DIR}/${name}")
    endif()
endforeach()
list(LENGTH fonts font_count)
if(font_count LESS 2)
    file(GLOB fonts "${V2_FONT_DIR}/*.bdf")
endif()
if(NOT fonts)
    message(FATAL_ERROR "No BDF fonts in ${V2_FONT_DIR}: the game's texts need them "
                        "(see third_party/README.md)")
endif()
file(COPY ${fonts} DESTINATION "${V2_PACKAGE_DIR}/fonts")

# The languages.
file(COPY "${V2_LANG_DIR}/" DESTINATION "${V2_PACKAGE_DIR}/lang")

# The start menu's picture (without it, the menu shows the game's name).
set(artwork_copied FALSE)
if(DEFINED V2_ARTWORK_FILE AND NOT "${V2_ARTWORK_FILE}" STREQUAL "")
    if(EXISTS "${V2_ARTWORK_FILE}")
        file(MAKE_DIRECTORY "${V2_PACKAGE_DIR}/artwork")
        file(COPY_FILE "${V2_ARTWORK_FILE}" "${V2_PACKAGE_DIR}/artwork/title.png")
        set(artwork_copied TRUE)
    else()
        message(WARNING "${V2_ARTWORK_FILE} is not there: the start menu will show the game's name")
    endif()
endif()

# The licences and credits of what the folder holds.
set(licenses "${V2_PACKAGE_DIR}/licenses")
file(MAKE_DIRECTORY "${licenses}")
set(list_text "The components of this folder and their licences:\n\n")
if(EXISTS "${V2_SDL3_DIR}/LICENSE.txt")
    file(COPY_FILE "${V2_SDL3_DIR}/LICENSE.txt" "${licenses}/SDL3-LICENSE.txt")
    string(APPEND list_text "- SDL3.dll: SDL 3 (zlib licence), SDL3-LICENSE.txt\n")
endif()
if(EXISTS "${V2_YMFM_DIR}/LICENSE")
    file(COPY_FILE "${V2_YMFM_DIR}/LICENSE" "${licenses}/ymfm-LICENSE.txt")
    string(APPEND list_text
           "- the YM2151 synthesis in valis2.exe: ymfm by Aaron Giles (BSD 3-clause licence), "
           "ymfm-LICENSE.txt\n")
endif()
string(APPEND list_text "- fonts/: Shinonome bitmap fonts (public domain)\n")
if(DEFINED V2_TRANSLATION_PATCH AND EXISTS "${V2_TRANSLATION_PATCH}")
    get_filename_component(patch_dir "${V2_TRANSLATION_PATCH}" DIRECTORY)
    if(EXISTS "${patch_dir}/README.txt")
        file(COPY_FILE "${patch_dir}/README.txt" "${licenses}/english-translation-README.txt")
        string(APPEND list_text
               "- lang/en/: the English translation patch by M.I.J.E.T. (2009), its "
               "README: english-translation-README.txt\n")
    endif()
endif()
string(APPEND list_text
       "- the code of valis2.exe translated from the game's programs, lang/ja/ and the disk "
       "images of rom/: the game Mugen Senshi Valis II (Telenet, 1989), belonging to its "
       "rights holders\n")
if(artwork_copied)
    string(APPEND list_text
           "- artwork/title.png: artwork of the game Mugen Senshi Valis II, belonging to its "
           "rights holders\n")
endif()
file(WRITE "${licenses}/README.txt" "${list_text}")

configure_file("${V2_README}" "${V2_PACKAGE_DIR}/README.txt" @ONLY NEWLINE_STYLE CRLF)

# How RecompLauncher sets the game up, beside the program as the launcher looks for it.
if(NOT EXISTS "${V2_LAUNCHER_FILE}")
    message(FATAL_ERROR "${V2_LAUNCHER_FILE} is missing")
endif()
file(COPY_FILE "${V2_LAUNCHER_FILE}" "${V2_PACKAGE_DIR}/recomplauncher.json")
message(STATUS "Folder ready to play: ${V2_PACKAGE_DIR}")
