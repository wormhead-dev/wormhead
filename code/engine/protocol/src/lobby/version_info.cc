// SPDX-License-Identifier: GPL-3.0-or-later
// The version blob: its encoder, the host's rewrite, and its reader with the
// chain undone.
#include <wh/protocol/lobby/version_info.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <vector>

namespace wh::protocol::lobby {

namespace {

// The chain starts at the byte after the magic; the records at the next.
constexpr std::size_t CHAIN_START = 4;
constexpr std::size_t RECORDS_START = 5;
constexpr std::size_t RECORD_HEADER_SIZE = 2;
// The host's rewrite keeps a blob's records to 48 bytes.
constexpr std::size_t HOST_BLOB_LENGTH = 48;

enum class Tag : std::uint8_t {
    TAG0 = 0,
    COUNTRY = 1,
    LANGUAGE = 2,
    VERSION = 3,
    ADDRESS = 4,
    BUILD = 5,
};

constexpr std::uint16_t TAG0_VALUE = 1148;
constexpr std::uint32_t ADDRESS_KEY = 0xD25899A7;
constexpr std::uint32_t BUILD_KEY = 0x15E3986B;
constexpr std::uint32_t LONG_BUILD_KEY = 0x14021830;
constexpr std::uint32_t LONG_BUILD_HIGH_KEY = 0x59E651EB;
constexpr std::uint32_t BUILD_ROUNDING = 3;
// WA.exe keeps a language index under 9 (its nine languages).
constexpr std::uint32_t LANGUAGE_COUNT = 9;
// The normalised check: a blob of at least 17 bytes whose first records are
// the version and the address.
constexpr std::size_t NORMALISED_SIZE = 17;
constexpr std::size_t SECOND_RECORD = 11;
constexpr std::uint16_t VERSION_RECORD_HEADER = 0x0304;  // length 4, tag 3
constexpr std::uint16_t ADDRESS_RECORD_HEADER = 0x0404;  // length 4, tag 4

class BlobWriter {
public:
    void record(Tag tag, std::span<const std::uint8_t> value) {
        blob_[at_] = static_cast<std::uint8_t>(value.size());
        blob_[at_ + 1] = static_cast<std::uint8_t>(tag);
        std::ranges::copy(value, blob_.begin() + static_cast<std::ptrdiff_t>(at_ + RECORD_HEADER_SIZE));
        at_ += RECORD_HEADER_SIZE + value.size();
    }

    void u16(Tag tag, std::uint16_t value) {
        std::array<std::uint8_t, 2> bytes{};
        ByteWriter(bytes).u16(value);
        record(tag, bytes);
    }

    void u32(Tag tag, std::uint32_t value) {
        std::array<std::uint8_t, 4> bytes{};
        ByteWriter(bytes).u32(value);
        record(tag, bytes);
    }

    // Every zero from the chain's start up to the end becomes the distance
    // to the next zero.
    VersionBlob chained() {
        std::size_t link = CHAIN_START;
        std::size_t next = CHAIN_START;

        while (true) {
            do {
                ++next;
            } while (blob_[next] != 0);

            blob_[link] = static_cast<std::uint8_t>(next - link);

            if (next >= at_) {
                break;
            }

            link = next;
        }

        return blob_;
    }

    // A record copied whole from another blob.
    void raw(std::span<const std::uint8_t> record) {
        std::ranges::copy(record, blob_.begin() + static_cast<std::ptrdiff_t>(at_));
        at_ += record.size();
    }

    [[nodiscard]] std::size_t at() const { return at_; }

