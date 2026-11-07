// The game's trade data. Everything that knows a game offset is here and in
// game_trade.cpp; docs/game-trade.md says where each one comes from.
#pragma once

#include "model.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lodestone {

// Addresses that come from symbols.toml, resolved when the plugin loads.
struct GameAddresses {
    void** root = nullptr;      // global: the game state
    void** database = nullptr;  // global: the trade node database
    std::size_t manager = 0;    // game state -> trade manager
    std::size_t idler = 0;      // game state -> session
    std::size_t view = 0;       // session -> the object that holds the map
    std::size_t map = 0;        // that object -> graphical map
    void (*add_outgoing)(void* from, void* to) = nullptr;
    void (*update_depth)(void* database) = nullptr;
    void (*update_distances)(void* database) = nullptr;
    void (*sort_nodes)(void* manager) = nullptr;
    void (*clear_routes)(void* map) = nullptr;
    void (*resize_values)(void* vector, unsigned long long size) = nullptr;
};

// True if the game runs a real multiplayer session, also one with no other
// player yet: the flag anvil-game reports stays off for a host alone, and a
// player who joins later gets the save and the data's links.
bool in_hosted_session(const GameAddresses& game);

// One campaign's view of the nodes. Definitions live as long as the session:
// a game reset builds the database anew from the files, so nothing here
// outlives a session.
class TradeWorld {
public:
    explicit TradeWorld(const GameAddresses& game);

    // The links as the game has them now, which at a session's start are the
    // data's. False if the numbers do not look like the game's nodes.
    bool read_topology();

    Graph& graph() { return graph_; }
    const Graph& graph() const { return graph_; }

    std::string node_name(int node) const;
    std::vector<std::int64_t> pulls() const;

    // (from, to) of everything the nodes received in the last monthly update.
    std::vector<std::pair<int, int>> pushes() const;

    // Moves one link in the game to the direction the graph already has for
    // `edge`, keeping both nodes' links in Graph::outgoing order. With
    // `remap_steering` the steering indices of the two nodes follow their
    // links; a save already has them in this order.
    void apply_edge(int edge, bool remap_steering);

    // After a batch of apply_edge: the end flags, the depths and the node order
    // the monthly update runs in, the distances, and the map's trade route objects.
    void refresh();

    // Only the map's route objects, for when applying links failed half way.
    void clear_routes();

    // The steering arrays to match the links, after links came from a save.
    void size_steering();

    // A merchant whose index does not fit the node's links goes to the first
    // one. For a save loaded without applying its turned links.
    void fit_steering();

    // What the game should write for a node so that the game can load the
    // save without Lodestone: one steering value per link of the data, and no
    // merchant index past those links. The game's window for a node reads a
    // merchant's link without a bounds check, so an index past the end is a
    // crash there. take_for_save changes the node and undo_save puts it back.
    struct SavedNode {
        char* node = nullptr;
        std::vector<std::pair<int*, int>> steering;
        std::array<char*, 3> values{};
        std::vector<int> shaped_values;
    };
    SavedNode take_for_save(void* node);
    static void undo_save(SavedNode& saved);

    // The value the game moved over `edge` in the last monthly update.
    std::int64_t value_on(int edge) const;

private:
    char* manager() const;
    char* node(int index) const;
    char* definition(int index) const;
    void remove_link(char* definition, std::size_t link_index);
    void order_links(int node_index);
    void remap_steering(int node_index, const std::vector<void*>& old_targets);

    GameAddresses game_;
    Graph graph_{0};
    std::vector<char*> definitions_;  // by node index; [0] is the game's null node
    std::vector<std::vector<void*>> old_targets_;
};

}  // namespace lodestone
