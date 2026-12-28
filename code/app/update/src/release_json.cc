// SPDX-License-Identifier: GPL-3.0-or-later
#include <release_json.hh>

#include <release_version.hh>

#include <cstdint>
#include <format>
#include <optional>
#include <simdjson.h>
#include <string>
#include <string_view>

namespace wh::update {

namespace {

// Walks GitHub's answer once, keeping only the top-level `tag_name` string;
// any duplicate of that key is refused as ambiguous.
class TagVisitor {
public:
    explicit TagVisitor(std::string_view wanted) : wanted_(wanted) {}

    simdjson::error_code on_object_start() {
        if (depth_ == 0) {
            root_object_ = true;
        }
        ++depth_;
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_object_end(std::uint32_t) {
        --depth_;
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_array_start() {
        ++depth_;
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_array_end(std::uint32_t) {
        --depth_;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_key(std::string_view key) {
        if (depth_ == 1 && key == wanted_) {
            if (seen_) {
                return simdjson::TAPE_ERROR;
            }
            seen_ = true;
            waiting_ = true;
        } else if (depth_ == 1) {
            waiting_ = false;
        }
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_string(std::string_view value) {
        if (waiting_) {
            found_ = std::string(value);
            waiting_ = false;
        }
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_int64(std::int64_t, const char*) {
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_uint64(std::uint64_t, const char*) {
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_double(double, const char*) {
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_bool(bool) {
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    simdjson::error_code on_null() {
        waiting_ = false;
        return simdjson::SUCCESS;
    }

    [[nodiscard]] bool root_object() const { return root_object_; }

    [[nodiscard]] const std::optional<std::string>& found() const { return found_; }

private:
    std::string_view wanted_;
    int depth_ = 0;
    bool root_object_ = false;
    bool seen_ = false;
    bool waiting_ = false;
    std::optional<std::string> found_;
};

}  // namespace

std::optional<std::string> json_top_level_string(std::string_view json, std::string_view key) {
    simdjson::ondemand::parser parser;
    simdjson::padded_string padded(json);
    TagVisitor visitor(key);
    if (parser.visit(padded, visitor) != simdjson::SUCCESS || !visitor.root_object()) {
        return std::nullopt;
    }
    return visitor.found();
}

std::optional<std::string> latest_release_tag(std::string_view json) {
    const std::optional<std::string> tag = json_top_level_string(json, "tag_name");
    if (!tag || tag->size() < 2 || tag->front() != 'v') {
        return std::nullopt;
    }
    const std::optional<ReleaseVersion> version = release_version(*tag);
    if (!version) {
        return std::nullopt;
    }
    return std::format("{}.{}.{}", version->major, version->minor, version->patch);
}

}  // namespace wh::update
