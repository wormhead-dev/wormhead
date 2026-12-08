// SPDX-License-Identifier: GPL-3.0-or-later
// The rules a match takes from the oldest
// participant. Each rule follows one pattern: from some logic version on it is
// fixed; below it, it follows the first participant's build (or, when that build
// is too new to say, the majority of the participants whose builds do), and a
// played recording takes the local participant's build instead. Every build
// comparison is signed unless a rule says otherwise. The reaction marks
// the participant's message builds into are compiled where they are read
// (manager/reaction_marks.hh). The 0x1980-byte checksum log allocated
// for the pre-33 glyph mode is a buffer the match fills later; its count starts
// at -1 here.
#include <wh/sim/setup/participant_rules.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::sim::setup {

namespace {

// Signed 32-bit builds, compared as WA.exe compares them.
using Build = std::int32_t;

// The participants the block counts. A block names at most 13; WA.exe would
// read past the records for a larger count.
std::span<const Participant> participants_of(const SettingsBlock& settings) {
    const auto count = std::min<std::size_t>(settings.participant_count, settings.participants.size());
    return std::span(settings.participants).first(count);
}

// A build in [low, low + span), as WA.exe tests it: build - low compared
// unsigned with span.
constexpr bool in_window(Build build, std::uint32_t low, std::uint32_t span) {
    return static_cast<std::uint32_t>(build) - low < span;
}

// What a rule asks of the participants.
struct Peers {
    std::span<const Participant> all;
    // Every record, counted or not: a played recording's local participant
    // indexes them all (read signed, unchecked).
    std::span<const Participant, 13> records;
    bool playback = false;  // Settings SettingsBlock::plays_recording
    std::int8_t local = 0;           // SettingsBlock::local_participant
    Build recording_build = 0;       // SettingsBlock::build
    Rules rules{0};  // SettingsBlock::logic_version

    [[nodiscard]] bool any() const { return !all.empty(); }

    [[nodiscard]] const Participant& first() const { return all.front(); }

    // The local participant of a played recording, whose index is not
    // negative. A block names at most 13; WA.exe would read past the records
    // for a larger index.
    [[nodiscard]] const Participant& local_participant() const {
        return records[std::min<std::size_t>(static_cast<std::size_t>(local), records.size() - 1)];
    }

