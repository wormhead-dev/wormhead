// SPDX-License-Identifier: GPL-3.0-or-later
// Everything the match tells its observer (match_observer.hh): values only,
// told once, where WA.exe does it. Most are the messages themselves, as their
// senders send them; a frontend reads the match's state after step() returns.
#pragma once

#include <wh/sim/events/camera.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/events/land_edit.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/events/local_request.hh>
#include <wh/sim/events/replay_requested.hh>
#include <wh/sim/events/session_drain.hh>
#include <wh/sim/events/shown_only.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/events/weapon_chosen.hh>
#include <wh/sim/messages/crate_collected.hh>
#include <wh/sim/messages/earthquake.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/messages/health_drop.hh>
#include <wh/sim/messages/health_lost.hh>
#include <wh/sim/messages/rain.hh>
#include <wh/sim/messages/set_wind_target.hh>
#include <wh/sim/messages/signal.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/messages/weapon_put_away.hh>
#include <wh/sim/messages/weapon_used.hh>

#include <type_traits>
#include <variant>

namespace wh::sim {

using MatchEvent =
    std::variant<ExplosionEffects, LineQueued, HealthLost, WeaponUsed, WeaponPutAway, TurnStarts, TurnStarted, TurnEnds,
                 RetreatStarts, RetreatEnds, WormDone, WormFree, TurnOver, Surrender, Timeout, SetWindTarget, WaterRise,
                 HealthDrop, SuddenDeath, Flash, Rain, Earthquake, RoundOver, ShowDamage, Celebrate, WormDied,
                 CratePinged, CursorTaken, CursorReleased, CursorPlaced, CursorTurned, CursorKeptInView,
                 LocalRequestTaken, WeaponChosen, CrateCollected, SoundQueued, SoundStarted, SoundHeld, SoundLevelSet,
                 SoundStopped, SoundSlotReleased, MusicTurnStarted, MusicTrackLooped, PanelKeptOut, CratesShown,
                 CratesShownUpdated, LandCut, LandImaged, ZoneCut, CameraFocusReset, CameraHold, DetonateQueued,
                 EmbersThrown, SmokeThrown, ParticlesShed, DustPuffed, ImpactPuffed, RainPuffed, TargetSparkled,
                 TrailLeft, SparkThrown, CaseEjected, ShotSpun, BubbleReleased, DamageFigureRises, FireSmoked,
                 PlacementSparkled, StrikePuffed, FlameSparked, ChipThrown, DudSmoked, ReplayRequested, SessionDrain>;

static_assert(std::is_trivially_copyable_v<MatchEvent>, "events are values: nothing points back into the match");

namespace detail {
template <typename T, typename Variant>
inline constexpr bool ALTERNATIVE_OF = false;
template <typename T, typename... Alternatives>
inline constexpr bool ALTERNATIVE_OF<T, std::variant<Alternatives...>> = (std::is_same_v<T, Alternatives> || ...);
}  // namespace detail

// Whether T is one of the events: a message of this type tells the observer
// as it is sent (match/send.hh).
template <typename T>
inline constexpr bool IS_MATCH_EVENT = detail::ALTERNATIVE_OF<T, MatchEvent>;

}  // namespace wh::sim
