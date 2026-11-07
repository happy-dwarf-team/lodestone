// The trade graph as Lodestone sees it: no game addresses, so the tests run
// without the game. Node ids are the game's node indices; an edge keeps the
// direction the game's data gave it and a flag that says it is turned.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace lodestone {

struct Edge {
    int from = 0;  // the direction in the game's data
    int to = 0;
    bool turned = false;
    int changed_month = -1000000;  // long ago: a link never changed has no cooldown
};

struct Rule {
    double flip_ratio = 1.5;    // turn at pull(from) >= flip_ratio * pull(to)
    double revert_ratio = 1.2;  // turn back at pull(from) < revert_ratio * pull(to)
    int cooldown_months = 24;
    int max_flipped = 8;
    int max_changes_per_month = 1;
    std::int64_t min_value = 1000;  // in the game's 1/1000: below this a node has no say
};

// Lets links turn at most once per game month. The trade manager's monthly
// update is a plain function that other code may call too, for example to
// estimate a month's trade, so a call is not a new month. The game's own call
// still reads the date of the month that ends, so a session starts the gate
// one month before its start month: that month's update is still ahead.
class MonthGate {
public:
    explicit MonthGate(int last_open_month) : last_(last_open_month) {}

    // True the first time it sees a month after the last one it opened.
    bool open(int month) {
        if (month <= last_) return false;
        last_ = month;
        return true;
    }

private:
    int last_;
};

class Graph {
public:
    explicit Graph(int nodes) : nodes_(nodes), data_out_(static_cast<std::size_t>(nodes), 0) {}

    int add_edge(int from, int to);

    int nodes() const { return nodes_; }
    const std::vector<Edge>& edges() const { return edges_; }
    int turned_count() const;

    // The links `node` has in the game's data.
    int data_links(int node) const { return data_out_[static_cast<std::size_t>(node)]; }

    int tail(int edge) const;
    int head(int edge) const;

    // The ids of the edges leaving `node`, in the one order that depends only
    // on the set of turned edges: its links from the data in their order, then
    // the links turned toward it by edge id. A save stores merchants' steering
    // as an index into this order, so a load has to rebuild the same order.
    std::vector<int> outgoing(int node) const;

    // True if the edges in their current directions have no cycle. The game
    // recurses over the links without a guard: a cycle overflows its stack.
    bool acyclic() const;

    // True if changing `edge` keeps the graph sound: no cycle, no node that has
    // links in the data ends up with none, and an end of the data stays an end.
    // The last rule keeps saves loadable without Lodestone: without links the
    // game has nothing a merchant at such a node could steer down.
    bool can_change(int edge) const;

    void set_turned(int edge, bool turned, int month);

    // The edges to change this month, in the order to change them. `pull` has
    // one value per node, the game's numbers. Each returned change was checked
    // against the ones before it. With `enabled` false it returns every turned
    // edge: that is the off switch, so neither cooldown nor limit applies.
    std::vector<int> plan(std::span<const std::int64_t> pull, const Rule& rule, int month, bool enabled) const;

    // The turned edges a save implies. `pushes` lists (from, to) for what each
    // node received in the last month: the game writes those lines for every
    // link, also at value 0, so a save says which way each link pointed.
    void restore_from_pushes(std::span<const std::pair<int, int>> pushes);

private:
    bool has_edge_between(int a, int b, int except) const;

    int nodes_;
    std::vector<int> data_out_;  // links each node has in the data
    std::vector<Edge> edges_;
};

}  // namespace lodestone
