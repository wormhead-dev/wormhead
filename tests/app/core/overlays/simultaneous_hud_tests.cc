// SPDX-License-Identifier: GPL-3.0-or-later
#include <overlays/simultaneous_hud.hh>
#include <overlays/toast.hh>
#include <screens/match_screen.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/controls/devices/devices.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/match/frame_clock.hh>
#include <wh/game/match/match.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/protocol/session/round_messages.hh>
#include <wh/protocol/session/stream_link.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/input.hh>

#include <support/builtin_schemes_program.hh>
#include <support/captured_logs.hh>
#include <support/gpu_support.hh>
#include <support/installed_schemes.hh>
#include <support/shown_words.hh>
#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef WH_PROTOCOL_DATASET_DIR
#error "WH_PROTOCOL_DATASET_DIR must name the repository's recordings"
#endif

using wh::app::lost_turn_toast;
using wh::app::MatchScreen;
using wh::app::RoundFaultNotice;
using wh::app::SimultaneousHud;
using wh::app::Toast;
using wh::app::TurnLoss;
using wh::assets::SchemeOption;
using wh::controls::Devices;
using wh::game::FrameClock;
using wh::game::Match;
using wh::game::OnlineRound;
using wh::match_setup::OnlineChoices;
using wh::match_setup::OnlineTeam;
using wh::match_setup::test::SyntheticGame;
using wh::rmlui::PageLayer;
using wh::rmlui::UI;
using wh::ui::PointerButton;
using wh::ui::PointerButtonChanged;

namespace {

namespace lobby = wh::protocol::lobby;
namespace session = wh::protocol::session;

constexpr int UI_WIDTH = 640;
constexpr int UI_HEIGHT = 480;
constexpr std::int32_t MATCH_WIDTH = 320;
constexpr std::int32_t MATCH_HEIGHT = 240;
constexpr std::uint32_t SEED = 0x5A17;
constexpr std::int32_t LOGIC_VERSION = 500;
constexpr std::uint64_t FRAME_MS = FrameClock::FRAME_MS;
constexpr std::string_view LIBRARY_MAP = "Arena";
constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

struct HudUI {
    HudUI()
        : window(must(wh::sdl::create_window("wh-app-core-tests", UI_WIDTH, UI_HEIGHT, wh::sdl::WindowState::NORMAL,
                                             wh::sdl::WindowMode::WINDOWED)))
        , device(must(wh::sdl::create_gpu_device()))
        , swapchain(must(wh::sdl::create_swapchain(device, window)))
        , ui(must(UI::create(device, swapchain))) {
        const std::filesystem::path fonts = must(wh::sdl::base_folder()) / "fonts";
        for (const char* face : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf", "JetBrainsMono-Bold.ttf"}) {
            must(ui.load_font(fonts / face));
        }

        must(SimultaneousHud::add_model(ui));
        must(Toast::add_model(ui));
    }

