// SPDX-License-Identifier: GPL-3.0-or-later
// The order the game's sort leaves a list in: a quicksort that takes the
// median of the first, middle and last elements as its pivot, sorts runs of
// eight or fewer by moving the largest to the end again and again, and keeps
// a list of pending ranges, always going on with the smaller side. It is not
// stable, so the order it leaves equal elements in is part of the game's
// behaviour (the render queue draws records with equal keys in that order, a
// worm searches the points around it in that order), and std::sort cannot
// stand in.
#pragma once

#include <array>
#include <cstddef>
#include <limits>
#include <span>
#include <utility>

namespace wh::math {

namespace sort_detail {

// Partitions of this many elements or fewer go to sort_short_run.
inline constexpr std::ptrdiff_t SHORT_RUN = 8;

// The swap does nothing when both are the same element.
template <typename T>
constexpr void swap_at(std::span<T> items, std::ptrdiff_t a, std::ptrdiff_t b) {
    if (a != b) {
        std::swap(items[static_cast<std::size_t>(a)], items[static_cast<std::size_t>(b)]);
    }
}

// The short sort moves the largest of first..last to last, then the largest
// of what is left to the place before it, and so on. The first of several
// equal largest elements is the one moved.
template <typename T, typename Compare>
constexpr void sort_short_run(std::span<T> items, std::ptrdiff_t first, std::ptrdiff_t last, const Compare& compare) {
    const auto at = [&](std::ptrdiff_t index) -> const T& { return items[static_cast<std::size_t>(index)]; };

    while (last > first) {
        std::ptrdiff_t largest = first;

        for (std::ptrdiff_t probe = first + 1; probe <= last; ++probe) {
            if (compare(at(probe), at(largest)) > 0) {
                largest = probe;
            }
        }

        swap_at(items, largest, last);
        --last;
    }
}

}  // namespace sort_detail

// Sorts `items` in the game's order. `compare(a, b)` returns an int below,
// at or above zero, as a comparator for C's qsort does.
template <typename T, typename Compare>
constexpr void game_sort(std::span<T> items, const Compare& compare) {
    using sort_detail::SHORT_RUN;
    using sort_detail::sort_short_run;
    using sort_detail::swap_at;

    if (items.size() < 2) {
        return;
    }

    const auto at = [&](std::ptrdiff_t index) -> const T& { return items[static_cast<std::size_t>(index)]; };

    // Going on with the smaller side bounds the pending ranges by log2 of
    // the count, so a pointer's width of entries is enough for any span.
    constexpr std::size_t PENDING_SIZE = std::numeric_limits<std::size_t>::digits;
    std::array<std::ptrdiff_t, PENDING_SIZE> pending_firsts{};
    std::array<std::ptrdiff_t, PENDING_SIZE> pending_lasts{};
    std::size_t pending = 0;

    std::ptrdiff_t first = 0;
    std::ptrdiff_t last = static_cast<std::ptrdiff_t>(items.size()) - 1;

    for (;;) {
        const std::ptrdiff_t size = last - first + 1;
        bool continued = false;
        if (size <= SHORT_RUN) {
            sort_short_run(items, first, last, compare);
        } else {
            std::ptrdiff_t pivot = first + (size / 2);
            if (compare(at(first), at(pivot)) > 0) {
                swap_at(items, first, pivot);
            }

            if (compare(at(first), at(last)) > 0) {
                swap_at(items, first, last);
            }

            if (compare(at(pivot), at(last)) > 0) {
                swap_at(items, pivot, last);
            }

            std::ptrdiff_t rising = first;
            std::ptrdiff_t falling = last;

            for (;;) {
                // The second scan starts past the pivot once the first has
                // reached it: the pivot's own place is never compared.
                if (pivot > rising) {
                    do {
                        ++rising;
                    } while (rising < pivot && compare(at(rising), at(pivot)) <= 0);
                }

                if (pivot <= rising) {
                    do {
                        ++rising;
                    } while (rising <= last && compare(at(rising), at(pivot)) <= 0);
                }

                do {
                    --falling;
                } while (falling > pivot && compare(at(falling), at(pivot)) > 0);

                if (falling < rising) {
                    break;
                }

                swap_at(items, rising, falling);

                // The pivot moved: follow it.
                if (pivot == falling) {
                    pivot = rising;
                }
            }

            // Skip the run of elements equal to the pivot below the split.
            // `falling` is above the pivot here: it never passes the pivot
            // while partitioning, and the pivot is never where `rising` stops.
            ++falling;

            do {
                --falling;
            } while (falling > pivot && compare(at(falling), at(pivot)) == 0);

            if (pivot >= falling) {
                do {
                    --falling;
                } while (falling > first && compare(at(falling), at(pivot)) == 0);
            }

            // Keep the larger side for later, continue with the smaller.
            if (falling - first >= last - rising) {
                if (first < falling) {
                    pending_firsts[pending] = first;
                    pending_lasts[pending] = falling;
                    ++pending;
                }

                if (rising < last) {
                    first = rising;
                    continued = true;
                }
            } else {
                // The pivot is never at `first`, so falling - first >= 0 and
                // this side is never empty.
                pending_firsts[pending] = rising;
                pending_lasts[pending] = last;
                ++pending;

                if (first < falling) {
                    last = falling;
                    continued = true;
                }
            }
        }

        if (continued) {
            continue;
        }

        if (pending == 0) {
            return;
        }

        --pending;
        first = pending_firsts[pending];
        last = pending_lasts[pending];
    }
}

}  // namespace wh::math