    // The local participant's build, or the recording's when it has none.
    [[nodiscard]] Build local_or_recording_build() const {
        return local < 0 ? recording_build : local_participant().build;
    }
};

Peers peers_of(const SettingsBlock& settings) {
    return {.all = participants_of(settings),
            .records = settings.participants,
            .playback = settings.plays_recording != 0,
            .local = settings.local_participant,
            .recording_build = settings.build,
            .rules = Rules{settings.logic_version}};
}

// A rule the participants vote on: the builds that have a say, and their
// answer.
struct Vote {
    bool (*has_say)(const Participant&);
    bool (*answer)(const Participant&);
};

// The first participant's answer when it has a say; otherwise the majority
// answer of those that have (more yes than no, counted unsigned: setnbe).
bool oldest_answer(const Peers& peers, Vote vote) {
    if (vote.has_say(peers.first())) {
        return vote.answer(peers.first());
    }

    std::uint32_t yes = 0;
    std::uint32_t no = 0;

    for (const Participant& participant : peers.all) {
        if (!vote.has_say(participant)) {
            continue;
        }

        if (vote.answer(participant)) {
            ++yes;
        } else {
            ++no;
        }
    }

    return yes > no;
}

// A played recording's override: the local participant's answer when it has
// a say, `without_local` when the recording has no local participant, and
// the rule's own answer otherwise.
bool local_answer(const Peers& peers, bool value, bool without_local, Vote vote) {
    if (!peers.playback) {
        return value;
    }

    if (peers.local < 0) {
        return without_local;
    }

    const Participant& local = peers.local_participant();
    return vote.has_say(local) ? vote.answer(local) : value;
}

// The votes, each named after its builds.
bool below_304(const Participant& participant) { return participant.build < 304; }

bool is_build_58(const Participant& participant) { return participant.build == 58; }

// WA.exe's test is `build ^ 1 < 369`, signed.
bool odd_below_369(const Participant& participant) { return (participant.build ^ 1) < 369; }

bool built_or_engine_from_minus_1(const Participant& participant) {
    return participant.build >= 0 || participant.engine_version >= -1;
}

bool below_370(const Participant& participant) { return participant.build < 370; }

bool from_6_or_engine_52(const Participant& participant) {
    return participant.build >= 6 || participant.engine_version >= 52;
}

bool below_547(const Participant& participant) { return participant.build < 547; }

bool from_507(const Participant& participant) { return participant.build >= 507; }

bool below_560(const Participant& participant) { return participant.build < 560; }

bool from_314(const Participant& participant) { return participant.build >= 314; }

bool below_1003(const Participant& participant) { return participant.build < 1003; }

bool built_or_engine_from_minus_2(const Participant& participant) {
    return participant.build >= 0 || participant.engine_version >= -2;
}

// A played recording's override for the rules that take the recording's build
// when there is no local participant: from `low` up to `high` the rule holds,
// below `low` it does not, and from `high` it keeps the rule's own answer.
bool local_window(const Peers& peers, bool value, Build low, Build high) {
    if (!peers.playback) {
        return value;
    }

    const Build build = peers.local_or_recording_build();
    if (build < low) {
        return false;
    }

    return build < high ? true : value;
}

// Per participant, a build from 57 to 72 (unsigned).
void classify_builds_57_to_72(const Peers& peers, MatchSetup& setup) {
    for (std::size_t index = 0; index < peers.all.size(); ++index) {
        setup.participant_builds_57_to_72[index] = in_window(peers.all[index].build, 57, 16) ? 1 : 0;
    }
}

// The block's peer flag, from logic 72, while player 0 owns no team.
// WA.exe reads player 0's count from the match's data, which the roster
// builder has just
// counted from the same records.
bool no_checksum_resync(const SettingsBlock& settings) {
    if (settings.standard_participants == 0 || !Rules{settings.logic_version}.checksum_resync_flag()) {
        return false;
    }

    const auto teams = std::min<std::size_t>(settings.team_count, settings.roster.size());
    return std::ranges::none_of(std::span(settings.roster).first(teams),
                                [](const RosterRecord& record) { return record.player == 0; });
}

// WA.exe 3.6.22's glyph numbers from logic 33 to 42;
// below 33 a played recording whose local participant has no build keeps a
// log of its checksums instead.
void classify_checksum_glyphs(const Peers& peers, MatchSetup& setup) {
    if (peers.rules.checksum_glyphs_by_version()) {
        setup.checksum_glyph_mode =
            peers.rules.checksum_glyphs_current() ? ChecksumGlyphs::CURRENT : ChecksumGlyphs::WA_3_6_22;
        return;
    }

    const bool logs_checksums =
        peers.playback && peers.any() && (peers.local < 0 || peers.local_participant().build < 0);
    setup.checksum_glyph_mode = logs_checksums ? ChecksumGlyphs::LOGGED : ChecksumGlyphs::CURRENT;

    if (logs_checksums) {
        setup.checksum_log_count = -1;
    }
}

// Stored as MatchSetup::loose_worm_order.
bool loose_worm_order(const Peers& peers) {
    if (peers.rules.worm_order_loose_for_all()) {
        return true;
    }

    if (!peers.any()) {
        return false;
    }

    return local_window(peers, peers.first().build >= 68, 68, 144);
}

// Stored as MatchSetup::standings_weigh_health.
bool standings_weigh_health(const Peers& peers) {
    if (peers.rules.standings_weigh_health_for_all()) {
        return true;
    }

    if (!peers.any()) {
        return peers.rules.standings_weigh_health_unvoted() && (!peers.playback || peers.recording_build >= 121);
    }

    return local_window(peers, peers.first().build >= 121, 121, 137);
}

// Stored as MatchSetup::step_notifies_turn and checks_command_sizes.
void classify_turn_control(const Peers& peers, MatchSetup& setup) {
    bool step_notifies = false;

    if (peers.any() && !peers.rules.turn_step_notifies_for_none()) {
        step_notifies = local_window(peers, in_window(peers.first().build, 109, 0x1D), 109, 138);
    }

    setup.step_notifies_turn = step_notifies ? 1 : 0;
    const bool checks = !peers.playback || !peers.any() || peers.local_or_recording_build() >= 104;
    setup.checks_command_sizes = checks ? 1 : 0;
}

// Stored as MatchSetup::withholds_a_sheep.
bool withholds_a_sheep(const Peers& peers) {
    if (peers.rules.sheep_withheld_for_all()) {
        return true;
    }

    if (!peers.rules.sheep_withheld_by_vote()) {
        return false;
    }

    if (!peers.any()) {
        return !peers.playback || peers.recording_build >= 180;
    }

    return local_window(peers, peers.first().build >= 180, 180, 183);
}

// With participants both below 217 and from 217 to 221, the first
// decides; otherwise any from 217 to 221 does.
bool announce_events(const Peers& peers) {
    if (!peers.any()) {
        return in_window(peers.recording_build, 217, 5);
    }

    std::uint32_t older = 0;
    std::uint32_t window = 0;

    for (const Participant& participant : peers.all) {
        if (participant.build < 217) {
            ++older;
        } else if (participant.build < 222) {
            ++window;
        }
    }

    const bool value = older != 0 && window != 0 ? in_window(peers.first().build, 217, 5) : window != 0;
    return local_window(peers, value, 217, 222);
}

// The participants below build 222 vote by their message set: 3 for,
// -1 abstains, any other against; from 222 to 254 against.
bool plural_speech(const Peers& peers) {
    if (!peers.any()) {
        return false;
    }

    std::uint32_t against = 0;
    std::uint32_t in_favour = 0;

    for (const Participant& participant : peers.all) {
        if (participant.build >= 255) {
            continue;
        }

        if (participant.build >= 222 || (participant.message_set != 3 && participant.message_set != -1)) {
            ++against;
        } else if (participant.message_set == 3) {
            ++in_favour;
        }
    }

    const Participant& first = peers.first();
    bool value = false;
    if (first.build >= 255) {
        value = in_favour > against;
    } else if (first.build < 222) {
        value = first.message_set == 3 || (first.message_set == -1 && in_favour > against);
    }

    if (peers.playback && peers.local >= 0) {
        const Participant& local = peers.local_participant();
        if (local.build < 222 && local.message_set != -1) {
            value = local.message_set == 3;
        }
    }

    return value;
}

// Stored as MatchSetup::mirrored_scatter.
bool mirrored_scatter(const Peers& peers) {
    if (peers.rules.scatter_mirrored_for_none()) {
        return false;
    }

    if (!peers.any()) {
        return peers.rules.scatter_mirrored_unvoted();
    }

    const Vote vote{.has_say = below_304, .answer = is_build_58};
    return local_answer(peers, oldest_answer(peers, vote), false, vote);
}

// Stored as MatchSetup::team_state_rule.
bool team_state_rule(const Peers& peers) {
    if (peers.rules.team_state_rule_for_none()) {
        return false;
    }

    if (peers.rules.team_state_rule_for_all()) {
        return true;
    }

    if (!peers.any()) {
        return peers.playback && (peers.recording_build ^ 1) < 369;
    }

    const Vote vote{.has_say = odd_below_369, .answer = built_or_engine_from_minus_1};
    return local_answer(peers, oldest_answer(peers, vote), true, vote);
}

// Stored as MatchSetup::cluster_drop_keeps_countdown.
bool cluster_drop_keeps_countdown(const Peers& peers, std::uint32_t header_format) {
    if (peers.rules.cluster_countdown_for_none()) {
        return false;
    }

    if (peers.rules.cluster_countdown_for_all()) {
        return true;
    }

    if (!peers.any()) {
        return header_format == 15 || in_window(peers.recording_build, 6, 0x16C);
    }

    const Vote vote{.has_say = below_370, .answer = from_6_or_engine_52};
    return local_answer(peers, oldest_answer(peers, vote), false, vote);
}

// The reaction texts. Below build 222 a participant
// names its message set (0..8, unsigned); the set most of them name wins, the
// first to reach the lead keeping it on a tie (byte counters).
void classify_team_names(const Peers& peers, MatchSetup& setup) {
    setup.message_set = 7;

    if (peers.rules.team_names_plain_for_all()) {
        setup.plain_team_names = 1;
        return;
    }

    if (!peers.any()) {
        const bool plain = peers.rules.team_names_plain_unvoted() && (!peers.playback || peers.recording_build >= 222);
        setup.plain_team_names = plain ? 1 : 0;
        return;
    }

    const auto names_set = [](const Participant& participant) {
        return static_cast<std::uint32_t>(participant.message_set) < 9;
    };
    const Participant& first = peers.first();
    if (first.build < 533) {
        setup.plain_team_names = first.build >= 222 ? 1 : 0;

        if (names_set(first)) {
            setup.message_set = static_cast<std::uint8_t>(first.message_set);
        }
    } else {
        std::uint32_t newer = 0;
        std::uint32_t older = 0;
        std::array<std::uint8_t, 9> votes{};
        std::uint8_t lead = 0;

        for (const Participant& participant : peers.all) {
            if (participant.build < 533) {
                if (participant.build >= 222) {
                    ++newer;
                } else {
                    ++older;
                }
            }

            if (participant.build >= 222 || !names_set(participant)) {
                continue;
            }

            const auto set = static_cast<std::size_t>(participant.message_set);
            ++votes[set];

            if (lead < votes[set]) {
                lead = votes[set];
                setup.message_set = static_cast<std::uint8_t>(set);
            }
        }

        setup.plain_team_names = newer >= older ? 1 : 0;
    }

    if (!peers.playback) {
        return;
    }

    if (peers.local < 0) {
        setup.plain_team_names = 0;
        return;
    }

    const Participant& local = peers.local_participant();
    if (local.build >= 533) {
        return;
    }

    setup.plain_team_names = local.build >= 222 ? 1 : 0;

    if (names_set(local)) {
        setup.message_set = static_cast<std::uint8_t>(local.message_set);
    }
}

// The string table cache's flag, which shortens a '!' team's
// reaction marks: below logic version 168 it follows builds 51..152 and 375 up
// (of those below 533; where the first is newer, the majority of the
// participants of message set 8), and a played recording without participants
// holds it below build 153.
bool short_reaction_marks(const Peers& peers) {
    if (peers.rules.reaction_marks_short_for_none()) {
        return false;
    }

    if (!peers.any()) {
        return peers.playback && peers.recording_build < 153;
    }

    const auto answer = [](Build build) { return build >= 375 || in_window(build, 51, 0x66); };
    bool value = false;

    if (peers.first().build < 533) {
        value = answer(peers.first().build);
    } else {
        std::uint32_t yes = 0;
        std::uint32_t no = 0;

        for (const Participant& participant : peers.all) {
            if (participant.message_set != 8 || participant.build >= 533) {
                continue;
            }

            if (answer(participant.build)) {
                ++yes;
            } else {
                ++no;
            }
        }

        value = yes > no;
    }

    if (!peers.playback) {
        return value;
    }

    if (peers.local < 0) {
        return false;
    }

    const Build local = peers.local_participant().build;
    return local < 533 ? answer(local) : value;
}

// Stored as MatchSetup::pickups_after_damage.
bool pickups_after_damage(const Peers& peers) {
    if (peers.rules.pickups_after_damage_for_none()) {
        return false;
    }

    if (!peers.any()) {
        return peers.playback && in_window(peers.recording_build, 507, 0x28);
    }

    const Vote vote{.has_say = below_547, .answer = from_507};
    return local_answer(peers, oldest_answer(peers, vote), false, vote);
}

// The logic versions below 343 whose entry in g_LogicVersionTimerModeTable (a
// byte per version) lies in 7..11, the test; from 343 the rule below never
// changes the value, and below 0 WA.exe reads the zero bytes before the table.
constexpr std::array<std::int32_t, 36> TIMER_MODE_VERSIONS{
    36,  63,  73,  86,  96,  102, 108, 115, 122, 138, 145, 154, 162, 183, 190, 197, 204, 211,
    218, 225, 232, 239, 246, 253, 260, 267, 274, 281, 288, 295, 302, 309, 316, 323, 330, 337,
};

// SettingsBlock::control_rules, one less for some older peers.
std::uint8_t control_rules(const SettingsBlock& settings, const Peers& peers) {
    const std::uint8_t rules = settings.control_rules;
    if (std::ranges::find(TIMER_MODE_VERSIONS, peers.rules.logic_version()) == TIMER_MODE_VERSIONS.end()) {
        return rules;
    }

    // WA.exe asks no peer from logic 343; no marked version is.
    bool older = false;

    if (!peers.any()) {
        older = peers.playback && in_window(peers.recording_build, 314, 0xF6);
    } else {
        const Vote vote{.has_say = below_560, .answer = from_314};
        older = local_answer(peers, oldest_answer(peers, vote), false, vote);
    }

    return static_cast<std::uint8_t>(rules - (older ? 1 : 0));
}

// Below logic 364, the one participant below build 583 that is
// not the first, unless a second one is; or the first alone when it is; a played
// recording marks its local participant instead.
void mark_old_participant(const Peers& peers, MatchSetup& setup) {
    auto& marks = setup.participant_below_build_583;
    marks.fill(0);

    if (peers.rules.old_participant_unmarked()) {
        return;
    }

    if (!peers.any()) {
        marks[0] = peers.playback && peers.recording_build < 583 ? 1 : 0;
        return;
    }

    marks[0] = peers.first().build < 583 ? 1 : 0;

    if (marks[0] == 0) {
        std::size_t marked = 0;

        for (std::size_t index = 1; index < peers.all.size(); ++index) {
            if (peers.all[index].build >= 583) {
                continue;
            }

            if (marked != 0) {
                marks[marked] = 0;
                break;
            }

            marked = index;
            marks[index] = 1;
        }
    }

    if (peers.playback && peers.local >= 0 && peers.local_participant().build < 583) {
        marks.fill(0);
        marks[static_cast<std::size_t>(peers.local)] = 1;
    }
}

// Stored as MatchSetup::snapshot_rule.
bool snapshot_rule(const Peers& peers) {
    if (peers.rules.snapshot_rule_for_none()) {
        return false;
    }

    if (peers.rules.snapshot_rule_for_all()) {
        return true;
    }

    if (!peers.any()) {
        return peers.playback && peers.recording_build < 1003;
    }

    const Vote vote{.has_say = below_1003, .answer = built_or_engine_from_minus_2};
    const bool value = oldest_answer(peers, vote);
    // Without a local participant the rule keeps its own answer.
    return local_answer(peers, value, value, vote);
}

// The build families of snapshot_layout: 0 from 902, and the eras before.
std::int32_t build_family(Build build) {
    if (build >= 902) {
        return 0;
    }

    if (build >= 255) {
        return 8;
    }

    if (build >= 104) {
        return 7;
    }

    if (build >= 98) {
        return 6;
    }

    if (build >= 95) {
        return 5;
    }

    if (build >= 28) {
        return 4;
    }

    if (build >= 26) {
        return 3;
    }

    return build >= 0 ? 2 : 1;
}

// The family of the oldest participants. When the first participant's
// build is from 902, each counts for its family (from 962 for none, -1), the largest
// family wins (the higher family on a tie), and the rule is 0 when the families from
// 902 outnumber it while 902..961 alone at least matches it.
std::uint8_t snapshot_layout(const Peers& peers) {
    if (peers.rules.snapshot_layout_newest()) {
        return 0;
    }

    if (!peers.any()) {
        return static_cast<std::uint8_t>(build_family(peers.recording_build));
    }

    std::int32_t layout = 0;
    bool newer_outnumber = false;

    if (peers.first().build < 902) {
        layout = build_family(peers.first().build);
    } else {
        std::uint32_t newest = 0;  // from 962
        std::array<std::uint32_t, 9> families{};
        std::uint32_t lead = 0;

        for (const Participant& participant : peers.all) {
            if (participant.build >= 962) {
                ++newest;
                continue;
            }

            const std::int32_t family = build_family(participant.build);
            const std::uint32_t count = ++families[static_cast<std::size_t>(family)];
            if (family > 0 && (lead < count || (lead == count && layout < family))) {
                lead = count;
                layout = family;
            }
        }

        newer_outnumber = families[0] + newest > lead;

        if (newer_outnumber && families[0] >= lead) {
            layout = 0;
        }
    }

    if (peers.playback) {
        if (peers.local < 0) {
            return 1;
        }

        const Build local = peers.local_participant().build;
        if (local < 902) {
            layout = build_family(local);
        } else if (local < 962 && newer_outnumber) {
            layout = 0;
        }
    }

    return static_cast<std::uint8_t>(layout);
}

std::uint8_t flag(bool value) { return value ? 1 : 0; }

}  // namespace