    wh::sdl::Video video;
    wh::sdl::Window window;
    wh::sdl::GpuDevice device;
    wh::sdl::Swapchain swapchain;
    UI ui;
};

std::filesystem::path hud_page() { return must(wh::sdl::base_folder()) / "pages" / "simultaneous-hud.rml"; }

std::filesystem::path toast_page() { return must(wh::sdl::base_folder()) / "pages" / "toast.rml"; }

std::filesystem::path copy_hud_page(const std::filesystem::path& folder) {
    const std::filesystem::path pages = hud_page().parent_path();
    for (const char* file : {"simultaneous-hud.rml", "simultaneous-hud.rcss", "base.rcss"}) {
        std::filesystem::copy_file(pages / file, folder / file);
    }

    return folder / "simultaneous-hud.rml";
}

std::optional<std::string> hud_words(const UI& ui) {
    return wh::rmlui::test::shown_words(ui, "simultaneous-hud", "simultaneous-hud-text");
}

OnlineTeam human_team(std::uint8_t player, std::uint8_t colour, std::string_view name) {
    constexpr std::size_t PLAYER = 0x00;
    constexpr std::size_t ALLIANCE = 0x01;
    constexpr std::size_t NAME = 0x03;
    constexpr std::size_t WORMS = 0x98;
    constexpr std::size_t TAKES_PART = 0x124;

    OnlineTeam selector{};
    selector[PLAYER] = player;
    selector[ALLIANCE] = colour;
    std::ranges::transform(name, std::next(selector.begin(), NAME),
                           [](char c) { return static_cast<std::uint8_t>(c); });
    selector[WORMS] = 2;
    selector[TAKES_PART] = 1;
    return selector;
}

OnlineChoices online_choices(std::size_t peer_count, std::uint8_t local_slot, std::uint8_t turn_seconds,
                             bool simultaneous) {
    constexpr std::int32_t INTERMEDIATE = 2;

    OnlineChoices choices;
    const wh::assets::SchemeBody scheme = wh::assets::test::made_builtin_schemes().load(INTERMEDIATE);
    std::ranges::copy(scheme.bytes, choices.scheme.begin());
    choices.scheme.at(std::to_underlying(SchemeOption::HOT_SEAT_DELAY)) = 0;
    choices.scheme.at(std::to_underlying(SchemeOption::RETREAT_TIME)) = 0;
    choices.scheme.at(std::to_underlying(SchemeOption::TURN_TIME)) = turn_seconds;
    choices.builtin_scheme = -1;

    const lobby::VersionBlob blob = lobby::encode_version_info({});
    for (std::size_t row = 0; row < peer_count; ++row) {
        auto& player = choices.players.at(row);
        const std::string nick = std::format("Player{}", row);
        std::ranges::transform(nick, std::next(player.begin(), lobby::row::NICK),
                               [](char c) { return static_cast<std::uint8_t>(c); });
        std::ranges::copy(blob, std::next(player.begin(), lobby::row::BLOB));
        player.at(lobby::row::PRESENT) = 1;
    }

    for (std::size_t team = 0; team < peer_count; ++team) {
        choices.teams.at(team) =
            human_team(static_cast<std::uint8_t>(team), static_cast<std::uint8_t>(team), std::format("Team{}", team));
    }

    choices.map_name = LIBRARY_MAP;
    choices.map_flag = wh::assets::named_map_cavern(LIBRARY_MAP);
    choices.seed = SEED;
    choices.logic_version = LOGIC_VERSION;
    choices.from_wormnet = true;
    choices.local_slot = local_slot;
    choices.local_name = std::format("Player{}", local_slot);
    if (simultaneous) {
        choices.wormhead_rules =
            wh::assets::write_wormhead_rules({.turn_mode = wh::assets::WormheadTurnMode::SIMULTANEOUS,
                                              .turn_end = wh::assets::WormheadTurnEndPolicy::SETTLE})
                .value();
    }
    return choices;
}

struct StreamWire {
    session::StreamLink host_end;
    session::StreamLink client_end;

    void pump() {
        auto to_client = host_end.take_outgoing();
        if (!to_client.empty()) {
            client_end.push(to_client);
        }

        auto to_host = client_end.take_outgoing();
        if (!to_host.empty()) {
            host_end.push(to_host);
        }
    }
};

struct SimultaneousRig {
    SimultaneousRig(std::size_t peer_count, std::uint8_t turn_seconds, bool simultaneous = true)
        : wires(peer_count - 1) {
        constexpr std::size_t TABLE_SIZE = 1840;
        constexpr std::uint8_t TABLE_BYTE = 18;
        wh::testing::install_match_files(game);
        wh::testing::install_library_map(game, LIBRARY_MAP);
        game.write(wh::assets::imgholes_path(LIBRARY_MAP), std::vector<std::uint8_t>(TABLE_SIZE, TABLE_BYTE));

        const auto builtins = wh::testing::folder_builtin_schemes(game.folder().root());
        const auto bindings = wh::controls::default_bindings();
        for (std::size_t slot = 0; slot < peer_count; ++slot) {
            std::vector<session::Link*> links;
            if (slot == 0) {
                for (StreamWire& wire : wires) {
                    links.push_back(&wire.host_end);
                }
            } else {
                links.push_back(&wires.at(slot - 1).client_end);
            }

            auto match = Match::start_online(
                OnlineRound{
                    .choices = online_choices(peer_count, static_cast<std::uint8_t>(slot), turn_seconds, simultaneous),
                    .links = std::move(links),
                    .before = std::nullopt,
                    .rounds_before = 0},
                game.folder().root(), builtins, bindings);
            REQUIRE(match.has_value());
            match->set_backend(wh::game::DrawBackend::CPU);
            matches.push_back(std::make_unique<Match>(std::move(*match)));
        }
    }

