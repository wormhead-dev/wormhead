// SPDX-License-Identifier: GPL-3.0-or-later
// A failed assertion in the tests ends the run with a message on stderr
// instead of a dialog on the desktop: MSVC's debug CRT shows one for assert(),
// abort() and the standard library's own checks, under cl and clang-cl alike.
#ifdef _MSC_VER
#include <crtdbg.h>
#include <cstdlib>

namespace {

struct DialogsOff {
    DialogsOff() noexcept {
        _set_error_mode(_OUT_TO_STDERR);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
        _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    }
};

const DialogsOff DIALOGS_OFF;

}  // namespace
#endif
