// SPDX-License-Identifier: Apache-2.0
#include "game.h"

#include <algorithm>
#include <json_tokener.h>
#ifdef __ANDROID__
#include <android/log.h>
#include <fcntl.h>
#include <sys/system_properties.h>
#include <unistd.h>
#endif

namespace sagit::game {
namespace {
bool integer(json_object* object, const char* key, int low, int high, int& value) {
    json_object* member = nullptr;
    if (!json_object_object_get_ex(object, key, &member) ||
        !json_object_is_type(member, json_type_int)) return false;
    const int64_t parsed = json_object_get_int64(member);
    if (parsed < low || parsed > high) return false;
    value = static_cast<int>(parsed);
    return true;
}

bool flag(json_object* object, const char* key, bool& value) {
    json_object* member = nullptr;
    if (!json_object_object_get_ex(object, key, &member) ||
        !json_object_is_type(member, json_type_boolean)) return false;
    value = json_object_get_boolean(member);
    return true;
}

bool profile(json_object* root, const char* key, Profile& p) {
    json_object* obj = nullptr;
    return json_object_object_get_ex(root, key, &obj) &&
           json_object_is_type(obj, json_type_object) && json_object_object_length(obj) == 8 &&
           integer(obj, "topAppBoost", 5, 25, p.topBoost) &&
           integer(obj, "backgroundBoost", -60, 0, p.backgroundBoost) &&
           integer(obj, "backgroundCpuMask", 1, 3, p.cpuMask) && (p.cpuMask & 1) &&
           flag(obj, "gameThermal", p.gameThermal) && flag(obj, "disableIdler", p.disableIdler) &&
           integer(obj, "loadingBoost", p.topBoost, 50, p.loadingBoost) &&
           integer(obj, "loadingMs", 500, 5000, p.loadingMs) &&
           integer(obj, "readAheadKb", 256, 512, p.readAhead) &&
           (p.readAhead == 256 || p.readAhead == 512);
}

bool valid(Node node, int value) {
    switch (node) {
        case TopBoost:
        case BackBoost: return value >= -100 && value <= 100;
        case Idler:
        case PreferIdle: return value == 0 || value == 1;
        case BackCpus:
        case SystemCpus:
        case RestrictedCpus: return value > 0 && value <= 255;
        default: return false;
    }
}

// Save the initial values and both sides of a transition before touching any
// nodes. A service restart can occur between any two writes. Keep this record
// volatile so a new boot never restores state from an earlier kernel.
struct Snapshot {
    Values original;
    Values before;
    Values after;

    std::string encode() const {
        std::string text;
        for (auto row : {&original, &before, &after}) {
            for (int value : *row) {
                if (!text.empty()) text += ',';
                text += value == kAbsent ? "x" : std::to_string(value);
            }
        }
        return text;
    }

