// The trade graph's rules, without the game. Exit code 0 means all held.
#include "model.hpp"

#include <array>
#include <cstdio>
#include <span>

using namespace lodestone;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++g_failures;
    }
}

// 0 -> 1 -> 3, 0 -> 2 -> 3: a diamond with its only end at 3.
Graph diamond() {
    Graph g(4);
    g.add_edge(0, 1);
    g.add_edge(1, 3);
    g.add_edge(0, 2);
    g.add_edge(2, 3);
    return g;
}

// The diamond's middle nodes have a second way out, and 3 is no longer the end.
Graph wide_diamond() {
    Graph g(5);
    g.add_edge(0, 1);
    g.add_edge(1, 3);
    g.add_edge(0, 2);
    g.add_edge(2, 3);
    g.add_edge(3, 4);
    return g;
}

void turns_toward_the_richer_end() {
    Graph g = diamond();
    const std::array<std::int64_t, 4> pull{1000, 2000, 1000, 1000};
    const auto changes = g.plan(pull, Rule{}, 0, true);
    // 1 -> 3 has 2.0 and is the only candidate: 1 would lose its only link, so nothing turns.
    check(changes.empty(), "a node never loses its only link");
    const std::array<std::int64_t, 4> rich{3000, 1000, 1000, 1000};
    const auto first = g.plan(rich, Rule{}, 0, true);
    check(first.size() == 1 && first[0] == 0, "0 -> 1 turns: 0 keeps 0 -> 2");
}

void no_cycles() {
    Graph ring(3);
    ring.add_edge(0, 1);
    ring.add_edge(1, 2);
    const int closing = ring.add_edge(0, 2);
    check(!ring.can_change(closing), "2 -> 0 would close the ring 0 -> 1 -> 2 -> 0");
}

void keeps_every_node_with_links_linked() {
    Graph g(3);
    g.add_edge(0, 1);
    const int only = g.add_edge(1, 2);
    check(!g.can_change(only), "node 1 would lose its only link");
}

void an_end_stays_an_end() {
    Graph g(3);
    g.add_edge(0, 1);
    const int to_end = g.add_edge(0, 2);
    g.add_edge(1, 2);
    check(!g.can_change(to_end), "the end 2 would gain a link");
}

void a_month_of_changes_stays_acyclic() {
    Graph g(4);
    g.add_edge(0, 1);
    g.add_edge(1, 2);
    g.add_edge(0, 2);
    g.add_edge(1, 3);
    g.add_edge(2, 3);
    const std::array<std::int64_t, 4> pull{9000, 3000, 1000, 1000};
    Rule rule;
    rule.max_changes_per_month = 8;
    rule.max_flipped = 8;
    const auto changes = g.plan(pull, rule, 0, true);
    check(!changes.empty(), "something turns");
    for (const int change : changes) g.set_turned(change, !g.edges()[static_cast<std::size_t>(change)].turned, 0);
    check(g.acyclic(), "all of a month's changes together keep the graph acyclic");
}

void hysteresis_and_cooldown() {
    Graph g = diamond();
    g.set_turned(0, true, 0);  // 1 -> 0
    const std::array<std::int64_t, 4> still{1300, 1000, 1000, 1000};
    check(g.plan(still, Rule{}, 100, true).empty(), "1.3 is between the two ratios: nothing changes");
    const std::array<std::int64_t, 4> calm{1000, 1000, 1000, 1000};
    check(g.plan(calm, Rule{}, 10, true).empty(), "the cooldown holds a recently changed link");
    const auto back = g.plan(calm, Rule{}, 100, true);
    check(back.size() == 1 && back[0] == 0, "below the lower ratio the link goes back");
}

void a_nearly_empty_node_has_no_say() {
    Graph g = diamond();
    const std::array<std::int64_t, 4> pull{1000, 100, 1000, 1000};
    check(g.plan(pull, Rule{}, 0, true).empty(), "a ratio of 10 means nothing against a value of 0.1");
}

void a_turned_link_goes_back_when_its_rich_end_dies() {
    Graph g = diamond();
    g.set_turned(0, true, 0);
    const std::array<std::int64_t, 4> pull{0, 1000, 1000, 1000};
    const auto back = g.plan(pull, Rule{}, 100, true);
    check(back.size() == 1 && back[0] == 0, "a value of 0 is below any ratio");
}

