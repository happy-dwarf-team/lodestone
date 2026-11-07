#include "game_trade.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace lodestone {

namespace {

// Layouts of 1.37.5, the same on Steam and GOG. See docs/game-trade.md.
constexpr std::size_t kNodeSize = 0x138;
constexpr std::size_t kNodePowers = 0x18;        // array of kPowerSize
constexpr std::size_t kNodePowerCount = 0x24;    // int
constexpr std::size_t kNodeSteerValues = 0x88;   // vector of fixed points, one per link
constexpr std::size_t kNodeIndex = 0x120;        // int
constexpr std::size_t kNodeDefinition = 0xA8;
constexpr std::size_t kNodeLocalValue = 0xB4;    // fixed point, 1/1000
constexpr std::size_t kNodeIncoming = 0xF0;      // vector of kIncomingSize
constexpr std::size_t kPowerSize = 0xC0;
constexpr std::size_t kPowerSteerTo = 0xA8;      // int: index into the node's links
constexpr std::size_t kIncomingSize = 0x20;
constexpr std::size_t kIncomingValue = 0x10;
constexpr std::size_t kIncomingFrom = 0x18;

constexpr std::size_t kManagerNodes = 0x18;      // array of kNodeSize
constexpr std::size_t kManagerNodeCount = 0x24;  // int
constexpr std::size_t kManagerEndCount = 0x84;   // int: 0 makes the monthly update rebuild the list

constexpr std::size_t kDefName = 0x10;           // std::string
constexpr std::size_t kDefIncoming = 0x80;       // vector of definition pointers
constexpr std::size_t kDefLinks = 0x98;          // vector of kLinkSize
constexpr std::size_t kDefIndex = 0xD8;          // int
constexpr std::size_t kDefIsEnd = 0xE5;          // bool

constexpr std::size_t kLinkSize = 0x78;
constexpr std::size_t kIdlerSessionSlot = 0x80;  // in the session owner's vtable: returns the session
constexpr std::size_t kSessionIsDummy = 0x55;    // bool: single player's stand-in session

constexpr std::size_t kLinkTarget = 0x30;
constexpr std::size_t kLinkIndex = 0x38;
constexpr std::size_t kLinkPath = 0x40;          // list of provinces: head, tail, count
constexpr std::size_t kLinkCurve = 0x58;         // vector of 2D points
constexpr std::size_t kLinkDistance = 0x70;
constexpr std::size_t kLinkRouteEnd = 0x74;      // path, curve and distance lie in [kLinkPath, kLinkRouteEnd)

constexpr std::size_t kListNodePrev = 0x08;
constexpr std::size_t kListNodeNext = 0x10;

template <class T> T& at(char* base, std::size_t offset) { return *reinterpret_cast<T*>(base + offset); }
template <class T> const T& at(const char* base, std::size_t offset) { return *reinterpret_cast<const T*>(base + offset); }

struct Vector {
    char* begin;
    char* end;
    char* capacity;
};

std::size_t link_count(const char* definition) {
    const auto& links = at<Vector>(definition, kDefLinks);
    return static_cast<std::size_t>(links.end - links.begin) / kLinkSize;
}

char* link_at(char* definition, std::size_t index) { return at<Vector>(definition, kDefLinks).begin + index * kLinkSize; }

void reverse_path(char* link) {
    char*& head = at<char*>(link, kLinkPath);
    char*& tail = at<char*>(link, kLinkPath + 8);
    for (char* node = head; node != nullptr;) {
        char* next = at<char*>(node, kListNodeNext);
        at<char*>(node, kListNodeNext) = at<char*>(node, kListNodePrev);
        at<char*>(node, kListNodePrev) = next;
        node = next;
    }
    std::swap(head, tail);
}

void reverse_curve(char* link) {
    auto& curve = at<Vector>(link, kLinkCurve);
    auto* first = reinterpret_cast<std::uint64_t*>(curve.begin);  // two floats each
    auto* last = reinterpret_cast<std::uint64_t*>(curve.end);
    std::reverse(first, last);
}

}  // namespace

