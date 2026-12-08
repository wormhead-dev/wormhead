# SPDX-License-Identifier: GPL-3.0-or-later
# wh-app-rmlui-test-support: the words an element of a shown page shows and
# the cursor over it, for the tests that check a page's text, included as
# <support/shown_words.hh>.
# A library of its own beside wh-test-support, because it links
# wh-app-rmlui, and it reads the UI through its test::UIAccess friend.
add_library(wh-app-rmlui-test-support STATIC
    include/support/shown_words.hh
    shown_words.cc
)
target_include_directories(wh-app-rmlui-test-support PUBLIC include)
target_link_libraries(wh-app-rmlui-test-support PUBLIC wh-app-rmlui)
wh_warnings(wh-app-rmlui-test-support)
wh_source_groups(wh-app-rmlui-test-support)