    void pump() {
        for (StreamWire& wire : wires) {
            wire.pump();
        }
    }

    SyntheticGame game;
    std::vector<StreamWire> wires;
    std::vector<std::unique_ptr<Match>> matches;
};

void commit_empty(Match& match) { REQUIRE(match.submit_online_round({.team = 0, .frames = {}}).has_value()); }

void drop_wire(StreamWire& wire) {
    wire.host_end.lost();
    wire.client_end.lost();
}

}  // namespace

TEST_CASE("SimultaneousHud shows ceiling countdown, waiting text, lets clicks through and hides cleanly", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    const wh::testing::TempFolder folder("wh-simultaneous-hud");
    const std::filesystem::path page = copy_hud_page(folder.root());
    HudUI shown;
    SimultaneousHud hud(page);

    hud.follow(shown.ui, {});
    CHECK_FALSE(hud.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));

    const std::array<std::pair<std::uint64_t, std::string_view>, 6> cases{{
        {std::uint64_t{5000}, "Recording: 5s"},
        {std::uint64_t{4001}, "Recording: 5s"},
        {std::uint64_t{4000}, "Recording: 4s"},
        {std::uint64_t{1000}, "Recording: 1s"},
        {std::uint64_t{1}, "Recording: 1s"},
        {std::uint64_t{0}, "Recording: 0s"},
    }};
    for (const auto& [remaining_ms, expected] : cases) {
        hud.follow(shown.ui, {.remaining_ms = remaining_ms, .waiting = false});
        shown.ui.update({.width = UI_WIDTH, .height = UI_HEIGHT});
        CHECK(hud.shown());
        CHECK(shown.ui.shows(PageLayer::OVERLAY));
        CHECK_FALSE(shown.ui.holds_input());
        CHECK(hud_words(shown.ui) == expected);
    }

    // A recording whose clock doesn't run, as while a shot is in the air.
    hud.follow(shown.ui, {.remaining_ms = std::nullopt, .waiting = false, .recording = true});
    shown.ui.update({.width = UI_WIDTH, .height = UI_HEIGHT});
    CHECK(hud.shown());
    CHECK(hud_words(shown.ui) == SimultaneousHud::RECORDING_TEXT);

    const auto box_found = shown.ui.box("simultaneous-hud", "simultaneous-hud");
    REQUIRE(box_found.has_value());
    const wh::rmlui::PageBox box = box_found.value_or(wh::rmlui::PageBox{});
    const float click_x = static_cast<float>(box.left) + (static_cast<float>(box.width) / 2.0F);
    const float click_y = static_cast<float>(box.top) + (static_cast<float>(box.height) / 2.0F);
    CHECK_FALSE(
        shown.ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = click_x, .y = click_y}));
    CHECK_FALSE(
        shown.ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = click_x, .y = click_y}));

    // Removing the file after opening confirms repeated follow() does not re-open the page.
    std::filesystem::remove(page);
    hud.follow(shown.ui, {.remaining_ms = std::nullopt, .waiting = true});
    shown.ui.update({.width = UI_WIDTH, .height = UI_HEIGHT});
    CHECK(hud.shown());
    CHECK(hud_words(shown.ui) == SimultaneousHud::WAITING_TEXT);
    CHECK(logs.warnings().empty());

    hud.follow(shown.ui, {});
    CHECK_FALSE(hud.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    CHECK(logs.warnings().empty());
}

