// SPDX-License-Identifier: Apache-2.0
#include "game.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>

using namespace sagit::game;

constexpr Values daily{5, 0, 0, 3, 15, 15, 1};

class Fake : public Runtime {
  public:
    Values values = daily;
    std::map<std::string, std::string> properties;
    uint32_t duration = 0;
    int votes = 0;
    bool failVote = false;
    Node failNode = Count;
    bool failSnapshot = false;

    int readNode(Node node) override { return values[node]; }
    bool writeNode(Node node, int value) override {
        if (node == failNode) return false;
        values[node] = parseNode(node, formatNode(node, value));
        assert(values[node] == value);
        return true;
    }
    bool loadingVote(uint32_t ms) override {
        assert(ms <= 5000);
        if (failVote) return false;
        ++votes;
        duration = ms;
        return true;
    }
    std::string property(const char* key) override { return properties[key]; }
    bool set(const char* key, const std::string& value) override {
        assert(value.size() < 92);
        if (failSnapshot && std::string(key) == kSnapshot) return false;
        properties[key] = value;
        return true;
    }
};

static Profiles readConfig() {
    std::ifstream file("powerhint.json");
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    Profiles p{};
    assert(parseProfiles(text, p));
    assert(!parseProfiles("{}", p));
    assert(!parseProfiles(text + "junk", p));
    for (const auto* value : {"-1", "6000", "true", "1.0", "999999999999999999999"}) {
        auto bad = text;
        bad.replace(bad.find("2500"), 4, value);
        assert(!parseProfiles(bad, p));
    }
    assert(parseProfiles(text, p));
    return p;
}

static void testModes() {
    Modes m;
    assert(!m.current("2:40000", 10000).profile);
    m.setLoading(true, 10000);
    m.setGame(true);
    assert(!m.current("0:0", 10000).profile);
    assert(m.current("2:40000", 10000).encode() == "2:40000:10000");
    m.setLoading(true, 11000);
    assert(m.current("2:41000", 11000).loadingStart == 10000);
    m.setLoading(false, 12000);
    m.setLoading(true, 12001);
    assert(m.current("2:41000", 12001).loadingStart == 0);
    m.setLoading(false, 12002);
    m.setLoading(true, 26000);
    assert(m.current("1:41000", 26000).encode() == "1:41000:26000");
    assert(m.current("1:41000", 31000).loadingStart == 0);
    m.setGame(false);
    assert(m.current("1:41000", 32000).encode() == "0:0:0");
    m.setGame(true);
    assert(m.current("1:41000", 32000).loadingStart == 0);
    assert(m.current("1:41000", 41000).profile == 0);
    assert(m.current("2:72000", 41000).profile == 0);
    assert(m.current("2:72000", 42000).profile == 0);
    for (auto value : {"", "0:2000", "4:2000", "1:-2", "1:2a", "1:2000:1", "1:20000000000000000000"}) {
        assert(!m.current(value, 1000).profile);
    }
    LeaseGate gate;
    for (auto value : {"", "1:2000", "1:2000:1001", "01:2000:0", "1:2000:1:a", "1:2000:-1"}) {
        assert(!gate.parse(value, 1000, true).profile);
    }
    assert(gate.parse("3:2000:0", 1000, true).profile == 3);
    assert(gate.parse("3:2000:0", 2000, true).profile == 0);
}

static void testProfiles(const Profiles& profiles) {
    for (int id = 1; id <= 3; ++id) {
        Fake d;
        const auto& p = profiles[id - 1];
        Hint h{id, 40000, 10000};
        assert(apply(d, &profiles, h, 10000));
        assert(d.duration == static_cast<uint32_t>(p.loadingMs));
        assert(d.votes == 1);
        assert(d.loadingRemaining(10000) == static_cast<uint64_t>(p.loadingMs));
        assert(apply(d, &profiles, h, 10200));
        assert(d.votes == 1);
        assert(d.values[TopBoost] == p.loadingBoost && d.values[PreferIdle] == 1);
        assert(d.values[BackBoost] == p.backgroundBoost && d.values[BackCpus] == p.cpuMask);
        assert(d.values[Idler] == (id == 3));
        assert(d.property(kUfs) == std::to_string(p.readAhead));
        assert(d.property(kThermal) == (id == 3 ? "0" : "40000"));
        h.expiry += 500;
        assert(apply(d, &profiles, h, 10000 + p.loadingMs));
        assert(d.votes == 2 && d.duration == 0);
        assert(d.values[TopBoost] == p.topBoost && d.values[PreferIdle] == 0);
        assert(d.property(kUfs) == "128");
        assert(d.property(kThermal) == (id == 3 ? "0" : "40500"));
        assert(apply(d, &profiles, h, h.expiry));
        assert(d.values == daily && d.property(kSnapshot) == "0");
        assert(d.property(kThermal) == "0");
    }
}

