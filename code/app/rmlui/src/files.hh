// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Types.h>

#include <cstddef>
#include <fstream>
#include <map>

namespace wh::rmlui {

// RmlUi opens pages and what they link through this. Its paths are UTF-8,
// which RmlUi's own C file calls can't open on Windows outside the code page.
class Files final : public Rml::FileInterface {
public:
    Rml::FileHandle Open(const Rml::String& path) override;
    void Close(Rml::FileHandle file) override;
    std::size_t Read(void* buffer, std::size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    std::size_t Tell(Rml::FileHandle file) override;

private:
    std::map<Rml::FileHandle, std::ifstream> open_;
    // 0 is RmlUi's "no file".
    Rml::FileHandle next_ = 1;
};

}  // namespace wh::rmlui