TEST_CASE("SimultaneousHud logs an error and stays hidden when its page fails to load", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::testing::CapturedLogs logs;
    HudUI shown;
    SimultaneousHud hud(hud_page().parent_path() / "no-such-simultaneous-hud.rml");
    hud.follow(shown.ui, {.remaining_ms = std::uint64_t{3000}, .waiting = false});
    CHECK_FALSE(hud.shown());
    CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    CHECK_FALSE(logs.warnings().empty());
}

TEST_CASE("round_fault_toast formats single, fallback and multiple peer faults clearly", "[app]") {
    using session::RoundPeerFault;

    CHECK(wh::app::round_fault_toast({}).heading.empty());

    const std::array single_cases{
        std::pair{RoundPeerFault::DISCONNECTED, "Disconnected before the round finished."},
        std::pair{RoundPeerFault::REVEAL_TIMEOUT, "Did not reveal round input in time."},
        std::pair{RoundPeerFault::HASH_MISMATCH, "Sent round input that did not match the commit."},
        std::pair{RoundPeerFault::INVALID_REVEAL, "Sent invalid round input data."},
        std::pair{RoundPeerFault::OTHER_VERSION, "Plays with another version of WORMHEAD."},
    };
    for (const auto& [fault, expected_reason] : single_cases) {
        const std::array<RoundFaultNotice, 1> notice{{{.peer = 1, .name = "Alice", .fault = fault}}};
        const Toast::Words words = wh::app::round_fault_toast(notice);
        CHECK(words.heading == "Player left the round");
        CHECK(words.name == "Alice");
        CHECK(words.reason == expected_reason);
    }

    const std::array<RoundFaultNotice, 1> unnamed{{{.peer = 2, .name = {}, .fault = RoundPeerFault::DISCONNECTED}}};
    CHECK(wh::app::round_fault_toast(unnamed).name == "Player 3");

    const std::array<RoundFaultNotice, 2> multiple{{
        {.peer = 0, .name = "Alice", .fault = RoundPeerFault::DISCONNECTED},
        {.peer = 1, .name = {}, .fault = RoundPeerFault::REVEAL_TIMEOUT},
    }};
    const Toast::Words multi_words = wh::app::round_fault_toast(multiple);
    CHECK(multi_words.heading == "Players left the round");
    CHECK(multi_words.name == "Alice (disconnected), Player 2 (timed out)");
    CHECK(multi_words.reason == "Their remaining worms were surrendered.");
}

TEST_CASE("lost_turn_toast says what became of the player's own turn", "[app]") {
    const auto left_out = lost_turn_toast({.loss = TurnLoss::LEFT_OUT});
    CHECK(left_out.heading == "Your turn was left out");
    CHECK(left_out.reason == "This machine stood still for too long, and the others went on without it.");
    const auto cut_short = lost_turn_toast({.loss = TurnLoss::CUT_SHORT, .seconds_sent = 128});
    CHECK(cut_short.heading == "Your turn was cut short");
    CHECK(cut_short.reason == "There was too much of it to send. Only its first 128 seconds count.");
    const auto not_sent = lost_turn_toast({.loss = TurnLoss::NOT_SENT});
    CHECK(not_sent.heading == "Your turn was lost");
    CHECK(not_sent.reason == "It could not be sent to the others.");
    const auto minimised = lost_turn_toast({.loss = TurnLoss::MINIMISED});
    CHECK(minimised.heading == "Your turn ended early");
    CHECK(minimised.reason == "The window was minimised for too long. What you had played until then counts.");
    const auto time_over = lost_turn_toast({.loss = TurnLoss::TIME_OVER});
    CHECK(time_over.heading == "Your turn ended early");
    CHECK(time_over.reason == "The round's time was up. What you had played until then counts.");
}

TEST_CASE("parted_toast names every player whose match has parted from this one", "[app]") {
    CHECK(wh::app::parted_toast({}).heading.empty());
    const std::array<std::string, 2> names{wh::app::player_label(0, "Alice"), wh::app::player_label(3, "")};
    const Toast::Words words = wh::app::parted_toast(names);
    CHECK(words.heading == "Out of sync");
    CHECK(words.name == "Alice, Player 4");
    CHECK(words.reason == "Their match is no longer the same as yours.");
}

