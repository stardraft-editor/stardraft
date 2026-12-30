# The features that come with 1.0 (docs/spec/shell.md SHL-150): Immersive mode and the themes Dominion, Templar and Swarm.
# A public build (a release, an alpha or a preview: CI gives its version name) has them when its version is 1.0 or later:
# 0.9.10 and 0.9.10-alpha.202701010000 do not, 1.0, 1.0-preview.1 and 1.0.1 do. A build that is not public always has them.
# cmake/features_test.cmake tests this.

# <out>: 1 or 0. `version`: the version name that CI gives ("": not a public build).
function(stardraft_features_1_0 version out)
    set(has 1)
    if(NOT version STREQUAL "")
        string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" numbers "${version}")
        if(numbers STREQUAL "" OR numbers VERSION_LESS "1.0")
            set(has 0)
        endif()
    endif()
    set(${out} ${has} PARENT_SCOPE)
endfunction()
