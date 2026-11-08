// The estimate's paying step on a node built in memory, without the game.
// Exit code 0 means all held. The offsets are the ones game_estimate.cpp uses.
#include "game_estimate.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace lodestone;

namespace {

int g_failures = 0;
int g_modifier_calls = 0;
std::vector<void*> g_freed;  // list heads the stand-in for the game's clear was given

// The game's monthly clear of an entry, as far as the lists go: it frees them.
void clear_entry(void* entry) {
    auto* e = static_cast<unsigned char*>(entry);
    for (std::size_t list : {0x60, 0x78}) {
        if (void* head = *reinterpret_cast<void**>(e + list)) g_freed.push_back(head);
        std::memset(e + list, 0, 0x18);
    }
}

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++g_failures;
    }
}

template <class T> T& at(unsigned char* base, std::size_t offset) { return *reinterpret_cast<T*>(base + offset); }

unsigned long long tag(int country) { return (1ull << 56) | (static_cast<unsigned long long>(country) << 32); }

int* modifier(void*, int* out, unsigned long long) {
    ++g_modifier_calls;
    *out = 1200;  // 20% trade efficiency
    return out;
}

const int kPirates = 1;
const int kSpoilsShare = 500;

struct Node {
    std::vector<unsigned char> node = std::vector<unsigned char>(0x138);
    std::vector<unsigned char> powers = std::vector<unsigned char>(3 * 0xC0);
    unsigned char* power(int i) { return powers.data() + i * 0xC0; }

    Node() {
        at<int>(node.data(), 0xD0) = 1;  // a collector
        at<unsigned char*>(node.data(), 0x18) = powers.data();
        at<int>(node.data(), 0x24) = 3;
        at<int>(node.data(), 0xB0) = 10000;  // 10 ducats to share out
        at<int>(node.data(), 0xE8) = 400;    // privateer power in the node
        at<unsigned long long>(power(0), 0x10) = tag(0);
        at<int>(power(0), 0x2C) = 600;
        at<unsigned long long>(power(1), 0x10) = tag(kPirates);
        at<int>(power(1), 0x2C) = 400;
        at<unsigned long long>(power(2), 0x10) = tag(2);
        at<int>(power(2), 0x20) = 400;  // all the privateer power
    }
};

TradeEstimator estimator() {
    EstimateAddresses game;
    game.value_modifier = &modifier;
    game.pirates = &kPirates;
    game.spoils_share = &kSpoilsShare;
    return TradeEstimator(game);
}

void pays_like_the_game() {
    Node n;
    g_modifier_calls = 0;
    estimator().income_without_payouts(n.node.data());
    check(at<int>(n.power(0), 0x38) == 6000, "total = value to share out x share");
    check(at<int>(n.power(0), 0x34) == 7200, "income = total x efficiency");
    check(at<int>(n.power(1), 0x34) == 4800, "the pirates' income");
    check(at<int>(n.power(2), 0x38) == 0 && at<int>(n.power(2), 0x34) == 0, "no share, no income");
    check(g_modifier_calls == 2, "efficiency only for a country with a total");
    check(at<int>(n.power(2), 0x24) == 2400, "spoils = pirates' income x power share x spoils share");
    check(at<int>(n.power(0), 0x24) == 0, "no privateer power, no spoils");
}

void no_collector_no_pay() {
    Node n;
    at<int>(n.node.data(), 0xD0) = 0;
    estimator().income_without_payouts(n.node.data());
    check(at<int>(n.power(0), 0x34) == 0, "a node nobody collects in pays nothing");
}

void empty_entry_untouched() {
    Node n;
    at<unsigned long long>(n.power(2), 0x10) = 0;  // no country
    at<int>(n.power(2), 0x24) = 7;
    estimator().income_without_payouts(n.node.data());
    check(at<int>(n.power(2), 0x24) == 7, "an entry with no country keeps its values");
}

}  // namespace