TEST_CASE("simultaneous MatchScreen transitions countdown, waiting and hidden states and reports faults once per round",
          "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr wh::sdl::PixelSize SCREEN_SIZE{.width = MATCH_WIDTH, .height = MATCH_HEIGHT};
    HudUI shown;
    SimultaneousHud hud(hud_page());
    Toast toast(toast_page());

    // 3 peers so a disconnect in round 0 and another in round 1 both report faults on the host.
    SimultaneousRig rig(3, 2);
    MatchScreen host = must(MatchScreen::create(std::move(*rig.matches[0]), shown.device, FORMAT, SCREEN_SIZE, {}));
    Match* peer1 = rig.matches[1].get();
    Match* peer2 = rig.matches[2].get();
    REQUIRE(peer1->show(MATCH_WIDTH, MATCH_HEIGHT, {}));
    REQUIRE(peer2->show(MATCH_WIDTH, MATCH_HEIGHT, {}));
    CHECK(host.match().online_peer_name(1) == "Player1");
    CHECK(host.match().online_peer_name(99).empty());

    Devices host_devices;
    Devices peer1_devices;
    Devices peer2_devices;
    std::uint64_t now_ms = 0;

    // Recording phase shows countdown.
    host.advance(now_ms, host_devices);
    peer1->advance(now_ms, peer1_devices);
    peer2->advance(now_ms, peer2_devices);
    const auto remaining = host.simultaneous_round_remaining_ms();
    REQUIRE(remaining.has_value());
    CHECK(host.recording_round());
    CHECK(remaining.value_or(0) + FRAME_MS >= std::uint64_t{2000});
    hud.follow(shown.ui, {.remaining_ms = remaining, .waiting = host.waiting_for_others()});
    shown.ui.update({.width = UI_WIDTH, .height = UI_HEIGHT});
    CHECK(hud_words(shown.ui) == "Recording: 2s");
    CHECK(host.take_new_round_faults().empty());

    // Advancing past the 2s deadline submits the recorded stage and enters "Waiting for the others".
    for (int tick = 0; tick < 105 && !host.waiting_for_others(); ++tick) {
        now_ms += FRAME_MS;
        host.advance(now_ms, host_devices);
    }
    REQUIRE(host.waiting_for_others());
    CHECK_FALSE(host.recording_round());
    hud.follow(shown.ui,
               {.remaining_ms = host.simultaneous_round_remaining_ms(), .waiting = host.waiting_for_others()});
    shown.ui.update({.width = UI_WIDTH, .height = UI_HEIGHT});
    CHECK(hud_words(shown.ui) == SimultaneousHud::WAITING_TEXT);

    commit_empty(*peer1);
    commit_empty(*peer2);

    // Deliver peer 1 and peer 2 commits, then drop peer 1 during REVEALING.
    bool dropped_peer1 = false;
    bool saw_round0_fault = false;
    for (int tick = 0; tick < 500 && host.match().round_number() == 0; ++tick) {
        if (!dropped_peer1 && host.match().online_round_phase() == session::RoundPhase::REVEALING) {
            drop_wire(rig.wires[0]);
            dropped_peer1 = true;
        }
        rig.pump();
        host.advance(now_ms, host_devices);
        if (!dropped_peer1) {
            peer1->advance(now_ms, peer1_devices);
        }
        peer2->advance(now_ms, peer2_devices);
        rig.pump();
        if (host.match().playing_out()) {
            hud.follow(shown.ui,
                       {.remaining_ms = host.simultaneous_round_remaining_ms(), .waiting = host.waiting_for_others()});
            CHECK_FALSE(hud.shown());
            if (!toast.shown()) {
                CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
            }
        }

        const auto faults = host.take_new_round_faults();
        if (!faults.empty()) {
            REQUIRE_FALSE(saw_round0_fault);
            REQUIRE(faults.size() == 1);
            CHECK(faults[0].peer == 1);
            CHECK(faults[0].fault == session::RoundPeerFault::DISCONNECTED);
            const std::array<RoundFaultNotice, 1> notice{{{.peer = faults[0].peer,
                                                           .name = host.match().online_peer_name(faults[0].peer),
                                                           .fault = faults[0].fault}}};
            toast.show(shown.ui, wh::app::round_fault_toast(notice));
            shown.ui.update({.width = UI_WIDTH, .height = UI_HEIGHT});
            CHECK(toast.shown());
            CHECK(wh::rmlui::test::shown_words(shown.ui, "toast", "toast-heading") == "Player left the round");
            CHECK(wh::rmlui::test::shown_words(shown.ui, "toast", "toast-name") == "Player1");
            CHECK(wh::rmlui::test::shown_words(shown.ui, "toast", "toast-reason") ==
                  "Disconnected before the round finished.");
            saw_round0_fault = true;
        }
        now_ms += FRAME_MS;
    }

    REQUIRE(dropped_peer1);
    REQUIRE(saw_round0_fault);
    REQUIRE(host.match().round_number() == 1);
    // Round 0's fault must not fire again after round_number() advances to 1.
    CHECK_FALSE(host.match().last_round_faults().empty());
    CHECK(host.take_new_round_faults().empty());

    // Round 1: drop peer 2 during REVEALING; verify round 1 announces its fault once.
    bool dropped_peer2 = false;
    bool saw_round1_fault = false;
    for (int tick = 0; tick < 500 && host.match().round_number() == 1; ++tick) {
        if (!dropped_peer2 && host.match().online_round_phase() == session::RoundPhase::COMMITTING &&
            !peer2->online_round_submitted()) {
            commit_empty(*peer2);
        }
        if (!dropped_peer2 && host.match().online_round_phase() == session::RoundPhase::REVEALING) {
            drop_wire(rig.wires[1]);
            dropped_peer2 = true;
        }
        rig.pump();
        host.advance(now_ms, host_devices);
        peer2->advance(now_ms, peer2_devices);
        rig.pump();
        const auto faults = host.take_new_round_faults();
        if (!faults.empty()) {
            REQUIRE_FALSE(saw_round1_fault);
            REQUIRE(faults.size() == 1);
            CHECK(faults[0].peer == 2);
            CHECK(faults[0].fault == session::RoundPeerFault::DISCONNECTED);
            saw_round1_fault = true;
        }
        now_ms += FRAME_MS;
    }

    REQUIRE(dropped_peer2);
    REQUIRE(saw_round1_fault);
    CHECK(host.take_new_round_faults().empty());
}

