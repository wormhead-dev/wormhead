# SPDX-License-Identifier: GPL-3.0-or-later
# The app's settings file. A broken file comes back as a value, not an
# exception, as the app's other errors do.
include_guard(GLOBAL)

CPMAddPackage(
    NAME tomlplusplus
    GITHUB_REPOSITORY marzer/tomlplusplus
    VERSION 3.4.0
    GIT_TAG v3.4.0
    SYSTEM YES
    EXCLUDE_FROM_ALL YES)
# On the target itself: an alias takes no definitions.
target_compile_definitions(tomlplusplus_tomlplusplus INTERFACE TOML_EXCEPTIONS=0)