static void testRecovery(const Profiles& profiles) {
    const Hint game{2, 40000, 10000};
    Fake d;
    d.values = {8, 1, -70, 1, 7, 3, 0};
    auto original = d.values;
    assert(apply(d, &profiles, game, 10000));
    assert(d.values[BackBoost] == -70 && d.values[SystemCpus] == 7);
    assert(apply(d, &profiles, {3, 40000, 0}, 11000));
    assert(d.values[Idler] == 0 && d.values[TopBoost] == 8);
    assert(apply(d, nullptr, game, 12000));  // missing config on restart
    assert(d.values == original && d.property(kUfs) == "128" && d.property(kThermal) == "0");

    d = Fake{};
    assert(d.limitUntil(0, 12000));
    assert(apply(d, &profiles, game, 12000));  // restart halfway through loading
    assert(d.duration == 2000);
    assert(apply(d, &profiles, {}, 12100));
    assert(d.duration == 0 && d.values == daily);
    d = Fake{};
    assert(apply(d, &profiles, {3, 40000, 10000}, 10000));
    assert(apply(d, &profiles, game, 10500));
    assert(d.votes == 1 && d.duration == 1000);
    assert(apply(d, &profiles, game, 11000));
    assert(d.votes == 2 && d.duration == 0 && d.property(kUfs) == "128");
    d = Fake{};
    d.values[TopBoost] = kAbsent;
    assert(!apply(d, &profiles, game, 10500));
    assert(d.duration == 0 && d.property(kThermal) == "0");
    d = Fake{};
    d.failVote = true;
    assert(!apply(d, &profiles, game, 10100));
    assert(d.property(kUfs) == "128");
    d.failVote = false;
    assert(apply(d, &profiles, {2, 11000, 10000}, 10500));
    assert(d.duration == 500);  // shortened by the framework deadline
    d = Fake{};
    d.failSnapshot = true;
    assert(!apply(d, &profiles, game, 10000));
    assert(d.values == daily);
    d.failSnapshot = false;
    d.failNode = BackBoost;
    assert(!apply(d, &profiles, game, 10100));
    assert(d.property(kUfs) == "128" && d.property(kThermal) == "0");
    d.failNode = Count;
    assert(apply(d, &profiles, {}, 11000));  // partial transition then HAL restart
    assert(d.values == daily);
    assert(apply(d, &profiles, game, 11000));
    d.values[TopBoost] = 17;  // external owner
    d.values[Idler] = kAbsent;
    assert(!apply(d, &profiles, {}, 11100));
    assert(d.property(kSnapshot) != "0");
    d.values[Idler] = 0;
    assert(apply(d, &profiles, {}, 12000));
    assert(d.values[TopBoost] == 17 && d.values[Idler] == 1);
    assert(d.property(kSnapshot) == "0");
    assert(parseNode(BackCpus, "0-3,6-7") == 207);
    for (auto bad : {"", "8", "7-2", "2,", "-1", "9-9", "0,,"}) {
        assert(parseNode(BackCpus, bad) == kAbsent);
    }
    assert(parseNode(Idler, "Y") == 1 && parseNode(Idler, "N") == 0);
    for (int mask = 1; mask <= 255; ++mask) {
        assert(parseNode(BackCpus, formatNode(BackCpus, mask)) == mask);
    }
}

int main() {
    const auto profiles = readConfig();
    testModes();
    testProfiles(profiles);
    testRecovery(profiles);
    std::puts("sagit-game: config, mode ordering, expiry, three profiles and recovery passed");
}
