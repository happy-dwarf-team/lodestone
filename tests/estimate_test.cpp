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
    TradeEstimator e(game);

    std::vector<unsigned char> old_buffer(0x20), new_buffer(0x20);
    unsigned char* entry = entries[1].data() + 0xC0;
    at<unsigned char*>(entry, 0x60) = old_buffer.data();
    at<int>(entry, 0x34) = 500;

    const std::uint64_t before = e.state_hash();
    TradeEstimator::Snapshot saved = e.take_state();
    // What a run does: new values and a container rebuilt in a new buffer.
    at<int>(entry, 0x34) = 900;
    at<int>(nodes.data() + 0x138, 0xB0) = 7;
    at<unsigned char*>(entry, 0x60) = new_buffer.data();
    check(e.state_hash() != before, "the hash sees a changed value");
    check(e.put_back(saved), "values go back");
    check(at<int>(entry, 0x34) == 500 && at<int>(nodes.data() + 0x138, 0xB0) == 1001, "the old values");
    check(at<unsigned char*>(entry, 0x60) == new_buffer.data(), "a rebuilt container keeps its new buffer");
    check(e.state_hash() == before, "the hash ignores the container");

    // A heap pointer that changed in a field we do not know: nothing is written.
    saved = e.take_state();
    at<int>(entry, 0x34) = 901;
    at<unsigned char*>(nodes.data(), 0xA8) = new_buffer.data();
    check(!e.put_back(saved), "an unknown pointer blocks the put back");
    check(at<int>(entry, 0x34) == 901, "and nothing goes back");

    // A buffer that moved: nothing is written.
    at<unsigned char*>(nodes.data(), 0xA8) = nullptr;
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