bool in_hosted_session(const GameAddresses& game) {
    if (*game.root == nullptr) return false;
    char* owner = at<char*>(static_cast<char*>(*game.root), game.idler);
    if (owner == nullptr) return false;
    using GetSession = char* (*)(void*);
    const auto get_session = reinterpret_cast<GetSession>(at<void*>(at<char*>(owner, 0), kIdlerSessionSlot));
    const char* session = get_session(owner);
    return session != nullptr && at<std::uint8_t>(session, kSessionIsDummy) == 0;
}

TradeWorld::TradeWorld(const GameAddresses& game) : game_(game) {}

char* TradeWorld::manager() const { return static_cast<char*>(*game_.root) + game_.manager; }

char* TradeWorld::node(int index) const {
    return at<char*>(manager(), kManagerNodes) + static_cast<std::size_t>(index) * kNodeSize;
}

char* TradeWorld::definition(int index) const { return definitions_.at(static_cast<std::size_t>(index)); }

bool TradeWorld::read_topology() {
    if (*game_.root == nullptr || *game_.database == nullptr) return false;
    const int count = at<int>(manager(), kManagerNodeCount);
    if (count < 2 || count > 4096) return false;

    definitions_.assign(static_cast<std::size_t>(count), nullptr);
    for (int i = 0; i < count; ++i) {
        char* def = at<char*>(node(i), kNodeDefinition);
        if (def == nullptr) return false;
        if (i > 0 && at<int>(def, kDefIndex) != i) return false;
        definitions_[static_cast<std::size_t>(i)] = def;
    }
    Graph graph(count);
    for (int i = 1; i < count; ++i) {
        char* def = definition(i);
        for (std::size_t l = 0; l < link_count(def); ++l) {
            const char* target = at<char*>(link_at(def, l), kLinkTarget);
            if (target == nullptr) return false;
            const int to = at<int>(target, kDefIndex);
            if (to < 1 || to >= count) return false;
            graph.add_edge(i, to);
        }
    }
    graph_ = std::move(graph);
    return graph_.acyclic();
}

std::string TradeWorld::node_name(int index) const {
    const char* name = definitions_.at(static_cast<std::size_t>(index)) + kDefName;
    const auto capacity = at<std::size_t>(name, 0x18);  // MSVC std::string: a heap pointer past 15 characters
    return capacity > 15 ? at<const char*>(name, 0) : name;
}

std::vector<std::int64_t> TradeWorld::pulls() const {
    std::vector<std::int64_t> pull(definitions_.size(), 0);
    for (std::size_t i = 1; i < pull.size(); ++i) pull[i] = at<int>(node(static_cast<int>(i)), kNodeLocalValue);
    return pull;
}

std::vector<std::pair<int, int>> TradeWorld::pushes() const {
    std::vector<std::pair<int, int>> out;
    for (int i = 1; i < static_cast<int>(definitions_.size()); ++i) {
        const auto& incoming = at<Vector>(node(i), kNodeIncoming);
        for (const char* entry = incoming.begin; entry != incoming.end; entry += kIncomingSize) {
            const char* from = at<char*>(entry, kIncomingFrom);
            if (from != nullptr) out.emplace_back(at<int>(from, kDefIndex), i);
        }
    }
    return out;
}

void TradeWorld::remove_link(char* def, std::size_t link_index) {
    auto& links = at<Vector>(def, kDefLinks);
    const std::size_t count = link_count(def);
    // Rotate the link to the end, then let the game destroy it. The objects move
    // by bytes: nothing in them points at itself. This is what the game's own
    // removal does member by member.
    if (link_index + 1 < count) {
        std::vector<char> removed(kLinkSize);
        char* slot = link_at(def, link_index);
        std::memcpy(removed.data(), slot, kLinkSize);
        std::memmove(slot, slot + kLinkSize, (count - link_index - 1) * kLinkSize);
        std::memcpy(link_at(def, count - 1), removed.data(), kLinkSize);
    }
    char* last = link_at(def, count - 1);
    using ScalarDeletingDestructor = void* (*)(void*, unsigned);
    const auto destroy = reinterpret_cast<ScalarDeletingDestructor>(at<void**>(last, 0)[0]);
    destroy(last, 0);
    links.end -= kLinkSize;
    for (std::size_t i = 0; i + 1 < count; ++i) at<int>(link_at(def, i), kLinkIndex) = static_cast<int>(i);
}

