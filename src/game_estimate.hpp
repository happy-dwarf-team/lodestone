// Income estimates for the fleet mission lists. A port of "Accurate Trade
// Estimates" from europagiga by guge (MIT, https://gitlab.com/gugepingping/europagiga);
// see LICENSE and docs/game-trade.md. Every game offset it needs is in
// game_estimate.cpp or symbols.toml.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lodestone {

// Addresses that come from symbols.toml, resolved when the plugin loads.
struct EstimateAddresses {
    void** root = nullptr;      // global: the game state
    std::size_t manager = 0;    // game state -> trade manager
    std::size_t date = 0;       // game state -> today's date
    void (*monthly)(void* manager) = nullptr;  // the game's entry, through every hook on it
    int* (*value_modifier)(void* node, int* out, unsigned long long tag) = nullptr;
    void* (*unit_from_handle)(void* handle) = nullptr;
    // The monthly clear of a country entry: it frees the entry's transfer lists
    // with the game's own allocator.
    void (*entry_clear)(void* entry) = nullptr;
    const int* pirates = nullptr;       // the pirates' country index
    const int* spoils_share = nullptr;  // privateers' share of the pirates' money, 1/1000
};

// The game's tooltip for a row of the Protect Trade and Privateer lists asks
// the node what the player would earn with more power there, and the node
// answers from itself alone. TradeEstimator answers instead with the player's
// whole monthly trade income and privateer spoils without and with the fleet,
// from two runs of the game's own monthly trade update:
//   1. the fleet carries a stand-in mission to the hovered node, so the update
//      counts it there as it counts a real fleet;
//   2. the fleet as it is, last, so the trade state is what a recompute today
//      leaves.
// During both runs no income is paid, no opinion changes and no text goes on
// the map: income_without_payouts replaces the step that pays.
// Everything runs on the main thread, in the game's tooltip code.
class TradeEstimator {
public:
    explicit TradeEstimator(const EstimateAddresses& game);

    // The row the game builds a tooltip for, or null. Only a row gives the fleet.
    void set_row(void* row) { row_ = row; }
    void* row() const { return row_; }

    // True while one of our runs of the monthly update is on this thread.
    bool running() const;

    // Income now and with the fleet at `node`, in 1/1000 ducats a month, for the
    // country of `tag`. False if the row has no fleet or a run failed; the game's
    // own estimate should answer then.
    bool estimate(void* node, unsigned long long tag, int& before, int& after);

    // The node's paying step without its side effects. For our runs only.
    void income_without_payouts(void* node);

    // A new session: no estimate of the old one is valid.
    void clear() { cache_.clear(); }

    static int node_index(const void* node);

    // A hash of the values in the trade state the update writes: the node
    // array, each node's country entries, steering shares and received values,
    // the manager's per-node gun counts and per-country downstream flags, and
    // the contents, not the addresses, of the containers the update fills again. Equal before and after an
    // estimate when the estimate leaves the values as it found them.
    std::uint64_t state_hash() const;
    // Whether the last estimate put the state back as it found it. Without that
    // the state is what the last run, the fleet as it is, left.
    bool restored() const { return restored_; }
    std::uint64_t hash_after_runs() const { return hash_after_runs_; }
    double last_ms() const { return last_ms_; }
    bool last_cached() const { return last_cached_; }
    bool privateer() const { return last_kind_ == 2; }
    // What the runs changed in the state's values: offsets in a node and in a country
    // entry, and bytes in the vectors.
    const std::string& last_diff() const { return last_diff_; }

    // The kinds of container the update empties and fills again.
    static constexpr int kVector = 0;
    static constexpr int kList = 1;

private:
    friend struct TradeEstimatorProbe;  // tests/estimate_test.cpp

    struct Cached {
        std::uintptr_t fleet;
        const void* node;
        int kind;
        int day;
        int before;
        int after;
    };

    bool run(long long& income);

    struct Snapshot {
        std::vector<std::pair<std::uintptr_t, std::size_t>> regions;
        std::vector<unsigned char> bytes;
        struct Container {
            std::uintptr_t header;
            int kind;
            std::size_t offset;  // into contents
            std::size_t length;
        };
        std::vector<Container> containers;
        std::vector<unsigned char> contents;
    };
    // Every container the update fills again: where its header is, and its kind.
    std::vector<std::pair<std::uintptr_t, int>> containers() const;
    // The country entries' transfer lists. The update frees them and builds them
    // again, so for the runs they are taken out of the entries, as they are, and
    // after the runs either they go back and the lists the runs built are freed,
    // or (`old` false) they are freed and the runs' lists stay.
    struct Lists {
        std::uintptr_t entry;
        unsigned char headers[0x30];
    };
    std::vector<std::uintptr_t> entries() const;
    std::vector<Lists> take_lists();
    void give_back_lists(const std::vector<Lists>& saved, bool old);
    bool free_lists(const unsigned char* headers) const;
    // How many containers kept the contents the runs left.
    int put_back_containers(const Snapshot& snapshot);
    // Each region's stride: a node, a country entry, an incoming value, or 1 for
    // plain values that hold no pointer.
    std::vector<std::pair<std::uintptr_t, std::size_t>> state_regions(std::vector<std::size_t>* strides = nullptr) const;
    Snapshot take_state() const;
    bool put_back(const Snapshot& snapshot);

    EstimateAddresses game_;
    void* row_ = nullptr;
    bool running_ = false;
    unsigned long thread_ = 0;
    int country_ = -1;
    long long income_ = 0;
    std::vector<Cached> cache_;
    double last_ms_ = 0;
    bool last_cached_ = false;
    int last_kind_ = 0;
    bool restored_ = false;
    std::uint64_t hash_after_runs_ = 0;
    std::string last_diff_;
};

}  // namespace lodestone
