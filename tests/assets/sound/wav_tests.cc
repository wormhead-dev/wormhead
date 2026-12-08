// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::wav: each of WA.exe's three readers on canonical files, the
// chunk walks that tell them apart, and every error.
#include <wh/assets/sound/wav.hh>

#include <support/bytes_builder.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

using wh::assets::WavError;
using wh::assets::WavReader;
using wh::assets::test::Bytes;
using wh::assets::test::BytesBuilder;

namespace {

struct Chunk {
    std::string_view tag;
    Bytes body;
    std::uint32_t declared = 0xFFFFFFFF;  // the size field when it should differ from the body
};

Bytes pcm_format(std::uint16_t channels = 1, std::uint32_t rate = 22050, std::uint16_t bits = 16,
                 std::uint16_t tag = 1) {
    const auto align = static_cast<std::uint16_t>(channels * bits / 8);
    return BytesBuilder().u16(tag).u16(channels).u32(rate).u32(rate * align).u16(align).u16(bits).take();
}

// A RIFF WAVE of `chunks`, odd bodies padded; `riff_size` overrides the size.
Bytes wave(const std::vector<Chunk>& chunks, std::uint32_t riff_size = 0) {
    BytesBuilder file;
    file.text("RIFF").u32(0).text("WAVE");

    for (const Chunk& chunk : chunks) {
        const auto size = chunk.declared != 0xFFFFFFFF ? chunk.declared : static_cast<std::uint32_t>(chunk.body.size());
        file.text(chunk.tag).u32(size).bytes(chunk.body);

        if (chunk.body.size() % 2 != 0) {
            file.u8(0);
        }
    }

    file.patch_u32(4, riff_size != 0 ? riff_size : static_cast<std::uint32_t>(file.size() - 8));
    return file.take();
}

wh::assets::Wav read(const Bytes& file, WavReader reader) {
    const auto wav = wh::assets::read_wav(file, reader);
    REQUIRE(wav.has_value());
    return *wav;
}

void check_error(const Bytes& file, WavReader reader, WavError error) {
    const auto wav = wh::assets::read_wav(file, reader);
    REQUIRE_FALSE(wav.has_value());
    CHECK(wav.error() == error);
}

const Bytes SAMPLES{1, 2, 3, 4, 5, 6, 7, 8};

}  // namespace

TEST_CASE("every reader reads a canonical file", "[wav]") {
    const Bytes file = wave({{"fmt ", pcm_format()}, {"data", SAMPLES}, {"LIST", Bytes(6, 0)}});

    for (const WavReader reader : {WavReader::MATCH, WavReader::FRONTEND}) {
        const auto wav = read(file, reader);
        CHECK(wav.format.format_tag == 1);
        CHECK(wav.format.channels == 1);
        CHECK(wav.format.samples_per_second == 22050);
        CHECK(wav.format.average_bytes_per_second == 44100);
        CHECK(wav.format.block_align == 2);
        CHECK(wav.format.bits_per_sample == 16);
        CHECK(wav.format.extra_size == 0);
        CHECK(wav.data_offset == 44);
        CHECK(wav.data_size == 8);
        CHECK(Bytes(wav.samples.begin(), wav.samples.end()) == SAMPLES);
    }

    const Bytes stream = wave({{"fmt ", pcm_format(2)}, {"data", Bytes(300, 9)}});
    const auto wav = read(stream, WavReader::STREAM);
    CHECK(wav.format.channels == 2);
    CHECK(wav.data_size == 300);
}

TEST_CASE("the match reader skips other chunks, odd ones with their pad byte", "[wav]") {
    const Bytes file = wave({{"LIST", Bytes(3, 1)},
                             {"fmt ", pcm_format(1, 11025, 8)},
                             {"cue ", Bytes(5, 2)},
                             {"data", Bytes{1, 2, 3, 4, 5}}});
    const auto wav = read(file, WavReader::MATCH);
    CHECK(wav.format.bits_per_sample == 8);
    CHECK(wav.data_size == 5);
    CHECK(wav.data_offset == 12 + 12 + 24 + 14 + 8);
}

