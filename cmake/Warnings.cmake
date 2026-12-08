# SPDX-License-Identifier: GPL-3.0-or-later
# The warnings every target compiles with, every one of them an error
# (docs/style-guide.md, "Warnings"). wh_warnings(target) applies them.
#
# The conversion and sign warnings are on everywhere: a value that changes
# width or signedness on its way is the bug this project's comparisons with
# WA.exe keep finding, so every such conversion is written out.
include_guard(GLOBAL)

option(WH_WARNINGS_AS_ERRORS "Fail the build on any warning (off only to list them all at once)" ON)

# GCC and Clang, Clang through clang-cl included (where -Wall would mean
# -Weverything: clang-cl takes /W4 for -Wall -Wextra instead).
set(WH_WARNINGS_COMMON
    -Wextra
    -Wpedantic
    -Wconversion
    -Wsign-conversion
    -Wdouble-promotion
    -Wshadow
    -Wold-style-cast
    -Wcast-align
    -Wcast-qual
    -Wnon-virtual-dtor
    -Woverloaded-virtual
    -Wsuggest-override
    -Wnull-dereference
    -Wimplicit-fallthrough
    -Wformat=2
    -Wundef
    -Wmissing-declarations
    -Wzero-as-null-pointer-constant
    -Wextra-semi
    -Wunused)
set(WH_WARNINGS_GCC
    -Wduplicated-cond
    -Wduplicated-branches
    -Wlogical-op
    -Wuseless-cast
    -Wredundant-decls
    -Wmismatched-tags
    -Wredundant-tags)
set(WH_WARNINGS_CLANG
    -Wshadow-all
    -Wcomma
    -Wunreachable-code-aggressive
    -Wrange-loop-analysis
    -Wdeprecated
    -Wmissing-prototypes
    -Wloop-analysis
    -Wconditional-uninitialized
    # Catch2's TEST_CASE counts with __COUNTER__, which -Wpedantic calls a C2y
    # extension at every test; the project's own code does not use it.
    -Wno-c2y-extensions)
# MSVC: /W4 and the warnings it leaves off that catch the same mistakes.
set(WH_WARNINGS_MSVC
    /W4
    /permissive-
    /w14242  # a conversion that may lose data
    /w14254  # a larger bit field assigned to a smaller one
    /w14263  # a member function that hides a virtual one
    /w14265  # a class with virtual functions and no virtual destructor
    /w14287  # an unsigned compared with a negative constant
    /we4289  # a for loop's variable used outside it
    /w14296  # an expression that is always true or false
    /w14365  # a signed/unsigned conversion
    /w14545  # an expression before a comma that does nothing
    /w14546
    /w14547
    /w14549
    /w14555  # an expression that does nothing
    /w14619  # a pragma warning for a warning that does not exist
    /w14826  # a conversion that sign-extends
    /w14905  # a wide string literal cast to a narrow one
    /w14906
    /w14928  # an illegal copy-initialisation
    /w15038) # members initialised out of their declared order

function(wh_warnings target)
    if(WH_WARNINGS_AS_ERRORS)
        set(msvc_error /WX)
        set(gnu_error -Werror)
    endif()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        target_compile_options(${target} PRIVATE ${WH_WARNINGS_MSVC} ${msvc_error})
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
        target_compile_options(${target} PRIVATE /W4 /permissive- ${WH_WARNINGS_COMMON} ${WH_WARNINGS_CLANG}
                                                 ${msvc_error})
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${target} PRIVATE -Wall ${WH_WARNINGS_COMMON} ${WH_WARNINGS_CLANG} ${gnu_error})
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE -Wall ${WH_WARNINGS_COMMON} ${WH_WARNINGS_GCC} ${gnu_error})
    endif()
endfunction()