void TradeWorld::order_links(int node_index) {
    char* def = definition(node_index);
    const std::vector<int> wanted = graph_.outgoing(node_index);
    const std::size_t count = link_count(def);
    if (wanted.size() != count) throw std::logic_error("the game's links and the graph disagree");

    std::vector<char> copy(count * kLinkSize);
    std::memcpy(copy.data(), link_at(def, 0), copy.size());
    std::vector<bool> used(count, false);
    for (std::size_t i = 0; i < count; ++i) {
        const int edge = wanted[i];
        const int head = graph_.head(edge);
        std::size_t found = count;
        for (std::size_t c = 0; c < count; ++c) {
            if (used[c]) continue;
            const char* target = at<char*>(copy.data() + c * kLinkSize, kLinkTarget);
            if (at<int>(target, kDefIndex) == head) {
                found = c;
                break;
            }
        }
        if (found == count) throw std::logic_error("the game has no link the graph expects");
        used[found] = true;
        std::memcpy(link_at(def, i), copy.data() + found * kLinkSize, kLinkSize);
        at<int>(link_at(def, i), kLinkIndex) = static_cast<int>(i);
    }
}

void TradeWorld::remap_steering(int node_index, const std::vector<void*>& old_targets) {
    char* def = definition(node_index);
    char* n = node(node_index);
    char* powers = at<char*>(n, kNodePowers);
    const int powers_count = at<int>(n, kNodePowerCount);
    for (int p = 0; p < powers_count; ++p) {
        int& steer = at<int>(powers + static_cast<std::size_t>(p) * kPowerSize, kPowerSteerTo);
        if (steer < 0 || static_cast<std::size_t>(steer) >= old_targets.size()) continue;
        void* target = old_targets[static_cast<std::size_t>(steer)];
        int moved_to = 0;  // a merchant whose link left the node steers down the first one
        for (std::size_t l = 0; l < link_count(def); ++l)
            if (at<void*>(link_at(def, l), kLinkTarget) == target) moved_to = static_cast<int>(l);
        steer = moved_to;
    }
}

void TradeWorld::apply_edge(int edge, bool remap) {
    const int from_index = graph_.head(edge);  // the graph already has the new direction
    const int to_index = graph_.tail(edge);
    char* from = definition(from_index);  // loses the link
    char* to = definition(to_index);      // gains the opposite one

    std::size_t old_link = link_count(from);
    std::vector<void*> from_targets;
    for (std::size_t l = 0; l < link_count(from); ++l) {
        from_targets.push_back(at<void*>(link_at(from, l), kLinkTarget));
        if (from_targets.back() == to) old_link = l;
    }
    std::vector<void*> to_targets;
    for (std::size_t l = 0; l < link_count(to); ++l) to_targets.push_back(at<void*>(link_at(to, l), kLinkTarget));
    if (old_link == link_count(from)) throw std::logic_error("the game has no such link");

    // The game's own call: the new link, and `to` in `from`'s incoming list.
    game_.add_outgoing(to, from);
    char* fresh = link_at(to, link_count(to) - 1);
    char* old = link_at(from, old_link);

    // The route stays the one the data drew, walked the other way: the empty
    // path, curve and distance of the new link go to the old one, which dies.
    std::swap_ranges(fresh + kLinkPath, fresh + kLinkRouteEnd, old + kLinkPath);
    reverse_path(fresh);
    reverse_curve(fresh);

    remove_link(from, old_link);

    auto& incoming = at<Vector>(to, kDefIncoming);
    auto* first = reinterpret_cast<char**>(incoming.begin);
    auto* last = reinterpret_cast<char**>(incoming.end);
    auto* it = std::find(first, last, from);
    if (it == last) throw std::logic_error("the game's incoming list misses a link");
    *it = *(last - 1);
    incoming.end -= sizeof(char*);

    order_links(from_index);
    order_links(to_index);
    if (remap) {
        remap_steering(from_index, from_targets);
        remap_steering(to_index, to_targets);
    }
}