TEST_CASE("the match reader's format is at most 18 bytes, zero-filled", "[wav]") {
    BytesBuilder extended;
    extended.bytes(pcm_format()).u16(0);
    CHECK(read(wave({{"fmt ", extended.take()}, {"data", SAMPLES}}), WavReader::MATCH).format.extra_size == 0);
    check_error(wave({{"fmt ", Bytes(20, 0)}, {"data", SAMPLES}}), WavReader::MATCH, WavError::FORMAT_CHUNK_TOO_LARGE);
    // A 14-byte WAVEFORMAT has no bits per sample: 0, which DirectSound refuses.
    Bytes old = pcm_format();
    old.resize(14);
    check_error(wave({{"fmt ", old}, {"data", SAMPLES}}), WavReader::MATCH, WavError::UNSUPPORTED_FORMAT);
    // A later "fmt " replaces an earlier one.
    const auto wav =
        read(wave({{"fmt ", pcm_format(1, 8000)}, {"fmt ", pcm_format(2)}, {"data", SAMPLES}}), WavReader::MATCH);
    CHECK(wav.format.channels == 2);
}

TEST_CASE("the match reader plays a short data chunk as far as it goes", "[wav]") {
    Bytes file = wave({{"fmt ", pcm_format()}, {"data", SAMPLES, 100}}, 36 + 100);
    const auto wav = read(file, WavReader::MATCH);
    CHECK(wav.data_size == 100);
    CHECK(wav.samples.size() == 8);
    // A data chunk that starts past the end of the file has no bytes.
    file.resize(44);
    CHECK(read(file, WavReader::MATCH).samples.empty());
}

TEST_CASE("the match reader's RIFF bounds", "[wav]") {
    // An odd data chunk whose pad byte the RIFF size does not count.
    // "WAVE" 4, "fmt " 24, "data" 8 + 5: 41, one short of the padded end.
    check_error(wave({{"fmt ", pcm_format()}, {"data", Bytes(5, 1)}}, 41), WavReader::MATCH,
                WavError::CHUNK_PAST_RIFF_END);
    // A RIFF longer than the file and no data: the walk runs off the end.
    check_error(wave({{"fmt ", pcm_format()}}, 1000), WavReader::MATCH, WavError::TRUNCATED_RIFF);
    check_error(wave({{"fmt ", pcm_format()}, {"LIST", Bytes(4, 0), 5000}}, 6000), WavReader::MATCH,
                WavError::TRUNCATED_RIFF);
    // No room for a chunk, or a size that makes the end negative.
    check_error(wave({}, 4), WavReader::MATCH, WavError::NO_DATA);
    check_error(wave({{"fmt ", pcm_format()}, {"data", SAMPLES}}, 0x7FFFFFFC), WavReader::MATCH, WavError::NO_DATA);
    check_error(wave({{"fmt ", pcm_format()}}), WavReader::MATCH, WavError::NO_DATA);
    check_error(wave({{"data", SAMPLES}, {"fmt ", pcm_format()}}), WavReader::MATCH, WavError::DATA_BEFORE_FORMAT);
    check_error(Bytes(11, 0), WavReader::MATCH, WavError::TRUNCATED_HEADER);
    check_error(BytesBuilder().text("RIFX").u32(4).text("WAVE").take(), WavReader::MATCH, WavError::NOT_RIFF_WAVE);
    check_error(BytesBuilder().text("RIFF").u32(4).text("AVI ").take(), WavReader::MATCH, WavError::NOT_RIFF_WAVE);
}

TEST_CASE("DirectSound's limits apply where WA.exe checks nothing", "[wav]") {
    check_error(wave({{"fmt ", pcm_format()}, {"data", Bytes(2, 0)}}), WavReader::MATCH, WavError::BAD_DATA_SIZE);
    check_error(wave({{"fmt ", pcm_format(1, 22050, 16, 2)}, {"data", SAMPLES}}), WavReader::MATCH,
                WavError::UNSUPPORTED_FORMAT);
    check_error(wave({{"fmt ", pcm_format(3)}, {"data", SAMPLES}}), WavReader::MATCH, WavError::UNSUPPORTED_FORMAT);
    check_error(wave({{"fmt ", pcm_format(1, 22050, 12)}, {"data", SAMPLES}}), WavReader::MATCH,
                WavError::UNSUPPORTED_FORMAT);
    check_error(wave({{"fmt ", pcm_format(1, 50)}, {"data", SAMPLES}}), WavReader::MATCH, WavError::UNSUPPORTED_FORMAT);
    check_error(wave({{"fmt ", pcm_format(1, 300000)}, {"data", SAMPLES}}), WavReader::MATCH,
                WavError::UNSUPPORTED_FORMAT);
    Bytes misaligned = pcm_format(2);
    misaligned[12] = 3;
    check_error(wave({{"fmt ", misaligned}, {"data", SAMPLES}}), WavReader::MATCH, WavError::UNSUPPORTED_FORMAT);
    check_error(wave({{"fmt ", pcm_format()}, {"data", SAMPLES, 0x10000000}}, 0x10000000 + 36), WavReader::MATCH,
                WavError::BAD_DATA_SIZE);
}