    bool decode(std::string_view text) {
        for (auto row : {&original, &before, &after}) {
            for (size_t i = 0; i < Count; ++i) {
                auto pos = text.find(',');
                if ((pos == text.npos) != (row == &after && i + 1 == Count)) return false;
                auto token = text.substr(0, pos);
                int value = kAbsent;
                if (token != "x" && (!number(token, value) || !valid(Node(i), value))) return false;
                (*row)[i] = value;
                if (pos != text.npos) text.remove_prefix(pos + 1);
            }
        }
        return true;
    }
};

Values targets(Values values, const Profile& p, bool loading) {
    // Do not widen a cpuset. top-app already spans all eight logical CPUs.
    // schedutil uses the utilization of runnable tasks on each online CPU.
    if (values[TopBoost] >= 0) {
        values[TopBoost] = std::max(values[TopBoost], loading ? p.loadingBoost : p.topBoost);
    }
    if (values[PreferIdle] != kAbsent && loading) values[PreferIdle] = 1;
    values[BackBoost] = std::min(values[BackBoost], p.backgroundBoost);
    for (Node node : {BackCpus, SystemCpus, RestrictedCpus}) {
        if (values[node] == kAbsent) continue;
        int mask = node == BackCpus ? p.cpuMask : (node == RestrictedCpus ? 3 : 15);
        if (values[node] & mask) values[node] &= mask;
    }
    if (values[Idler] != kAbsent && p.disableIdler) values[Idler] = 0;
    return values;
}

bool nodes(Runtime& device, const Profile* p, bool loading) {
    const auto record = device.property(kSnapshot);
    bool saved = !record.empty() && record != "0";
    if (!p && !saved) return true;
    Snapshot state{};
    if (saved && !state.decode(record)) return false;

    Values current{};
    bool missing = false;
    for (size_t i = 0; i < Count; ++i) {
        current[i] = device.readNode(Node(i));
        if (!saved) {
            if (current[i] == kAbsent) return false;
            state.original[i] = current[i];
        } else if (current[i] == kAbsent) {
            if (state.original[i] != kAbsent) missing = true;
        } else if (current[i] != state.before[i] && current[i] != state.after[i]) {
            // Another owner changed the node. Leave its new value alone.
            state.original[i] = kAbsent;
        }
    }

    const bool active = p && !missing;
    const auto goal = active ? targets(state.original, *p, loading) : state.original;
    if (active) {
        const auto next = Snapshot{state.original, current, goal}.encode();
        if (next.size() >= 92 || (record != next && !device.set(kSnapshot, next))) return false;
    }
    bool ok = !missing;
    for (size_t i = 0; i < Count; ++i) {
        if (goal[i] != kAbsent && current[i] != kAbsent && goal[i] != current[i] &&
            !device.writeNode(Node(i), goal[i])) ok = false;
    }
    if (!active && ok) return device.set(kSnapshot, "0");
    return ok;
}

bool update(Runtime& device, const char* key, uint64_t value) {
    std::string text = std::to_string(value);
    return device.property(key) == text || device.set(key, text);
}
}  // namespace

bool parseProfiles(const std::string& text, Profiles& profiles) {
    if (text.empty() || text.size() > 4096 || text.find('\0') != text.npos) return false;
    auto* parser = json_tokener_new_ex(8);
    if (!parser) return false;
    json_tokener_set_flags(parser, JSON_TOKENER_STRICT);
    auto* root = json_tokener_parse_ex(parser, text.c_str(), static_cast<int>(text.size()) + 1);
    bool ok = root && json_tokener_get_error(parser) == json_tokener_success &&
              json_object_is_type(root, json_type_object) && json_object_object_length(root) == 3 &&
              profile(root, "balanced", profiles[0]) && profile(root, "performance", profiles[1]) &&
              profile(root, "battery", profiles[2]) && !profiles[2].gameThermal &&
              !profiles[2].disableIdler;
    if (root) json_object_put(root);
    json_tokener_free(parser);
    return ok;
}

int parseNode(Node node, std::string_view text) {
    if (node == Idler && (text == "Y" || text == "N")) return text == "Y";
    if (node < BackCpus || node > RestrictedCpus) {
        int value;
        return number(text, value) && valid(node, value) ? value : kAbsent;
    }
    int mask = 0;
    while (!text.empty()) {
        const auto sep = text.find(',');
        auto token = text.substr(0, sep);
        int first = 0, last = 0;
        if (token.size() == 1) {
            first = last = token[0] - '0';
        } else if (token.size() == 3 && token[1] == '-') {
            first = token[0] - '0';
            last = token[2] - '0';
        } else {
            return kAbsent;
        }
        if (first < 0 || last > 7 || last < first) return kAbsent;
        for (int i = first; i <= last; ++i) mask |= 1 << i;
        if (sep == text.npos) break;
        text.remove_prefix(sep + 1);
        if (text.empty()) return kAbsent;
    }
    return mask ? mask : kAbsent;
}

std::string formatNode(Node node, int value) {
    if (node < BackCpus || node > RestrictedCpus) return std::to_string(value);
    std::string text;
    for (int cpu = 0; cpu < 8; ++cpu) {
        if (!(value & (1 << cpu))) continue;
        if (!text.empty()) text += ',';
        text += std::to_string(cpu);
    }
    return text;
}

bool apply(Runtime& device, const Profiles* profiles, Hint hint, uint64_t now) {
    const Profile* p = nullptr;
    if (profiles && hint.profile >= 1 && hint.profile <= 3 && now && hint.expiry > now &&
        hint.expiry - now <= 30000) p = &(*profiles)[hint.profile - 1];
    const auto start = p ? hint.loadingStart : 0;
    const auto end = device.loadingEnd(start, start ? std::min(hint.expiry, start + p->loadingMs) : 0);
    const bool loading = start && now >= start && now < end;
    bool ok = nodes(device, p, loading);
    bool pulse = device.limitUntil(ok && loading ? end : 0, now);
    // Never extend the framework deadline. The thermal daemon validates it
    // independently and automatically returns to daily settings on expiry.
    bool ufs = update(device, kUfs, ok && pulse && loading ? p->readAhead : 128);
    bool thermal = update(device, kThermal, ok && p && p->gameThermal ? hint.expiry : 0);
    return ok && pulse && ufs && thermal;
}

}  // namespace sagit::game