    VersionBlob& blob() { return blob_; }

private:
    VersionBlob blob_{};
    std::size_t at_ = RECORDS_START;
};

// The blob up to its terminator and the terminator, with the chain's links
// zeroed again, or nothing when the chain does not end at the terminator. A
// blob with no terminator ends at the span's end.
std::optional<std::vector<std::uint8_t>> decompose(std::span<const std::uint8_t> blob) {
    const auto end = std::ranges::find(blob, std::uint8_t{0});
    std::vector<std::uint8_t> text(blob.begin(), end);
    const std::size_t length = text.size();
    text.push_back(0);
    std::size_t link = CHAIN_START;
    while (link < length) {
        const auto step = static_cast<std::int8_t>(text[link]);

        // WA.exe steps by a signed byte: 0 hangs it, a step back can loop.
        if (step <= 0) {
            return std::nullopt;
        }

        text[link] = 0;
        link += static_cast<std::size_t>(step);
    }

    if (link != length) {
        return std::nullopt;
    }

    return text;
}

// The record steps from byte 5 end exactly at the end.
bool records_whole(std::span<const std::uint8_t> text) {
    std::size_t at = RECORDS_START;
    bool whole = text.size() == RECORDS_START;
    while (at < text.size()) {
        const int step = static_cast<std::int8_t>(text[at]) + static_cast<int>(RECORD_HEADER_SIZE);
        if (step <= 0) {
            return false;
        }

        at += static_cast<std::size_t>(step);
        whole = at == text.size();
    }

    return whole;
}

// The record after the one at `at` (records_whole checked the step).
std::size_t next_record(std::span<const std::uint8_t> text, std::size_t at) {
    return at + static_cast<std::size_t>(static_cast<std::int8_t>(text[at]) + static_cast<int>(RECORD_HEADER_SIZE));
}

std::uint32_t word_at(std::span<const std::uint8_t> text, std::size_t at) {
    ByteReader reader(text.subspan(at));
    return reader.u32();
}

std::uint16_t half_at(std::span<const std::uint8_t> text, std::size_t at) {
    ByteReader reader(text.subspan(at));
    return reader.u16();
}

void read_record(std::span<const std::uint8_t> text, std::size_t at, VersionRecord& record) {
    const auto length = static_cast<std::int8_t>(text[at]);
    const auto tag = static_cast<Tag>(text[at + 1]);
    const std::size_t value = at + RECORD_HEADER_SIZE;
    if (tag == Tag::TAG0 && length == 2) {
        record.tag0 = static_cast<std::int16_t>(half_at(text, value));
    } else if (tag == Tag::TAG0 && length == 4) {
        record.tag0 = static_cast<std::int32_t>(word_at(text, value));
    } else if (tag == Tag::COUNTRY && length == 2) {
        record.country = half_at(text, value);
    } else if (tag == Tag::LANGUAGE && (length == 1 || length == 2)) {
        const std::uint32_t language = length == 1 ? std::uint32_t{text[value]} : std::uint32_t{half_at(text, value)};
        if (language < LANGUAGE_COUNT) {
            record.language = static_cast<std::int32_t>(language);
        }
    } else if (tag == Tag::VERSION && length == 2) {
        record.version = static_cast<std::int16_t>(half_at(text, value));
    } else if (tag == Tag::VERSION && length == 4) {
        record.version = static_cast<std::int32_t>(word_at(text, value));
    } else if (tag == Tag::ADDRESS && length == 4) {
        record.address = word_at(text, value) ^ ADDRESS_KEY;
    } else if (tag == Tag::BUILD && length == 4) {
        record.build = word_at(text, value) ^ BUILD_KEY;
        record.build_high = 0;
    } else if (tag == Tag::BUILD && length == 8) {
        record.build = word_at(text, value) ^ LONG_BUILD_KEY;
        record.build_high = word_at(text, value + 4) ^ LONG_BUILD_HIGH_KEY;
    }
}

}  // namespace

VersionBlob encode_version_info(const VersionInfo& info) {
    BlobWriter writer;
    ByteWriter(writer.blob()).u32(VERSION_BLOB_MAGIC);
    writer.u16(Tag::TAG0, TAG0_VALUE);

    if (info.language) {
        const std::array<std::uint8_t, 1> language{*info.language};
        writer.record(Tag::LANGUAGE, language);
    }

    if (info.country != 0) {
        writer.u16(Tag::COUNTRY, info.country);
    }

    writer.u32(Tag::VERSION, static_cast<std::uint32_t>(LOGIC_VERSION));
    writer.u32(Tag::ADDRESS, info.address ^ ADDRESS_KEY);
    const std::uint32_t build =
        static_cast<std::uint32_t>(info.edition) + (BUILD_ROUNDING * (info.time_stamp / BUILD_ROUNDING));
    writer.u32(Tag::BUILD, build ^ BUILD_KEY);
    return writer.chained();
}

VersionBlob host_version_blob(const VersionBlob& blob, std::int32_t version, std::uint32_t address) {
    BlobWriter writer;
    ByteWriter(writer.blob()).u32(VERSION_BLOB_MAGIC);
    writer.u32(Tag::VERSION, static_cast<std::uint32_t>(version));

    if (address != 0) {
        writer.u32(Tag::ADDRESS, address ^ ADDRESS_KEY);
    }

    const std::uint32_t magic = word_at(blob, 0);
    if (magic == LEGACY_VERSION_BLOB_MAGIC) {
        writer.u16(Tag::TAG0, blob[CHAIN_START]);
        return writer.chained();
    }

    if (magic != VERSION_BLOB_MAGIC) {
        return writer.chained();
    }

    const auto text = decompose(blob);
    if (!text) {
        return writer.chained();
    }

    const std::span<const std::uint8_t> whole(*text);
    const std::span<const std::uint8_t> view = whole.first(whole.size() - 1);
    if (!records_whole(view)) {
        return writer.chained();
    }

    for (std::size_t at = RECORDS_START; at < view.size(); at = next_record(view, at)) {
        const auto tag = static_cast<Tag>(whole[at + 1]);
        if (tag == Tag::VERSION || (tag == Tag::ADDRESS && address != 0)) {
            continue;
        }

        const std::size_t size = next_record(view, at) - at;
        if (writer.at() + size > HOST_BLOB_LENGTH) {
            break;
        }

        writer.raw(view.subspan(at, size));
    }

    return writer.chained();
}

VersionRecord decode_version_info(std::span<const std::uint8_t> blob) {
    VersionRecord record;

    if (blob.size() < sizeof(std::uint32_t)) {
        return record;
    }

    const std::uint32_t magic = word_at(blob, 0);
    if (magic == LEGACY_VERSION_BLOB_MAGIC) {
        record.tag0 = blob.size() > CHAIN_START ? blob[CHAIN_START] : 0;
        return record;
    }

    if (magic != VERSION_BLOB_MAGIC) {
        return record;
    }

    const auto text = decompose(blob);
    if (!text) {
        return record;
    }

    // The terminator stays readable after the text, as in WA.exe's copy: a
    // record of length -1 at the end has its tag there.
    const std::span<const std::uint8_t> whole(*text);
    const std::span<const std::uint8_t> view = whole.first(whole.size() - 1);
    if (!records_whole(view)) {
        return record;
    }

    record.normalised = view.size() >= NORMALISED_SIZE && half_at(view, RECORDS_START) == VERSION_RECORD_HEADER &&
                        half_at(view, SECOND_RECORD) == ADDRESS_RECORD_HEADER;

    for (std::size_t at = RECORDS_START; at < view.size(); at = next_record(view, at)) {
        read_record(whole, at, record);
    }

    return record;
}

}  // namespace wh::protocol::lobby
