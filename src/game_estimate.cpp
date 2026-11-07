// Port of "Accurate Trade Estimates" from europagiga by guge (MIT). The layouts
// and the steps are the original's; we checked the paying step against the
// disassembly of the Steam build. See game_estimate.hpp.
#include "game_estimate.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace lodestone {

namespace {

// Layouts of 1.37.5. The original is for Steam; the code that uses these
// disassembles the same on GOG 1.37.5.2.
constexpr std::size_t kRowUnitHandle = 0x58;   // the fleet's handle in a row of the list
constexpr std::size_t kRowList = 0x158;        // the list the row belongs to
constexpr std::size_t kListKind = 0x288;       // int: 2 for the Privateer list
constexpr std::size_t kUnitCoreSlot = 0x78;    // vtable slot: the unit's shared part
constexpr std::size_t kUnitMission = 0x1F8;    // pointer to the mission object
constexpr std::size_t kUnitInPortSince = 0x248;  // date the fleet came into port
constexpr std::size_t kMissionKindSlot = 0x50; // vtable slot: 1 protect trade, 2 privateer
constexpr std::size_t kMissionNode = 0x18;
constexpr std::size_t kMissionInactive = 0x40; // byte: 0 for a mission that runs

constexpr std::size_t kNodeCollectors = 0xD0;  // int: the step pays nothing without it
constexpr std::size_t kNodePowers = 0x18;      // array of kPowerSize
constexpr std::size_t kNodePowerCount = 0x24;  // int
constexpr std::size_t kNodeToCollect = 0xB0;   // fixed point: the value the node shares out
constexpr std::size_t kNodePrivateerPower = 0xE8;
constexpr std::size_t kNodeIndex = 0x120;
constexpr std::size_t kPowerSize = 0xC0;
constexpr std::size_t kPowerTag = 0x10;        // country handle; the top byte is 0 for none
constexpr std::size_t kPowerPrivateer = 0x20;  // privateer power
constexpr std::size_t kPowerSpoils = 0x24;     // spoils, written for privateers
constexpr std::size_t kPowerShare = 0x2C;      // share of the node, 1/1000
constexpr std::size_t kPowerMoney = 0x34;      // income
constexpr std::size_t kPowerTotal = 0x38;      // value before efficiency
constexpr std::size_t kNodeSize = 0x138;
constexpr std::size_t kNodeSteerValues = 0x88;  // vector
constexpr std::size_t kNodeIncoming = 0xF0;     // vector
constexpr std::size_t kNodeRebuiltA = 0x28;   // vectors the update rebuilds
constexpr std::size_t kNodeRebuiltB = 0x70;
constexpr std::size_t kPowerRebuilt = 0x60;   // two containers the update rebuilds
constexpr std::size_t kManagerNodes = 0x18;     // array of kNodeSize
constexpr std::size_t kManagerNodeCount = 0x24;  // int

template <class T> T& at(std::uintptr_t base, std::size_t offset) { return *reinterpret_cast<T*>(base + offset); }

int country_of(unsigned long long tag) { return static_cast<int>(static_cast<std::int16_t>(tag >> 32)); }
bool has_country(unsigned long long tag) { return static_cast<std::uint8_t>(tag >> 56) != 0; }

std::uintptr_t power_of(std::uintptr_t node, int country) {
    if (country < 0 || country >= at<int>(node, kNodePowerCount)) return 0;
    const auto base = at<std::uintptr_t>(node, kNodePowers);
    return base ? base + static_cast<std::uintptr_t>(country) * kPowerSize : 0;
}

// The stand-in mission: a vtable whose kind slot answers g_kind, every other
// slot a stub that returns 0. Main thread only.
constexpr int kSlots = 64;
int g_kind = 0;
void* g_vtable[kSlots];
alignas(16) unsigned char g_mission[0x100];
int kind_slot(void*) { return g_kind; }
std::uintptr_t stub_slot(void*) { return 0; }

void build_mission() {
    for (auto& slot : g_vtable) slot = reinterpret_cast<void*>(&stub_slot);
    g_vtable[kMissionKindSlot / 8] = reinterpret_cast<void*>(&kind_slot);
    std::memset(g_mission, 0, sizeof g_mission);
    *reinterpret_cast<void**>(g_mission) = g_vtable;
}

// The hovered fleet as the row's own tooltip finds it. No C++ objects here:
// a structured exception handler guards the reads.
bool find_fleet(void* (*from_handle)(void*), void* row, std::uintptr_t& unit, std::uintptr_t& core, int& kind) {
    __try {
        auto* found = static_cast<char*>(from_handle(static_cast<char*>(row) + kRowUnitHandle));
        if (found == nullptr) return false;
        unit = reinterpret_cast<std::uintptr_t>(found) - 0x10;
        using CoreFn = std::uintptr_t (*)(std::uintptr_t);
        core = reinterpret_cast<CoreFn>((*reinterpret_cast<void***>(unit))[kUnitCoreSlot / 8])(unit);
        const auto list = *reinterpret_cast<std::uintptr_t*>(static_cast<char*>(row) + kRowList);
        kind = (list != 0 && *reinterpret_cast<int*>(list + kListKind) == 2) ? 2 : 1;
        return core != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool call_monthly(void (*monthly)(void*), void* manager) {
    __try {
        monthly(manager);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void mix(std::uint64_t& hash, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 0x100000001B3ull;
}

void add_vector(std::vector<std::pair<std::uintptr_t, std::size_t>>& out, std::uintptr_t vector) {
    const auto begin = at<std::uintptr_t>(vector, 0);
    const auto end = at<std::uintptr_t>(vector, 8);
    if (begin != 0 && end > begin && end - begin < (1u << 24)) out.emplace_back(begin, end - begin);
}

}  // namespace

std::vector<std::pair<std::uintptr_t, std::size_t>> TradeEstimator::state_regions(std::vector<std::size_t>* strides) const {
    std::vector<std::pair<std::uintptr_t, std::size_t>> out;
    auto stride = [&](std::size_t value) {
        if (strides != nullptr) strides->resize(out.size(), value);
    };
    auto* state = static_cast<char*>(*game_.root);
    if (state == nullptr) return out;
    const auto manager = reinterpret_cast<std::uintptr_t>(state + game_.manager);
    const auto nodes = at<std::uintptr_t>(manager, kManagerNodes);
    const int count = at<int>(manager, kManagerNodeCount);
    if (nodes == 0 || count <= 0) return out;
    out.emplace_back(nodes, static_cast<std::size_t>(count) * kNodeSize);
    stride(kNodeSize);
    for (int i = 0; i < count; ++i) {
        const std::uintptr_t node = nodes + static_cast<std::uintptr_t>(i) * kNodeSize;
        const auto powers = at<std::uintptr_t>(node, kNodePowers);
        const int n = at<int>(node, kNodePowerCount);
        if (powers != 0 && n > 0) out.emplace_back(powers, static_cast<std::size_t>(n) * kPowerSize);
        stride(kPowerSize);
        add_vector(out, node + kNodeSteerValues);
        add_vector(out, node + kNodeIncoming);
        stride(0);
    }
    return out;
}

// Containers the monthly update rebuilds in new heap buffers: their pointers
// and sizes are never hashed and never written back. Two in each country
// entry (pointer, pointer, size), two vectors in each node.
static bool owned_field(std::size_t stride, std::size_t field) {
    if (stride == kNodeSize) {
        return (field >= kNodeRebuiltA && field < kNodeRebuiltA + 0x18) || (field >= kNodeRebuiltB && field < kNodeRebuiltB + 0x18);
    }
    if (stride == kPowerSize) return field >= kPowerRebuilt && field < kPowerRebuilt + 0x30;
    return false;
}

// A value that points into the heap near the node array: a pointer, whatever
// field it is in.
static bool heap_like(std::uint64_t value, std::uintptr_t heap_base) {
    // Aligned, and not two ints of which the low one is 0.
    if (value == 0 || (value & 7) != 0 || (value & 0xFFFFFFFFull) == 0) return false;
    const std::uint64_t distance = value > heap_base ? value - heap_base : heap_base - value;
    return distance < (1ull << 36);
}

std::uint64_t TradeEstimator::state_hash() const {
    std::uint64_t hash = 0xCBF29CE484222325ull;
    std::vector<std::size_t> strides;
    const auto regions = state_regions(&strides);
    for (std::size_t r = 0; r < regions.size(); ++r) {
        const auto [address, size] = regions[r];
        mix(hash, &address, sizeof address);
        for (std::size_t q = 0; q < size; q += 8) {
            if (strides[r] != 0 && owned_field(strides[r], q % strides[r])) continue;
            mix(hash, reinterpret_cast<const void*>(address + q), size - q < 8 ? size - q : 8);
        }
    }
    return hash;
}

TradeEstimator::Snapshot TradeEstimator::take_state() const {
    Snapshot snapshot;
    snapshot.regions = state_regions();
    for (const auto& [address, size] : snapshot.regions) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(address);
        snapshot.bytes.insert(snapshot.bytes.end(), bytes, bytes + size);
    }
    return snapshot;
}

// Only into the same memory, and only values: a buffer the runs reallocated is
// not ours to write, and a heap pointer the runs changed means a container we
// do not know, so nothing is written then. Writing back a pointer to a buffer
// the runs freed corrupts the heap.
bool TradeEstimator::put_back(const Snapshot& snapshot) {
    last_diff_.clear();
    std::vector<std::size_t> strides;
    if (snapshot.regions.empty() || state_regions(&strides) != snapshot.regions) {
        last_diff_ = "regions moved";
        return false;
    }
    const std::uintptr_t heap_base = snapshot.regions.front().first;
    std::vector<std::size_t> node_fields, entry_fields;
    std::size_t vector_bytes = 0;
    bool unknown_pointer = false;
    std::string blocking;
    std::size_t offset = 0;
    for (std::size_t r = 0; r < snapshot.regions.size(); ++r) {
        const auto [address, size] = snapshot.regions[r];
        const std::size_t step = strides[r];
        for (std::size_t q = 0; q + 8 <= size; q += 8) {
            std::uint64_t was = 0;
            std::uint64_t now = 0;
            std::memcpy(&was, snapshot.bytes.data() + offset + q, 8);
            std::memcpy(&now, reinterpret_cast<const void*>(address + q), 8);
            if (was == now) continue;
            const std::size_t field = step != 0 ? q % step : q;
            if (step != 0 && owned_field(step, field)) continue;
            // A pointer into one of the buffers we follow, before and after, points at
            // memory that stayed where it was: writing it back is safe.
            auto tracked = [&](std::uint64_t v) {
                for (const auto& [a, n] : snapshot.regions) {
                    if (v >= a && v <= a + n) return true;
                }
                return false;
            };
            if ((heap_like(was, heap_base) || heap_like(now, heap_base)) && !(tracked(was) && tracked(now))) {
                unknown_pointer = true;
                if (blocking.size() < 300) {
                    char example[96];
                    std::snprintf(example, sizeof example, " r%zu+%zX:%llX->%llX", r, q, static_cast<unsigned long long>(was),
                                  static_cast<unsigned long long>(now));
                    blocking += example;
                }
            }
            if (step == 0) {
                vector_bytes += 8;
                continue;
            }
            auto& fields = step == kNodeSize ? node_fields : entry_fields;
            bool seen = false;
            for (std::size_t f : fields) seen = seen || f == field;
            if (!seen) fields.push_back(field);
        }
        offset += size;
    }
    char buffer[32];
    auto list = [&](const char* name, std::vector<std::size_t>& fields) {
        std::sort(fields.begin(), fields.end());
        last_diff_ += name;
        for (std::size_t f : fields) {
            std::snprintf(buffer, sizeof buffer, " %zX", f);
            last_diff_ += buffer;
        }
    };
    list("node", node_fields);
    list("; entry", entry_fields);
    std::snprintf(buffer, sizeof buffer, "; vectors %zu bytes", vector_bytes);
    last_diff_ += buffer;
    if (unknown_pointer) {
        last_diff_ += "; a heap pointer changed:";
        last_diff_ += blocking;
        return false;
    }
    offset = 0;
    for (std::size_t r = 0; r < snapshot.regions.size(); ++r) {
        const auto [address, size] = snapshot.regions[r];
        const std::size_t step = strides[r];
        for (std::size_t q = 0; q < size; q += 8) {
            if (step != 0 && owned_field(step, q % step)) continue;
            std::memcpy(reinterpret_cast<void*>(address + q), snapshot.bytes.data() + offset + q, size - q < 8 ? size - q : 8);
        }
        offset += size;
    }
    return true;
}

TradeEstimator::TradeEstimator(const EstimateAddresses& game) : game_(game) { build_mission(); }

bool TradeEstimator::running() const { return running_ && GetCurrentThreadId() == thread_; }

int TradeEstimator::node_index(const void* node) {
    return at<int>(reinterpret_cast<std::uintptr_t>(node), kNodeIndex);
}

bool TradeEstimator::run(long long& income) {
    auto* state = static_cast<char*>(*game_.root);
    if (state == nullptr) return false;
    income_ = 0;
    thread_ = GetCurrentThreadId();
    running_ = true;
    const bool ok = call_monthly(game_.monthly, state + game_.manager);
    running_ = false;
    income = income_;
    return ok;
}

bool TradeEstimator::estimate(void* node, unsigned long long tag, int& before, int& after) {
    std::uintptr_t unit = 0;
    std::uintptr_t core = 0;
    int kind = 0;
    if (row_ == nullptr || !find_fleet(game_.unit_from_handle, row_, unit, core, kind)) return false;
    auto* state = static_cast<char*>(*game_.root);
    if (state == nullptr) return false;
    const int today = *reinterpret_cast<int*>(state + game_.date);
    last_kind_ = kind;
    for (const Cached& c : cache_) {
        if (c.fleet == core && c.node == node && c.kind == kind && c.day == today) {
            before = c.before;
            after = c.after;
            last_cached_ = true;
            return true;
        }
    }
    if (!cache_.empty() && cache_.front().day != today) cache_.clear();
    last_cached_ = false;

    const auto start = std::chrono::steady_clock::now();
    country_ = country_of(tag);
    const Snapshot saved = take_state();

    // The fleet on the stand-in mission. A fleet in port too long has no power,
    // and one sent out is at sea, so its time in port starts today for the run.
    const auto saved_core = at<std::uintptr_t>(core, kUnitMission);
    const auto saved_unit = at<std::uintptr_t>(unit, kUnitMission);
    const int saved_since = at<int>(core, kUnitInPortSince);
    *reinterpret_cast<void**>(g_mission + kMissionNode) = node;
    g_mission[kMissionInactive] = 0;
    g_kind = kind;
    at<std::uintptr_t>(core, kUnitMission) = reinterpret_cast<std::uintptr_t>(g_mission);
    if (unit != core) at<std::uintptr_t>(unit, kUnitMission) = reinterpret_cast<std::uintptr_t>(g_mission);
    at<int>(core, kUnitInPortSince) = today;
    long long with = 0;
    const bool ok = run(with);
    at<int>(core, kUnitInPortSince) = saved_since;
    if (unit != core) at<std::uintptr_t>(unit, kUnitMission) = saved_unit;
    at<std::uintptr_t>(core, kUnitMission) = saved_core;
    if (!ok) return false;

    long long without = 0;
    if (!run(without)) return false;  // last, so the state is the game's own recompute
    // Then the state the month's update left, so that nothing that reads it
    // before the next month sees today's values.
    hash_after_runs_ = state_hash();
    restored_ = put_back(saved);

    last_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    before = static_cast<int>(without);
    after = static_cast<int>(with);
    cache_.push_back({core, node, kind, today, before, after});
    return true;
}

// The paying step, as the game does it, minus the payouts, the opinion of the
// privateered and the text on the map. It writes the fields the window reads.
void TradeEstimator::income_without_payouts(void* node_ptr) {
    const auto node = reinterpret_cast<std::uintptr_t>(node_ptr);
    if (at<int>(node, kNodeCollectors) == 0) return;
    const auto base = at<std::uintptr_t>(node, kNodePowers);
    const int count = at<int>(node, kNodePowerCount);
    if (base == 0 || count <= 0) return;
    const int pool = at<int>(node, kNodeToCollect);
    for (int i = 0; i < count; ++i) {
        const std::uintptr_t power = base + static_cast<std::uintptr_t>(i) * kPowerSize;
        const auto tag = at<unsigned long long>(power, kPowerTag);
        if (!has_country(tag)) continue;
        const int total = static_cast<int>(static_cast<long long>(pool) * at<int>(power, kPowerShare) / 1000);
        int money = 0;
        if (total != 0) {
            int modifier = 1000;
            game_.value_modifier(node_ptr, &modifier, tag);
            money = static_cast<int>(static_cast<long long>(total) * modifier / 1000);
        }
        at<int>(power, kPowerTotal) = total;
        at<int>(power, kPowerMoney) = money;
        if (country_of(tag) == country_) income_ += money;
    }
    // Spoils: the pirates' income, shared out by privateer power.
    const std::uintptr_t pirates = power_of(node, *game_.pirates);
    const int all = at<int>(node, kNodePrivateerPower);
    if (pirates == 0 || !has_country(at<unsigned long long>(pirates, kPowerTag)) || all <= 0) return;
    const int loot = at<int>(pirates, kPowerMoney);
    for (int i = 0; i < count; ++i) {
        const std::uintptr_t power = base + static_cast<std::uintptr_t>(i) * kPowerSize;
        const auto tag = at<unsigned long long>(power, kPowerTag);
        const int mine = at<int>(power, kPowerPrivateer);
        if (!has_country(tag) || mine <= 0) continue;
        const int part = static_cast<int>(static_cast<long long>(mine) * 1000 / all);
        const int share = static_cast<int>(static_cast<long long>(loot) * part / 1000);
        const int spoils = static_cast<int>(static_cast<long long>(share) * *game_.spoils_share / 1000);
        at<int>(power, kPowerSpoils) = spoils;
        if (country_of(tag) == country_) income_ += spoils;
    }
}

}  // namespace lodestone