TEST_CASE("a clean simultaneous round after a faulted round does not repeat the earlier fault", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const wh::gpu::testing::GPU gpu = wh::gpu::testing::make_gpu();
    constexpr wh::sdl::PixelSize SCREEN_SIZE{.width = MATCH_WIDTH, .height = MATCH_HEIGHT};
    SimultaneousRig rig(3, 1);
    MatchScreen host = must(MatchScreen::create(std::move(*rig.matches[0]), gpu.device, FORMAT, SCREEN_SIZE, {}));
    Match* peer1 = rig.matches[1].get();
    Match* peer2 = rig.matches[2].get();
    REQUIRE(peer1->show(MATCH_WIDTH, MATCH_HEIGHT, {}));
    REQUIRE(peer2->show(MATCH_WIDTH, MATCH_HEIGHT, {}));

    Devices host_devices;
    Devices peer1_devices;
    Devices peer2_devices;
    std::uint64_t now_ms = 0;

    bool dropped_peer1 = false;
    std::size_t round0_announcements = 0;
    for (int tick = 0; tick < 500 && host.match().round_number() == 0; ++tick) {
        if (!dropped_peer1 && host.match().online_round_phase() == session::RoundPhase::COMMITTING) {
            if (!peer1->online_round_submitted()) {
                commit_empty(*peer1);
            }
            if (!peer2->online_round_submitted()) {
                commit_empty(*peer2);
            }
        }
        if (!dropped_peer1 && host.match().online_round_phase() == session::RoundPhase::REVEALING) {
            drop_wire(rig.wires[0]);
            dropped_peer1 = true;
        }
        rig.pump();
        host.advance(now_ms, host_devices);
        peer1->advance(now_ms, peer1_devices);
        peer2->advance(now_ms, peer2_devices);
        rig.pump();
        if (!host.take_new_round_faults().empty()) {
            ++round0_announcements;
        }
        now_ms += FRAME_MS;
    }

    REQUIRE(host.match().round_number() == 1);
    CHECK(round0_announcements == 1);

    // Round 1 completes cleanly with peer 2 still connected.
    std::size_t round1_announcements = 0;
    for (int tick = 0; tick < 500 && host.match().round_number() == 1; ++tick) {
        if (host.match().online_round_phase() == session::RoundPhase::COMMITTING && !peer2->online_round_submitted()) {
            commit_empty(*peer2);
        }
        rig.pump();
        host.advance(now_ms, host_devices);
        peer2->advance(now_ms, peer2_devices);
        rig.pump();
        if (!host.take_new_round_faults().empty()) {
            ++round1_announcements;
        }
        now_ms += FRAME_MS;
    }

    CHECK(host.match().round_number() == 2);
    CHECK(host.match().last_round_faults().empty());
    CHECK(round1_announcements == 0);
}