#ifdef __ANDROID__
namespace {
using namespace sagit::game;
constexpr std::array<const char*, Count> paths = {
    "/dev/stune/top-app/schedtune.boost",
    "/dev/stune/top-app/schedtune.prefer_idle",
    "/dev/stune/background/schedtune.boost",
    "/dev/cpuset/background/cpus",
    "/dev/cpuset/system-background/cpus",
    "/dev/cpuset/restricted/cpus",
    "/sys/module/adreno_idler/parameters/adreno_idler_active",
};

std::string readText(const char* path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    char data[4097];
    ssize_t n = read(fd, data, sizeof(data));
    close(fd);
    if (n <= 0 || n == sizeof(data)) return {};
    if (data[n - 1] == '\n') --n;
    return std::string(data, n);
}

bool writeText(const char* path, const std::string& text) {
    int fd = open(path, O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    const auto written = write(fd, text.c_str(), text.size());
    close(fd);
    return written == static_cast<ssize_t>(text.size());
}

class Device : public Runtime {
  public:
    int readNode(Node node) override {
        return parseNode(node, readText(paths[node]));
    }
    bool writeNode(Node node, int value) override {
        return writeText(paths[node], formatNode(node, value));
    }
    bool loadingVote(uint32_t durationMs) override {
        return writeText("/sys/module/sagit_game_vote/parameters/loading_ms",
                         std::to_string(durationMs));
    }
    std::string property(const char* key) override {
        char value[PROP_VALUE_MAX]{};
        __system_property_get(key, value);
        return value;
    }
    bool set(const char* key, const std::string& value) override {
        return __system_property_set(key, value.c_str()) == 0;
    }
};
}  // namespace

int main() {
    using namespace sagit::game;
    Device device;
    // Drop any previous instance's floor before requesting the remainder
    // of an in-progress load. The kernel rejects overlapping positive votes.
    device.limitUntil(0, nowMs());
    Profiles profiles{};
    const bool valid = parseProfiles(readText("/vendor/etc/powerhint.json"), profiles);
    if (!valid) __android_log_print(ANDROID_LOG_ERROR, "SagitGame", "Bad config, restoring daily");
    LeaseGate gate;
    const prop_info* active = nullptr;
    int previous = -1;
    bool retry = false;
    bool wasLoading = false;
    for (;;) {
        if (!active) active = __system_property_find(kActive);
        uint32_t serial = active ? __system_property_serial(active) : 0;
        const auto value = device.property(kActive);
        const auto now = nowMs();
        Hint hint = gate.parse(value, now, true);
        const bool ok = apply(device, valid ? &profiles : nullptr, hint, now);
        const int profile = valid ? hint.profile : 0;
        const bool loading = ok && device.loadingRemaining(now);
        if (profile != previous || loading != wasLoading || retry != !ok) {
            __android_log_print(ok ? ANDROID_LOG_INFO : ANDROID_LOG_WARN, "SagitGame",
                                "profile=%d loading=%d retry=%d", profile, loading, !ok);
        }
        previous = profile;
        wasLoading = loading;
        retry = !ok;
        if (!active) {
            sleep(1);
        } else {
            // Idle indefinitely between games. Recheck active leases on
            // suspend-aware time and wake immediately for a HAL change.
            uint64_t waitMs = 1000;
            if (profile) waitMs = std::min(waitMs, hint.expiry - now);
            if (loading) waitMs = std::min(waitMs, device.loadingRemaining(now));
            timespec timeout{static_cast<time_t>(waitMs / 1000),
                             static_cast<long>(waitMs % 1000) * 1000000L};
            uint32_t next;
            __system_property_wait(active, serial, &next, profile || retry ? &timeout : nullptr);
        }
    }
}
#endif