TEST_CASE("the front-end reader finds the first RIFF WAVE and wants PCM after the format", "[wav]") {
    BytesBuilder file;
    file.text("JUNK").u32(3).bytes({1, 2, 3}).u8(0).bytes(wave({{"fmt ", pcm_format()}, {"data", SAMPLES}}));
    CHECK(read(file.take(), WavReader::FRONTEND).data_offset == 12 + 44);
    check_error(wave({{"fmt ", pcm_format(1, 22050, 16, 2)}, {"data", SAMPLES}}), WavReader::FRONTEND,
                WavError::NOT_PCM);
    check_error(wave({{"data", SAMPLES}, {"fmt ", pcm_format()}}), WavReader::FRONTEND, WavError::NO_DATA);
    check_error(wave({{"data", SAMPLES}}), WavReader::FRONTEND, WavError::NO_FORMAT);
    check_error(wave({{"fmt ", pcm_format()}, {"data", {}}}), WavReader::FRONTEND, WavError::EMPTY_DATA);
    check_error(wave({{"fmt ", pcm_format()}, {"data", SAMPLES, 100}}, 136), WavReader::FRONTEND,
                WavError::TRUNCATED_DATA);
    check_error(wave({{"fmt ", pcm_format(3)}, {"data", SAMPLES}}), WavReader::FRONTEND, WavError::UNSUPPORTED_FORMAT);
    check_error(BytesBuilder().text("JUNK").u32(0).take(), WavReader::FRONTEND, WavError::NOT_RIFF_WAVE);
    check_error(BytesBuilder().text("RIFF").u32(4).take(), WavReader::FRONTEND, WavError::NOT_RIFF_WAVE);
}

TEST_CASE("the front-end reader takes a format chunk of up to 1024 bytes", "[wav]") {
    BytesBuilder big;
    big.bytes(pcm_format()).zeros(1100 - 16);
    check_error(wave({{"fmt ", big.take()}, {"data", SAMPLES}}), WavReader::FRONTEND, WavError::FORMAT_CHUNK_TOO_LARGE);
    BytesBuilder fits;
    fits.bytes(pcm_format()).u16(7).zeros(1024 - 18);
    CHECK(read(wave({{"fmt ", fits.take()}, {"data", SAMPLES}}), WavReader::FRONTEND).format.extra_size == 7);
    Bytes small = pcm_format();
    small.resize(12);
    check_error(wave({{"fmt ", small}, {"data", SAMPLES}}), WavReader::FRONTEND, WavError::FORMAT_CHUNK_TOO_SMALL);
    Bytes cut = wave({{"fmt ", pcm_format()}});
    cut.resize(cut.size() - 4);
    check_error(cut, WavReader::FRONTEND, WavError::TRUNCATED_FORMAT);
}

TEST_CASE("the stream reader wants the RIFF first and finds data anywhere", "[wav]") {
    const auto wav = read(wave({{"data", Bytes(256, 3)}, {"fmt ", pcm_format(2)}}), WavReader::STREAM);
    CHECK(wav.data_offset == 20);
    check_error(wave({{"fmt ", pcm_format(2)}, {"data", Bytes(255, 3)}}), WavReader::STREAM,
                WavError::STREAM_TOO_SHORT);
    BytesBuilder junk_first;
    junk_first.text("JUNK").u32(0).bytes(wave({{"fmt ", pcm_format()}, {"data", Bytes(300, 0)}}));
    check_error(junk_first.take(), WavReader::STREAM, WavError::NOT_RIFF_WAVE);
    check_error(wave({{"fmt ", pcm_format(1, 22050, 16, 3)}, {"data", Bytes(300, 0)}}), WavReader::STREAM,
                WavError::NOT_PCM);
    check_error(wave({{"data", Bytes(300, 0)}}), WavReader::STREAM, WavError::NO_FORMAT);
    check_error(wave({{"fmt ", pcm_format()}}), WavReader::STREAM, WavError::NO_DATA);
    Bytes cut = wave({{"fmt ", pcm_format()}});
    cut.resize(cut.size() - 2);
    check_error(cut, WavReader::STREAM, WavError::TRUNCATED_FORMAT);
    BytesBuilder huge;
    huge.bytes(pcm_format()).zeros(0x10000 - 16 + 2);
    check_error(wave({{"fmt ", huge.take()}, {"data", Bytes(300, 0)}}), WavReader::STREAM,
                WavError::FORMAT_CHUNK_TOO_LARGE);
    const auto short_data =
        read(wave({{"fmt ", pcm_format()}, {"data", Bytes(300, 1), 1000}}, 1036), WavReader::STREAM);
    CHECK(short_data.samples.size() == 300);
    CHECK(short_data.data_size == 1000);
}