// Two links that may turn on their own: 0 -> 1 and 2 -> 3, each richer at the
// tail. 4 is the end, and 0 and 2 keep their link to it.
Graph two_chains() {
    Graph g(5);
    g.add_edge(0, 1);
    g.add_edge(1, 4);
    g.add_edge(0, 4);
    g.add_edge(2, 3);
    g.add_edge(3, 4);
    g.add_edge(2, 4);
    return g;
}

// What the monthly hook does on one call.
int one_call(Graph& g, MonthGate& gate, std::span<const std::int64_t> pull, int month) {
    if (!gate.open(month)) return 0;
    const auto changes = g.plan(pull, Rule{}, month, true);
    for (const int change : changes) g.set_turned(change, !g.edges()[static_cast<std::size_t>(change)].turned, month);
    return static_cast<int>(changes.size());
}

void links_turn_once_a_month() {
    const std::array<std::int64_t, 5> pull{3000, 1000, 3000, 1000, 1000};
    Graph g = two_chains();
    MonthGate gate(9);  // a session that starts in month 10
    check(one_call(g, gate, pull, 9) == 0, "a month the gate opened stays closed");
    check(one_call(g, gate, pull, 10) == 1, "the first call of a month turns a link");
    check(one_call(g, gate, pull, 10) == 0, "a second call in the same month turns nothing");
    check(g.turned_count() == 1, "one link a month, however often the update runs");
    check(one_call(g, gate, pull, 11) == 1, "the next month turns the other link");
    check(one_call(g, gate, pull, 10) == 0, "an earlier month does not open the gate");

    Graph free = two_chains();
    for (int call = 0; call < 2; ++call) {
        for (const int change : free.plan(pull, Rule{}, 10, true)) free.set_turned(change, true, 10);
    }
    check(free.turned_count() == 2, "without the gate the limit holds per call only");
}

void limit_of_turned_links() {
    Graph g = diamond();
    Rule rule;
    rule.max_flipped = 0;
    const std::array<std::int64_t, 4> pull{3000, 1000, 1000, 1000};
    check(g.plan(pull, rule, 0, true).empty(), "no link turns past the limit");
}

void off_switch_returns_every_link() {
    Graph g = diamond();
    g.set_turned(1, true, 99);
    g.set_turned(0, true, 99);
    const std::array<std::int64_t, 4> pull{1, 1, 1, 1};
    check(g.plan(pull, Rule{}, 100, false).size() == 2, "off returns all turned links, cooldown or not");
}

void outgoing_order_depends_only_on_the_set() {
    Graph a = wide_diamond();
    a.set_turned(3, true, 0);  // 3 -> 2
    a.set_turned(1, true, 0);  // 3 -> 1
    Graph b = wide_diamond();
    b.set_turned(1, true, 5);
    b.set_turned(3, true, 7);
    check(a.outgoing(3) == b.outgoing(3), "the order of the turns does not show");
    check(a.outgoing(3) == std::vector<int>({4, 1, 3}), "the data's links first, then turned ones by edge id");
}

void restores_from_a_save() {
    Graph g = diamond();
    const std::array<std::pair<int, int>, 4> pushes{{{0, 1}, {3, 1}, {0, 2}, {2, 3}}};
    g.restore_from_pushes(pushes);
    check(!g.edges()[0].turned && g.edges()[1].turned, "3 pushing to 1 means 1 -> 3 is turned");
    check(g.turned_count() == 1, "the others keep their direction");
}

}  // namespace

int main() {
    turns_toward_the_richer_end();
    no_cycles();
    keeps_every_node_with_links_linked();
    an_end_stays_an_end();
    a_month_of_changes_stays_acyclic();
    hysteresis_and_cooldown();
    a_nearly_empty_node_has_no_say();
    a_turned_link_goes_back_when_its_rich_end_dies();
    links_turn_once_a_month();
    limit_of_turned_links();
    off_switch_returns_every_link();
    outgoing_order_depends_only_on_the_set();
    restores_from_a_save();
    if (g_failures == 0) std::puts("all checks held");
    return g_failures == 0 ? 0 : 1;
}
