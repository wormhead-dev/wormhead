# SPDX-License-Identifier: GPL-3.0-or-later
# The app's HTTPS client for the release check. Only HTTP and HTTPS are
# built: on Windows TLS is Windows' own Schannel, elsewhere OpenSSL.
include_guard(GLOBAL)

if(WIN32)
    set(WH_CURL_TLS "CURL_USE_SCHANNEL ON")
else()
    set(WH_CURL_TLS "CURL_USE_OPENSSL ON")
endif()

CPMAddPackage(
    NAME curl
    GITHUB_REPOSITORY curl/curl
    VERSION 8.24.0
    GIT_TAG curl-8_24_0
    SYSTEM YES
    EXCLUDE_FROM_ALL YES
    OPTIONS "ENABLE_THREADED_RESOLVER OFF"
            "BUILD_SHARED_LIBS OFF"
            "BUILD_STATIC_LIBS ON"
            "BUILD_CURL_EXE OFF"
            "BUILD_STATIC_CURL OFF"
            "BUILD_TESTING OFF"
            "BUILD_EXAMPLES OFF"
            "BUILD_LIBCURL_DOCS OFF"
            "BUILD_MISC_DOCS OFF"
            "ENABLE_CURL_MANUAL OFF"
            "CURL_DISABLE_INSTALL ON"
            "CURL_ENABLE_EXPORT_TARGET OFF"
            "CURL_BUILD_EVERYTHING OFF"
            "CURL_WERROR OFF"
            "PICKY_COMPILER OFF"
            "CURL_USE_CMAKECONFIG ON"
            "${WH_CURL_TLS}"
            "CURL_DISABLE_LDAP ON"
            "CURL_DISABLE_LDAPS ON"
            "CURL_DISABLE_DICT ON"
            "CURL_DISABLE_FILE ON"
            "CURL_DISABLE_FTP ON"
            "CURL_DISABLE_GOPHER ON"
            "CURL_DISABLE_IMAP ON"
            "CURL_DISABLE_MQTT ON"
            "CURL_DISABLE_POP3 ON"
            "CURL_DISABLE_RTSP ON"
            "CURL_DISABLE_SMTP ON"
            "CURL_DISABLE_TELNET ON"
            "CURL_DISABLE_TFTP ON"
            "CURL_DISABLE_WEBSOCKETS ON"
            "CURL_DISABLE_ALTSVC ON"
            "CURL_DISABLE_COOKIES ON"
            "CURL_DISABLE_HSTS ON"
            "CURL_DISABLE_DOH ON"
            "CURL_DISABLE_IPFS ON"
            "CURL_DISABLE_NETRC ON"
            "CURL_DISABLE_PROGRESS_METER ON"
            "CURL_ZLIB OFF"
            "CURL_BROTLI OFF"
            "CURL_ZSTD OFF"
            "USE_NGHTTP2 OFF"
            "USE_NGTCP2 OFF"
            "USE_QUICHE OFF"
            "USE_LIBIDN2 OFF"
            "USE_WIN32_IDN OFF"
            "USE_APPLE_IDN OFF"
            "CURL_USE_LIBPSL OFF"
            "CURL_USE_LIBSSH2 OFF"
            "CURL_USE_LIBSSH OFF")
set_target_properties(libcurl_static PROPERTIES FOLDER external)