TEST_CASE("standard WA 3.8.1 online, offline and replay matches show no simultaneous HUD or faults", "[app]") {
    if (!wh::sdl::gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr wh::sdl::PixelSize SCREEN_SIZE{.width = MATCH_WIDTH, .height = MATCH_HEIGHT};
    HudUI shown;
    SimultaneousHud hud(hud_page());
    Devices devices;

    const auto check_hidden = [&](MatchScreen& screen) {
        CHECK_FALSE(screen.match().simultaneous());
        CHECK_FALSE(screen.simultaneous_round_remaining_ms().has_value());
        CHECK_FALSE(screen.waiting_for_others());
        CHECK(screen.take_new_round_faults().empty());
        CHECK_FALSE(screen.match().last_round_faults_round().has_value());
        hud.follow(shown.ui,
                   {.remaining_ms = screen.simultaneous_round_remaining_ms(), .waiting = screen.waiting_for_others()});
        CHECK_FALSE(hud.shown());
        CHECK_FALSE(shown.ui.shows(PageLayer::OVERLAY));
    };

    // Standard WA 3.8.1 online match (no WORMHEAD rules).
    SimultaneousRig standard_online(2, 15, false);
    MatchScreen online_screen =
        must(MatchScreen::create(std::move(*standard_online.matches[0]), shown.device, FORMAT, SCREEN_SIZE, {}));
    online_screen.advance(0, devices);
    check_hidden(online_screen);

    // Offline match.
    const auto builtins = wh::testing::folder_builtin_schemes(standard_online.game.folder().root());
    wh::game::MatchTeams teams;
    wh::assets::Team team_a;
    team_a.name = wh::assets::make_team_name("Team A");
    wh::assets::Team team_b;
    team_b.name = wh::assets::make_team_name("Team B");
    REQUIRE(teams.add(team_a, std::int8_t{0}));
    REQUIRE(teams.add(team_b, std::int8_t{1}));
    wh::game::MatchScheme scheme;
    scheme.read_builtin(builtins);
    auto offline =
        Match::start({.scheme = scheme, .teams = teams, .map = wh::game::seeded_map(SEED), .rolling_seed = SEED},
                     standard_online.game.folder().root(), builtins, wh::controls::default_bindings());
    REQUIRE(offline.has_value());
    offline->set_backend(wh::game::DrawBackend::CPU);
    MatchScreen offline_screen = must(MatchScreen::create(std::move(*offline), shown.device, FORMAT, SCREEN_SIZE, {}));
    offline_screen.advance(0, devices);
    check_hidden(offline_screen);

    // Replay match.
    auto replay = Match::load(WH_PROTOCOL_DATASET_DIR "/offline-500-short.WAgame", standard_online.game.folder().root(),
                              builtins, wh::controls::default_bindings());
    REQUIRE(replay.has_value());
    replay->set_backend(wh::game::DrawBackend::CPU);
    MatchScreen replay_screen = must(MatchScreen::create(std::move(*replay), shown.device, FORMAT, SCREEN_SIZE, {}));
    replay_screen.advance(0, devices);
    check_hidden(replay_screen);
}