void classify_participants(const SettingsBlock& settings, MatchSetup& setup) {
    const Peers peers = peers_of(settings);
    classify_builds_57_to_72(peers, setup);
    setup.no_checksum_resync = flag(no_checksum_resync(settings));
    classify_checksum_glyphs(peers, setup);
    setup.loose_worm_order = flag(loose_worm_order(peers));
    setup.standings_weigh_health = flag(standings_weigh_health(peers));
    classify_turn_control(peers, setup);
    setup.withholds_a_sheep = flag(withholds_a_sheep(peers));
    setup.announce_events = flag(announce_events(peers));
    setup.plural_speech = flag(plural_speech(peers));
    setup.mirrored_scatter = flag(mirrored_scatter(peers));
    setup.team_state_rule = flag(team_state_rule(peers));
    setup.cluster_drop_keeps_countdown = flag(cluster_drop_keeps_countdown(peers, settings.header_format));
    classify_team_names(peers, setup);
    setup.short_reaction_marks = flag(short_reaction_marks(peers));
    setup.pickups_after_damage = flag(pickups_after_damage(peers));
    setup.control_rules = control_rules(settings, peers);
    mark_old_participant(peers, setup);
    setup.snapshot_rule = flag(snapshot_rule(peers));
    setup.snapshot_layout = snapshot_layout(peers);
}

}  // namespace wh::sim::setup
