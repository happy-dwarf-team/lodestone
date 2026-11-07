// Lodestone: trade links that turn during a campaign. A hook on the trade
// manager's monthly update turns links right before the game moves the month's
// value over them; the session event restores a save's links. See README.md and
// docs/game-trade.md.
#include <anvil/anvil.hpp>
#include <anvil/anvil_game.h>

#include "game_trade.hpp"
#include "settings.gen.hpp"
#include "symbols.gen.hpp"

#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <vector>

namespace {

using lodestone::GameAddresses;
using lodestone::TradeWorld;

// On the game's main thread: the session event and the monthly update both run there.
anvil::HookOf<sym::trade_monthly> g_monthly;
anvil::HookOf<sym::trade_node_write> g_node_write;
GameAddresses g_game;
std::unique_ptr<TradeWorld> g_world;  // set while a session runs that may turn links
lodestone::MonthGate g_gate{0};        // set again at each session's start
const AnvilGameService* g_service = nullptr;

lodestone::Rule read_rule() {
    lodestone::Rule rule;
    rule.flip_ratio = cfg::flip_ratio.get();
    rule.revert_ratio = cfg::revert_ratio.get();
    rule.cooldown_months = static_cast<int>(cfg::cooldown_months.get());
    rule.max_flipped = static_cast<int>(cfg::max_flipped.get());
    rule.max_changes_per_month = static_cast<int>(cfg::max_changes_per_month.get());
    rule.min_value = static_cast<std::int64_t>(cfg::min_value.get() * 1000.0);
    return rule;
}

std::optional<int> month_number() {
    AnvilGameDate date{};
    date.size = sizeof date;
    if (g_service == nullptr || !g_service->date(&date)) return std::nullopt;
    return date.year * 12 + static_cast<int>(date.month) - 1;
}

// Stops the plugin for the rest of the session and leaves the game as it is:
// what failed may be half done, so nothing more should touch it.
void give_up(const anvil::Host& host, const char* where, const char* what) {
    host.error("{}: {}; no more links turn in this session", where, what);
    try {
        if (g_world) g_world->clear_routes();
    } catch (const std::exception&) {
        host.error("could not clear the map's trade routes");
    }
    g_world.reset();
}

void turn_links(const anvil::Host& host, int month) {
    lodestone::Graph& graph = g_world->graph();
    const auto pull = g_world->pulls();
    const auto changes = graph.plan(pull, read_rule(), month, cfg::enabled.get());
    if (changes.empty()) return;

    const auto start = std::chrono::steady_clock::now();
    for (const int edge : changes) {
        const bool turned = !graph.edges()[static_cast<std::size_t>(edge)].turned;
        graph.set_turned(edge, turned, month);
        g_world->apply_edge(edge, true);
        const int tail = graph.tail(edge);
        const int head = graph.head(edge);
        host.info("{}.{}: {} {} -> {} (own value {:.3f} and {:.3f}), {} links turned", month / 12, month % 12 + 1,
                  turned ? "turned" : "back to",
                  g_world->node_name(tail), g_world->node_name(head), static_cast<double>(pull[tail]) / 1000.0,
                  static_cast<double>(pull[head]) / 1000.0, graph.turned_count());
    }
    g_world->refresh();
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
    host.info("{} change(s) took {} us", changes.size(), us.count());
}

void log_flows(const anvil::Host& host) {
    const lodestone::Graph& graph = g_world->graph();
    for (int edge = 0; edge < static_cast<int>(graph.edges().size()); ++edge) {
        if (!graph.edges()[static_cast<std::size_t>(edge)].turned) continue;
        host.info("flow {} -> {}: {:.3f}", g_world->node_name(graph.tail(edge)), g_world->node_name(graph.head(edge)),
                  static_cast<double>(g_world->value_on(edge)) / 1000.0);
    }
}

// Must match the signature in symbols.toml. The game also calls this once while
// it sets up a new game, before any session: g_world is empty then.
void on_trade_monthly(void* manager) noexcept {
    const anvil::Host host;
    if (g_world) {
        try {
            // Other code may call the monthly update for an estimate: only the
            // first call in a game month turns links.
            const auto month = month_number();
            if (month && g_gate.open(*month)) turn_links(host, *month);
        } catch (const std::exception& e) {
            give_up(host, "monthly update", e.what());
        }
    }
    g_monthly.next(manager);
    try {
        if (g_world && cfg::log_flows.get()) log_flows(host);
    } catch (const std::exception& e) {
        host.warn("flow log: {}", e.what());
    }
}

// A save is written on the main thread, so the node is back before anything
// else reads it.
void on_trade_node_write(void* node, void* writer) noexcept {
    TradeWorld::SavedNode saved;
    if (g_world) {
        try {
            saved = g_world->take_for_save(node);
        } catch (const std::exception& e) {
            anvil::Host{}.error("save: {}", e.what());
        }
    }
    g_node_write.next(node, writer);
    TradeWorld::undo_save(saved);
}

void start_session(const anvil::Host& host) {
    const auto month = month_number();
    if (!month) {
        host.error("no game date; Lodestone stays out of this session");
        return;
    }
    g_gate = lodestone::MonthGate(*month - 1);  // this month's update is still ahead
    auto world = std::make_unique<TradeWorld>(g_game);
    if (!world->read_topology()) {
        host.error("the trade nodes do not look as expected; Lodestone stays out of this session");
        return;
    }
    const lodestone::Graph data = world->graph();
    world->graph().restore_from_pushes(world->pushes());
    const int turned = world->graph().turned_count();
    host.info("session: {} nodes, {} links, {} turned in this save", world->graph().nodes(), data.edges().size(), turned);
    if (!cfg::enabled.get()) {
        // Off is off: a save's turned links stay in the data's direction.
        world->graph() = data;
        world->fit_steering();
        g_world = std::move(world);
        return;
    }
    if (turned > 0) {
        if (!world->graph().acyclic()) {
            host.error("this save's links would form a cycle; Lodestone stays out of this session");
            return;
        }
        // One by one from the data's links: each step needs the graph to show
        // only what is applied so far.
        lodestone::Graph wanted = world->graph();
        lodestone::Graph& graph = world->graph();
        graph = data;
        for (int edge = 0; edge < static_cast<int>(wanted.edges().size()); ++edge) {
            if (!wanted.edges()[static_cast<std::size_t>(edge)].turned) continue;
            graph.set_turned(edge, true, lodestone::Edge{}.changed_month);
            world->apply_edge(edge, false);
        }
        world->refresh();
        world->size_steering();
    }
    g_world = std::move(world);
}

struct Lodestone : anvil::Plugin {
    void load(anvil::Host& host) override {
        g_service = host.service<AnvilGameService>(ANVIL_GAME_SERVICE, ANVIL_GAME_SERVICE_VERSION);
        if (g_service == nullptr || !ANVIL_GAME_HAS(g_service, date)) throw anvil::Error(ANVIL_ERROR_WRONG_PHASE, "needs anvil-game 1.6");

        g_game.root = reinterpret_cast<void**>(host.game().image_base + host.value(sym::routes_clear_site, "root"));
        g_game.idler = static_cast<std::size_t>(host.value(sym::routes_clear_site, "idler"));
        g_game.view = static_cast<std::size_t>(host.value(sym::routes_clear_site, "view"));
        g_game.map = static_cast<std::size_t>(host.value(sym::routes_clear_site, "map"));
        g_game.database = reinterpret_cast<void**>(host.game().image_base + host.value(sym::depth_update_site, "database"));
        g_game.manager = static_cast<std::size_t>(host.value(sym::sort_nodes_site, "manager"));
        g_game.add_outgoing = host.function(sym::node_add_outgoing);
        g_game.update_depth = host.function(sym::database_update_depth);
        g_game.update_distances = host.function(sym::database_update_distances);
        g_game.sort_nodes = host.function(sym::manager_sort_nodes);
        g_game.clear_routes = host.function(sym::map_clear_trade_routes);
        g_game.resize_values = host.function(sym::fixed_vector_resize);

        host.hook(g_monthly, sym::trade_monthly, on_trade_monthly);
        host.hook(g_node_write, sym::trade_node_write, on_trade_node_write);
        host.subscribe(ANVIL_GAME_EVENT_SESSION, [host](std::string_view, const void* payload) {
            const auto* session = static_cast<const AnvilGameSession*>(payload);
            g_world.reset();  // the definitions of the old session are gone
            if (session->change != ANVIL_GAME_SESSION_STARTED) return;
            try {
                if (session->ironman || session->multiplayer || lodestone::in_hosted_session(g_game)) {
                    host.info("stays out of an ironman or multiplayer session");
                    return;
                }
                start_session(host);
            } catch (const std::exception& e) {
                give_up(host, "session start", e.what());
            }
        });
    }
};

}  // namespace

ANVIL_PLUGIN(Lodestone)
