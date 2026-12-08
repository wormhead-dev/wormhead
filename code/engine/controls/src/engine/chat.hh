// SPDX-License-Identifier: GPL-3.0-or-later
// The chat line's editing and sending: the entry line's own operations and the
// chat's commands.
#pragma once

#include <commands/produce_context.hh>
#include <engine/engine_keys.hh>

#include <wh/controls/engine/chat_line.hh>

#include <cstdint>
#include <string_view>

namespace wh::controls {

// The entry line's own operations, each true when it changed the line. Insert
// one character at the cursor, the line full at its capacity; the line is never
// measured, as in WA.exe.
bool insert_character(ChatLine& chat, std::uint8_t character, const ChatHost* host);
// The text from the first shown character to the cursor fits the line.
void scroll_to_cursor(ChatLine& chat, const ChatHost* host);
bool backspace(ChatLine& chat);
bool delete_forward(ChatLine& chat);
bool word_left(ChatLine& chat);
bool word_right(ChatLine& chat, const ChatHost* host);
bool delete_word(ChatLine& chat);
bool backspace_word(ChatLine& chat);
// The line emptied, then the text up to the capacity or a NUL.
void set_text(ChatLine& chat, std::string_view text);

// The typed line sent: command 15 or one of the chat's own commands; false when
// it reported an error and the line stays.
bool send_line(ProduceContext& context, ChatLine& chat, std::string_view line);

// The open line's frame: the typed characters, the editing and target keys,
// Return's sending, and the line's closing.
void chat_frame(ProduceContext& context, const EngineFrame& frame, EngineInput& engine);

}  // namespace wh::controls
