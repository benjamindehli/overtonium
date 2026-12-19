# Warns when a plugin just built into the user plugin folder also has a copy in
# the system plugin folder, where the installers put it. A host sees both and
# may load either, so an old copy left there can stand in for the new build.
#
# The build cannot write to the system folder without admin rights, so this
# only says what it found and how to remove it.
#
# Run as a script after the build:
#
#   cmake -DBUILT=<built bundle> -DSYSTEM_DIR=<system plugin folder> -P WarnSystemCopy.cmake

if(NOT BUILT OR NOT SYSTEM_DIR)
    message(FATAL_ERROR "WarnSystemCopy.cmake needs BUILT and SYSTEM_DIR")
endif()

get_filename_component(bundle "${BUILT}" NAME)
set(copy "${SYSTEM_DIR}/${bundle}")

if(NOT EXISTS "${copy}")
    return()
endif()

# The bundle's version, from its Info.plist. JUCE writes it as XML, which a
# regular expression reads. plutil also reads a binary plist, for a bundle some
# other tool rewrote.
function(bundle_version path out)
    set(plist "${path}/Contents/Info.plist")
    set(version "")

    if(EXISTS "${plist}")
        file(READ "${plist}" text)
        if(text MATCHES "<key>CFBundleShortVersionString</key>[ \t\r\n]*<string>([^<]*)</string>")
            set(version "${CMAKE_MATCH_1}")
        else()
            find_program(PLUTIL plutil)
            if(PLUTIL)
                execute_process(
                    COMMAND "${PLUTIL}" -extract CFBundleShortVersionString raw "${plist}"
                    OUTPUT_VARIABLE version
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET)
            endif()
        endif()
    endif()

    if(version STREQUAL "")
        set(version "unknown")
    endif()

    set(${out} "${version}" PARENT_SCOPE)
endfunction()

bundle_version("${BUILT}" built_version)
bundle_version("${copy}" system_version)

# An Audio Unit is only seen as gone once macOS rereads its list of them.
set(reread "")
if(bundle MATCHES "\\.component$")
    set(reread "  killall -9 AudioComponentRegistrar\n")
endif()

message(WARNING
    "${bundle} is also in ${SYSTEM_DIR}, version ${system_version}, "
    "most likely from an installer. This build, version ${built_version}, "
    "is in the user plugin folder. A host sees both and may load either. "
    "To keep only this build, run:\n"
    "  sudo rm -rf \"${copy}\"\n"
    "${reread}")