namespace lodestone {

// The snapshot and its put back on a game state built in memory.
struct TradeEstimatorProbe {
    static void run();
};

void TradeEstimatorProbe::run() {
    // game state -> trade manager at +0x40 -> two nodes, each with two country entries.
    std::vector<unsigned char> state(0x100);
    std::vector<unsigned char> nodes(2 * 0x138);
    std::vector<std::vector<unsigned char>> entries(2, std::vector<unsigned char>(2 * 0xC0));
    void* root = state.data();
    at<unsigned char*>(state.data(), 0x40 + 0x18) = nodes.data();
    at<int>(state.data(), 0x40 + 0x24) = 2;
    for (int i = 0; i < 2; ++i) {
        unsigned char* node = nodes.data() + i * 0x138;
        at<unsigned char*>(node, 0x18) = entries[i].data();
        at<int>(node, 0x24) = 2;
        at<int>(node, 0xB0) = 1000 + i;
    }
    EstimateAddresses game;
    game.root = &root;
    game.manager = 0x40;
    game.entry_clear = &clear_entry;
    TradeEstimator e(game);

    // A list element: 0xC bytes of value, previous, next, deleted flag.
    auto element = [](std::vector<unsigned char>& memory, int value, unsigned char* next) {
        memory.assign(0x28, 0);
        at<int>(memory.data(), 0x8) = value;
        at<unsigned char*>(memory.data(), 0x18) = next;
        return memory.data();
    };
    std::vector<unsigned char> old_second, old_first, new_second, new_first;
    unsigned char* entry = entries[1].data() + 0xC0;
    at<unsigned char*>(entry, 0x60) = element(old_first, 11, element(old_second, 12, nullptr));
    at<int>(entry, 0x34) = 500;
    // A vector of a node: begin, end, capacity end.
    std::vector<unsigned char> old_items{1, 2, 3}, new_items(8, 9);
    unsigned char* node0 = nodes.data();
    at<unsigned char*>(node0, 0x70) = old_items.data();
    at<unsigned char*>(node0, 0x78) = old_items.data() + 3;
    at<unsigned char*>(node0, 0x80) = old_items.data() + 3;

    const std::uint64_t before = e.state_hash();
    TradeEstimator::Snapshot saved = e.take_state();
    // What a run does: new values, a list built again of new elements, a
    // vector filled again in a new buffer.
    at<int>(entry, 0x34) = 900;
    at<int>(nodes.data() + 0x138, 0xB0) = 7;
    unsigned char* first = element(new_first, 21, element(new_second, 22, nullptr));
    at<unsigned char*>(entry, 0x60) = first;
    at<unsigned char*>(node0, 0x70) = new_items.data();
    at<unsigned char*>(node0, 0x78) = new_items.data() + 5;
    at<unsigned char*>(node0, 0x80) = new_items.data() + 8;
    check(e.state_hash() != before, "the hash sees a changed value");
    check(e.put_back(saved), "values go back");
    check(e.put_back_containers(saved) == 0, "and every container's contents");
    check(at<int>(entry, 0x34) == 500 && at<int>(nodes.data() + 0x138, 0xB0) == 1001, "the old values");
    check(at<unsigned char*>(entry, 0x60) == first, "a list keeps its new elements");
    check(at<int>(first, 0x8) == 11 && at<int>(new_second.data(), 0x8) == 12, "with the old values in them");
    check(at<unsigned char*>(node0, 0x70) == new_items.data() && at<unsigned char*>(node0, 0x78) == new_items.data() + 3,
          "a vector keeps its new buffer, with the old length");
    check(new_items[0] == 1 && new_items[2] == 3, "and the old contents");
    check(e.state_hash() == before, "the hash is as before");

    // A list of another length is not ours to change: it stays as the runs left it.
    saved = e.take_state();
    std::vector<unsigned char> lone;
    at<unsigned char*>(entry, 0x60) = element(lone, 31, nullptr);
    check(e.put_back(saved), "values go back");
    check(e.put_back_containers(saved) == 1, "a list of another length stays");
    check(at<int>(lone.data(), 0x8) == 31, "untouched");
    at<unsigned char*>(entry, 0x60) = first;
    // A vector too small for the old contents stays too.
    saved = e.take_state();
    std::vector<unsigned char> small(2, 0);
    at<unsigned char*>(node0, 0x70) = small.data();
    at<unsigned char*>(node0, 0x78) = small.data() + 1;
    at<unsigned char*>(node0, 0x80) = small.data() + 2;
    check(e.put_back(saved) && e.put_back_containers(saved) == 1, "a vector too small stays");
    check(at<unsigned char*>(node0, 0x78) == small.data() + 1, "with its own length");
    at<unsigned char*>(node0, 0x70) = nullptr;
    at<unsigned char*>(node0, 0x78) = nullptr;
    at<unsigned char*>(node0, 0x80) = nullptr;

    // The transfer lists: out of the entries for the runs, then back, and the
    // lists the runs built go to the game's clear.
    {
        std::vector<unsigned char> run_list;
        const unsigned char* kept = at<unsigned char*>(entry, 0x60);
        auto lists = e.take_lists();
        check(lists.size() == 1 && at<unsigned char*>(entry, 0x60) == nullptr, "the lists are out of the entry for the runs");
        at<unsigned char*>(entry, 0x60) = element(run_list, 41, nullptr);
        g_freed.clear();
        e.give_back_lists(lists, true);
        check(at<unsigned char*>(entry, 0x60) == kept, "the old list is back");
        check(g_freed.size() == 1 && g_freed[0] == run_list.data(), "the runs' list is freed by the game");
        lists = e.take_lists();
        at<unsigned char*>(entry, 0x60) = element(run_list, 42, nullptr);
        g_freed.clear();
        e.give_back_lists(lists, false);
        check(at<unsigned char*>(entry, 0x60) == run_list.data(), "without a put back the runs' list stays");
        check(g_freed.size() == 1 && g_freed[0] == kept, "and the old one is freed");
        at<unsigned char*>(entry, 0x60) = first;  // the test's own list again
    }

    // Two ints that read like a heap address are still values: they go back.
    saved = e.take_state();
    const std::uint64_t pair_before = at<std::uint64_t>(entry, 0x28);
    at<std::uint64_t>(entry, 0x28) = reinterpret_cast<std::uintptr_t>(nodes.data()) + 0x40;
    check(e.put_back(saved), "a value slot never blocks, whatever it holds");
    check(at<std::uint64_t>(entry, 0x28) == pair_before, "and it goes back");

    // A pointer that changed in a field we do not know: nothing is written.
    saved = e.take_state();
    at<int>(entry, 0x34) = 901;
    at<unsigned char*>(nodes.data(), 0xA8) = new_items.data();
    check(!e.put_back(saved), "an unknown pointer blocks the put back");
    check(at<int>(entry, 0x34) == 901, "and nothing goes back");

    // The manager's arrays the update fills again in the same buffers: gun counts
    // per node and downstream flags per country and node.
    at<unsigned char*>(nodes.data(), 0xA8) = nullptr;
    std::vector<int> guns{3, 0};
    std::vector<unsigned char> flags(21, 0);  // not a multiple of 8
    flags[20] = 1;
    at<int*>(state.data(), 0x40 + 0x48) = guns.data();
    at<int>(state.data(), 0x40 + 0x54) = 2;
    for (std::size_t field : {0x88, 0x90, 0x98}) at<unsigned char*>(state.data(), 0x40 + field) = flags.data();
    at<int>(state.data(), 0x40 + 0xA0) = static_cast<int>(flags.size());
    const std::uint64_t with_manager = e.state_hash();
    saved = e.take_state();
    guns[1] = 5;
    flags[20] = 0;
    unsigned char* near_nodes = nodes.data() + 8;  // bytes that read like a heap pointer
    std::memcpy(flags.data() + 8, &near_nodes, sizeof near_nodes);
    check(e.state_hash() != with_manager, "the hash sees the manager's arrays");
    check(e.put_back(saved), "flag bytes are values, not pointers");
    check(guns[1] == 0 && flags[20] == 1 && flags[8] == 0, "the manager's arrays go back, the last byte too");
    check(e.state_hash() == with_manager, "and hash as before");
    at<int*>(state.data(), 0x40 + 0x48) = nullptr;
    for (std::size_t field : {0x88, 0x90, 0x98}) at<unsigned char*>(state.data(), 0x40 + field) = nullptr;

    // A buffer that moved: nothing is written.
    saved = e.take_state();
    std::vector<unsigned char> moved(entries[0]);
    at<unsigned char*>(nodes.data(), 0x18) = moved.data();
    check(!e.put_back(saved), "a moved buffer blocks the put back");
}

}  // namespace lodestone

int main() {
    lodestone::TradeEstimatorProbe::run();
    pays_like_the_game();
    no_collector_no_pay();
    empty_entry_untouched();
    if (g_failures == 0) std::printf("all estimate checks held\n");
    return g_failures == 0 ? 0 : 1;
}
