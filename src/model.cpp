#include "model.hpp"

#include <algorithm>

namespace lodestone {

int Graph::add_edge(int from, int to) {
    edges_.push_back(Edge{from, to});
    ++data_out_.at(static_cast<std::size_t>(from));
    return static_cast<int>(edges_.size()) - 1;
}

int Graph::turned_count() const {
    return static_cast<int>(std::count_if(edges_.begin(), edges_.end(), [](const Edge& e) { return e.turned; }));
}

int Graph::tail(int edge) const {
    const Edge& e = edges_[static_cast<std::size_t>(edge)];
    return e.turned ? e.to : e.from;
}

int Graph::head(int edge) const {
    const Edge& e = edges_[static_cast<std::size_t>(edge)];
    return e.turned ? e.from : e.to;
}

std::vector<int> Graph::outgoing(int node) const {
    std::vector<int> out;
    for (std::size_t i = 0; i < edges_.size(); ++i)
        if (!edges_[i].turned && edges_[i].from == node) out.push_back(static_cast<int>(i));
    for (std::size_t i = 0; i < edges_.size(); ++i)
        if (edges_[i].turned && edges_[i].to == node) out.push_back(static_cast<int>(i));
    return out;
}

bool Graph::acyclic() const {
    std::vector<int> incoming(static_cast<std::size_t>(nodes_), 0);
    for (std::size_t i = 0; i < edges_.size(); ++i) ++incoming[static_cast<std::size_t>(head(static_cast<int>(i)))];
    std::vector<int> ready;
    for (int n = 0; n < nodes_; ++n)
        if (incoming[static_cast<std::size_t>(n)] == 0) ready.push_back(n);
    int seen = 0;
    while (!ready.empty()) {
        const int n = ready.back();
        ready.pop_back();
        ++seen;
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            const int e = static_cast<int>(i);
            if (tail(e) != n) continue;
            if (--incoming[static_cast<std::size_t>(head(e))] == 0) ready.push_back(head(e));
        }
    }
    return seen == nodes_;
}

bool Graph::has_edge_between(int a, int b, int except) const {
    for (std::size_t i = 0; i < edges_.size(); ++i) {
        if (static_cast<int>(i) == except) continue;
        const Edge& e = edges_[i];
        if ((e.from == a && e.to == b) || (e.from == b && e.to == a)) return true;
    }
    return false;
}

bool Graph::can_change(int edge) const {
    const Edge& e = edges_[static_cast<std::size_t>(edge)];
    if (has_edge_between(e.from, e.to, edge)) return false;
    const int t = tail(edge);
    if (outgoing(t).size() == 1 && data_out_[static_cast<std::size_t>(t)] > 0) return false;
    if (data_out_[static_cast<std::size_t>(head(edge))] == 0) return false;
    Graph copy = *this;
    copy.edges_[static_cast<std::size_t>(edge)].turned = !e.turned;
    return copy.acyclic();
}

void Graph::set_turned(int edge, bool turned, int month) {
    Edge& e = edges_[static_cast<std::size_t>(edge)];
    e.turned = turned;
    e.changed_month = month;
}

std::vector<int> Graph::plan(std::span<const std::int64_t> pull, const Rule& rule, int month, bool enabled) const {
    struct Candidate {
        double score;
        int edge;
    };
    Graph state = *this;
    std::vector<int> changes;
    std::vector<Candidate> candidates;
    for (std::size_t i = 0; i < edges_.size(); ++i) {
        const Edge& e = edges_[i];
        const int id = static_cast<int>(i);
        if (!enabled) {
            if (e.turned) candidates.push_back({0.0, id});
            continue;
        }
        if (month - e.changed_month < rule.cooldown_months) continue;
        const std::int64_t a = pull[static_cast<std::size_t>(e.from)];
        const std::int64_t b = pull[static_cast<std::size_t>(e.to)];
        const std::int64_t least = std::max<std::int64_t>(rule.min_value, 1);
        if (!e.turned && (a < least || b < least)) continue;
        if (b <= 0) continue;  // no ratio; a turned link waits for one
        const double ratio = static_cast<double>(a) / static_cast<double>(b);
        if (!e.turned && ratio >= rule.flip_ratio) candidates.push_back({ratio, id});
        // A node that lost all its value counts as 1/1000, the game's smallest number.
        if (e.turned && ratio < rule.revert_ratio)
            candidates.push_back({rule.revert_ratio * static_cast<double>(b) / static_cast<double>(std::max<std::int64_t>(a, 1)), id});
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& x, const Candidate& y) { return x.score > y.score; });
    for (const Candidate& c : candidates) {
        const bool turning = !state.edges_[static_cast<std::size_t>(c.edge)].turned;
        if (enabled) {
            if (static_cast<int>(changes.size()) >= rule.max_changes_per_month) break;
            if (turning && state.turned_count() >= rule.max_flipped) continue;
            if (!state.can_change(c.edge)) continue;
        }
        state.edges_[static_cast<std::size_t>(c.edge)].turned = turning;
        changes.push_back(c.edge);
    }
    return changes;
}

void Graph::restore_from_pushes(std::span<const std::pair<int, int>> pushes) {
    for (Edge& e : edges_) {
        bool forward = false;
        bool backward = false;
        for (const auto& [from, to] : pushes) {
            forward = forward || (from == e.from && to == e.to);
            backward = backward || (from == e.to && to == e.from);
        }
        e.turned = backward && !forward;
    }
}

}  // namespace lodestone
