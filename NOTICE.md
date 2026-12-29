# Notices

WORMHEAD is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version. See [LICENSE](LICENSE).

Copyright (C) 2026 the WORMHEAD authors.

## Worms Armageddon

WORMHEAD is an independent game engine compatible with Worms Armageddon
3.8.1. It is not affiliated with, endorsed by or sponsored by Team17. Worms
and Worms Armageddon are trademarks of Team17 Digital Limited, named here
only to say which game WORMHEAD is compatible with.

This repository contains none of the game's files. To run WORMHEAD you need
your own copy of Worms Armageddon 3.8.1. The app asks for its folder on the
Welcome page, and Settings can change it later; `--game-dir` names one for a
single run. The tests read it from `WA_GAME_DIR`. WORMHEAD reads the game's
built-in schemes from your WA.exe, where the game keeps them as resources.

Some tables in the libraries list the game's own file names, ids and values
as WA.exe 3.8.1 has them: the weapons' built-in definitions and the scheme
tables of code/engine/sim, the ids and the logic versions' modes of
code/engine/ids, the language, map, mission, scheme, sound and sprite
tables of code/engine/assets, and the classic WormNET country-flag table of
code/engine/protocol. They are there so that WORMHEAD behaves as the
game does and can play its replays and network matches.

## Steam

The Game page's Steam Game picture (code/app/core/pages/kind-steam.png) is
the Steam logo, Valve's artwork, drawn from the path in
[Simple Icons](https://simpleicons.org)' steam.svg. Steam and the Steam logo
are trademarks and/or registered trademarks of Valve Corporation in the U.S.
and/or other countries. WORMHEAD is not affiliated with, endorsed by or
sponsored by Valve.

## Fonts

The app's three fonts are stored in code/app/core/fonts/ and ship with the
app, each beside its licence. All three are under the SIL Open Font License
1.1.

| Font | Copyright | Used for |
|---|---|---|
| [Nunito](https://github.com/googlefonts/nunito) Bold | Copyright 2014 The Nunito Project Authors | the menu's text |
| [Lilita One](https://github.com/google/fonts/tree/main/ofl/lilitaone) | Copyright (c) 2011 Juan Montoreano, with Reserved Font Name Lilita | headings and buttons |
| [JetBrains Mono](https://github.com/JetBrains/JetBrainsMono) Bold | Copyright 2020 The JetBrains Mono Project Authors | numbers, small labels and key names |

## Third-party software

Fetched at configure time (CPM.cmake), not stored in this repository:

| Component | Version | License | Used by |
|---|---|---|---|
| [CPM.cmake](https://github.com/cpm-cmake/CPM.cmake) | 0.43.2 | MIT | the build |
| [Catch2](https://github.com/catchorg/Catch2) | 3.7.1 | BSL-1.0 | the tests |
| [zlib](https://github.com/madler/zlib) | 1.3.2 | Zlib | code/engine/assets (PNG maps) |
| [RmlUi](https://github.com/mikke89/RmlUi) | 6.3 | MIT (its debugger's font and its Lato, which only the tests use: OFL-1.1) | the interface (cmake/RmlUi.cmake), drawn by its SDL_GPU renderer (cmake/RmlUiSdlGpu.cmake), which cmake/patches/rmlui-sdl-gpu-msaa.patch gives multisampling |
| [FreeType](https://freetype.org) | 2.15.0 | FTL or GPL-2.0-or-later | RmlUi's fonts |
| [SDL](https://github.com/libsdl-org/SDL) | 3.4.18 | Zlib | the app's window, events and GPU (cmake/SDL.cmake) |
| [SDL_image](https://github.com/libsdl-org/SDL_image) | 3.4.8 | Zlib (its stb_image: MIT or public domain) | the interface's PNG pictures, and the BMP, JPG, PCX and TGA pictures the Map editor imports (cmake/SDL_image.cmake) |
| [spdlog](https://github.com/gabime/spdlog) | 1.17.0 | MIT | the app's log (cmake/spdlog.cmake) |
| [toml++](https://github.com/marzer/tomlplusplus) | 3.4.0 | MIT | the app's settings (cmake/tomlplusplus.cmake) |
| [cxxopts](https://github.com/jarro2783/cxxopts) | 3.3.1 | MIT | the app's command line (cmake/cxxopts.cmake) |
| [curl](https://github.com/curl/curl) | 8.24.0 | curl (MIT-like) | the app's release check (cmake/curl.cmake); on Linux it uses the system's OpenSSL |
| [CPR](https://github.com/libcpr/cpr) | 1.15.1 | MIT | the app's HTTPS requests for the release check (cmake/cpr.cmake) |
| [simdjson](https://github.com/simdjson/simdjson) | 5.4.1 | Apache-2.0 or MIT | the app's reading of GitHub's latest-release answer (cmake/simdjson.cmake) |

Some parts of these libraries, built into the app, carry licences of their
own. The release archives ship each one in `third-party/`:

| Part | Licence | Its text, in the library's source |
|---|---|---|
| SDL's YUV to RGB converters | BSD-3-Clause | src/video/yuv2rgb/LICENSE |
| SDL's HIDAPI, for gamepads | BSD-3-Clause, GPL-3.0 or HIDAPI's own, at the user's choice; WORMHEAD takes BSD-3-Clause | src/hidapi/LICENSE.txt and LICENSE-bsd.txt |
| RmlUi's containers (robin_hood, itlib) | MIT | Include/RmlUi/Core/Containers/LICENSE.txt |
| FreeType's BDF and PCF drivers | X11-style | src/bdf/README and src/pcf/README |
| simdjson's reading of what the processor can do, from PyTorch | BSD-3-Clause | the comment that starts src/internal/isadetection.h |
| simdjson's fast_float, for long numbers | Apache-2.0, MIT or BSL-1.0, at the user's choice | the comment that starts include/simdjson/internal/fast_float.h |
| simdjson's printing of numbers, a port of Żmij | MIT or BSL-1.0, at the user's choice | the comment over `dtoa_impl` in src/to_chars.cpp |

WORMHEAD uses FreeType under the FreeType License (FTL), which asks for this
credit: Portions of this software are copyright © 2026 The FreeType Project
(https://freetype.org). All rights reserved.
