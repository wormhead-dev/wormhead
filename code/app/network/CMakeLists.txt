# SPDX-License-Identifier: GPL-3.0-or-later
# The app's sockets: IPv4 TCP and UDP that never wait, moved on once a frame.
# The system's calls are POSIX's here and Winsock's in wh-app-windows.
add_library(wh-app-network STATIC
    include/wh/network/endpoint.hh
    include/wh/network/host_name.hh
    include/wh/network/name_lookup.hh
    include/wh/network/socket.hh
    include/wh/network/tcp_listener.hh
    include/wh/network/tcp_stream.hh
    include/wh/network/udp_socket.hh
    src/endpoint.cc
    src/host_name.cc
    src/name_lookup.cc
    src/native_sockets.hh
    src/socket.cc
    src/tcp_listener.cc
    src/tcp_stream.cc
    src/udp_socket.cc
)
target_include_directories(wh-app-network PUBLIC include PRIVATE src)
target_compile_features(wh-app-network PUBLIC cxx_std_23)
if(WIN32)
    target_sources(wh-app-network PRIVATE src/windows_sockets.cc)
    target_link_libraries(wh-app-network PRIVATE wh-app-windows)
else()
    target_sources(wh-app-network PRIVATE src/posix_sockets.cc)
endif()
wh_warnings(wh-app-network)
wh_source_groups(wh-app-network)