void TradeWorld::refresh() {
    for (std::size_t i = 1; i < definitions_.size(); ++i)
        at<bool>(definitions_[i], kDefIsEnd) = link_count(definitions_[i]) == 0;
    at<int>(manager(), kManagerEndCount) = 0;
    game_.update_depth(*game_.database);
    game_.update_distances(*game_.database);
    game_.sort_nodes(manager());
    clear_routes();
}

void TradeWorld::clear_routes() {
    // The route objects point into the link arrays, so they must go now, before
    // the next frame draws them. The map builds them again when it finds none.
    char* idler = at<char*>(static_cast<char*>(*game_.root), game_.idler);
    if (idler == nullptr) return;
    char* view = at<char*>(idler, game_.view);
    if (view == nullptr) return;
    char* map = at<char*>(view, game_.map);
    if (map != nullptr) game_.clear_routes(map);
}

void TradeWorld::size_steering() {
    for (int i = 1; i < static_cast<int>(definitions_.size()); ++i)
        game_.resize_values(node(i) + kNodeSteerValues, link_count(definition(i)));
}

void TradeWorld::fit_steering() {
    for (int i = 1; i < static_cast<int>(definitions_.size()); ++i) {
        char* n = node(i);
        char* powers = at<char*>(n, kNodePowers);
        const int count = at<int>(n, kNodePowerCount);
        const auto links = static_cast<int>(link_count(definition(i)));
        for (int p = 0; p < count; ++p) {
            int& steer = at<int>(powers + static_cast<std::size_t>(p) * kPowerSize, kPowerSteerTo);
            if (steer >= links) steer = 0;
        }
    }
}

TradeWorld::SavedNode TradeWorld::take_for_save(void* game_node) {
    SavedNode saved;
    char* n = static_cast<char*>(game_node);
    const int index = at<int>(n, kNodeIndex);
    if (index < 1 || index >= static_cast<int>(definitions_.size())) return saved;
    const int data_links = graph_.data_links(index);
    bool same = static_cast<int>(link_count(definition(index))) == data_links;
    for (const int edge : graph_.outgoing(index)) same = same && !graph_.edges()[static_cast<std::size_t>(edge)].turned;
    if (same) return saved;

    saved.node = n;
    char* powers = at<char*>(n, kNodePowers);
    const int count = at<int>(n, kNodePowerCount);
    for (int p = 0; p < count; ++p) {
        int& steer = at<int>(powers + static_cast<std::size_t>(p) * kPowerSize, kPowerSteerTo);
        if (steer >= data_links) {
            saved.steering.emplace_back(&steer, steer);
            steer = 0;
        }
    }
    auto& values = at<Vector>(n, kNodeSteerValues);
    saved.values = {values.begin, values.end, values.capacity};
    const int share = data_links > 0 ? 1000 / data_links : 0;  // the game's fixed point: an even split
    saved.shaped_values.assign(static_cast<std::size_t>(data_links), share);
    values.begin = reinterpret_cast<char*>(saved.shaped_values.data());
    values.end = values.begin + saved.shaped_values.size() * sizeof(int);
    values.capacity = values.end;
    return saved;
}

void TradeWorld::undo_save(SavedNode& saved) {
    if (saved.node == nullptr) return;
    for (const auto& [steer, value] : saved.steering) *steer = value;
    auto& values = at<Vector>(saved.node, kNodeSteerValues);
    values.begin = saved.values[0];
    values.end = saved.values[1];
    values.capacity = saved.values[2];
}

std::int64_t TradeWorld::value_on(int edge) const {
    const auto& incoming = at<Vector>(node(graph_.head(edge)), kNodeIncoming);
    const char* tail = definitions_.at(static_cast<std::size_t>(graph_.tail(edge)));
    for (const char* entry = incoming.begin; entry != incoming.end; entry += kIncomingSize)
        if (at<char*>(entry, kIncomingFrom) == tail) return at<int>(entry, kIncomingValue);
    return -1;
}

}  // namespace lodestone