TEST_CASE("samples convert to signed 16 bits", "[wav]") {
    const Bytes eight = wave({{"fmt ", pcm_format(1, 11025, 8)}, {"data", Bytes{0, 128, 255, 1}}});
    CHECK(wh::assets::pcm16_samples(read(eight, WavReader::MATCH)) ==
          std::vector<std::int16_t>{-32768, 0, 32512, -32512});
    const Bytes sixteen_file = wave({{"fmt ", pcm_format()}, {"data", Bytes{0x01, 0x80, 0xFF, 0x7F, 0, 0}}});
    wh::assets::Wav sixteen = read(sixteen_file, WavReader::MATCH);
    sixteen.samples = sixteen.samples.first(5);
    CHECK(wh::assets::pcm16_samples(sixteen) == std::vector<std::int16_t>{-32767, 32767});
}

TEST_CASE("the front-end and stream readers' chunk walks", "[wav]") {
    // A LIST before "fmt " is skipped by its size, its form read but unused.
    const Bytes list_first =
        wave({{"LIST", BytesBuilder().text("INFO").zeros(6).take()}, {"fmt ", pcm_format()}, {"data", Bytes(300, 0)}});
    CHECK(read(list_first, WavReader::FRONTEND).data_offset == 12 + 18 + 24 + 8);
    CHECK(read(list_first, WavReader::STREAM).data_offset == 12 + 18 + 24 + 8);

    // The front end passes over a RIFF of another form to the RIFF WAVE after it.
    BytesBuilder avi_first;
    avi_first.text("RIFF").u32(4).text("AVI ").bytes(wave({{"fmt ", pcm_format()}, {"data", SAMPLES}}));
    CHECK(read(avi_first.take(), WavReader::FRONTEND).data_offset == 12 + 44);

    // A chunk whose size runs past the file ends the walk.
    check_error(BytesBuilder().text("JUNK").u32(100).zeros(4).take(), WavReader::FRONTEND, WavError::NOT_RIFF_WAVE);
    check_error(wave({{"LIST", Bytes(4, 0), 5000}, {"fmt ", pcm_format()}, {"data", SAMPLES}}, 6000),
                WavReader::FRONTEND, WavError::NO_FORMAT);

    // An odd "fmt " at the very end, its pad byte missing: the search for
    // "data" starts past the file.
    BytesBuilder odd_format;
    odd_format.bytes(pcm_format()).u8(0);
    Bytes odd_at_end = wave({{"fmt ", odd_format.take()}});
    odd_at_end.pop_back();
    check_error(odd_at_end, WavReader::FRONTEND, WavError::NO_DATA);

    // A "fmt " declared longer than the buffers but cut short by the file is
    // a truncated format, not an overflow.
    const Bytes forty = BytesBuilder().bytes(pcm_format()).zeros(24).take();
    check_error(wave({{"fmt ", forty, 2000}}), WavReader::FRONTEND, WavError::TRUNCATED_FORMAT);
    check_error(wave({{"fmt ", forty, 0x10028}}), WavReader::STREAM, WavError::TRUNCATED_FORMAT);
    // The stream reader allocates the size's low word: 2 bytes for 0x10002.
    check_error(wave({{"fmt ", forty, 0x10002}}), WavReader::STREAM, WavError::FORMAT_CHUNK_TOO_LARGE);

    // The stream reader wants a RIFF WAVE as the file's first chunk.
    check_error(Bytes(4, 0), WavReader::STREAM, WavError::NOT_RIFF_WAVE);
    check_error(BytesBuilder().text("RIFF").u32(4).text("AVI ").take(), WavReader::STREAM, WavError::NOT_RIFF_WAVE);
}
