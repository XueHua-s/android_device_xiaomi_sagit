// SPDX-License-Identifier: Apache-2.0
#include "thermal.h"

#include <cassert>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

using namespace sagit;

static void put(const std::string& path, const std::string& text) {
    std::ofstream out(path);
    out << text;
    out.close();
    assert(out);
}

static void testProfiles(const std::string& root) {
    const auto profiles = loadProfiles(".");
    assert(profiles.allowGame);
    const auto daily = profiles.daily;
    const auto game = profiles.game;
    assert(daily.warm == 750 && daily.hot == 800);
    assert(game.warm == 800 && game.hot == 850);
    assert(nextLevel(daily, Level::Normal, 749) == Level::Normal);
    assert(nextLevel(daily, Level::Normal, 750) == Level::Warm);
    assert(nextLevel(daily, Level::Normal, 800) == Level::Hot);
    assert(nextLevel(daily, Level::Hot, 750) == Level::Hot);
    assert(nextLevel(daily, Level::Hot, 749) == Level::Warm);
    assert(nextLevel(daily, Level::Warm, 700) == Level::Warm);
    assert(nextLevel(daily, Level::Warm, 699) == Level::Normal);
    assert(nextLevel(daily, Level::Normal, -1) == Level::Hot);
    assert(nextLevel(daily, Level::Hot, 600) == Level::Normal);
    assert(nextLevel(game, Level::Normal, 799) == Level::Normal);
    assert(nextLevel(game, Level::Normal, 800) == Level::Warm);
    assert(nextLevel(game, Level::Warm, 850) == Level::Hot);
    assert(nextLevel(game, Level::Hot, 800) == Level::Hot);

    GameLease lease;
    for (const char* bad : {"", "0", "-1", "1001x", " 1001", "18446744073709551616"}) {
        assert(!lease.active(bad, 1000));
    }
    assert(!lease.active("1001", 0));
    assert(!lease.active("31001", 1000));
    assert(!lease.active("31001", 1001));
    assert(lease.active("31000", 1000));
    assert(lease.active("31000", 30999));
    assert(!lease.active("31000", 31000));
    assert(!lease.active("31000", 31001));
    // Exiting or letting the lease expire at 82 C tightens the cap immediately.
    auto level = nextLevel(lease.active("12000", 10000) ? game : daily, Level::Normal, 820);
    assert(limitKhz(level) == 1804800);
    for (const char* value : {"0", "12000"}) {
        const auto limits = lease.active(value, 12000) ? game : daily;
        assert(limitKhz(nextLevel(limits, level, 820)) == 1497600);
    }

    assert(!loadProfiles(root).allowGame);
    assert(mkdir((root + "/daily").c_str(), 0700) == 0);
    assert(mkdir((root + "/game").c_str(), 0700) == 0);
    const auto dailyPath = root + "/daily/thermal-engine.conf";
    const auto gamePath = root + "/game/thermal-engine.conf";
    put(dailyPath, "warm_deci_c=700\nhot_deci_c=780\n");
    auto fallback = loadProfiles(root);
    assert(!fallback.allowGame && fallback.daily.warm == 700);
    for (const char* invalid : {"warm_deci_c=800\nhot_deci_c=851\n",
                                "warm_deci_c=800\nhot_deci_c=810\n",
                                "warm_deci_c=800\nhot_deci_c=-2147483648\n",
                                "warm_deci_c=800\nhot_deci_c=850\nunknown=1\n"}) {
        put(gamePath, invalid);
        assert(!loadProfiles(root).allowGame);
    }
    put(gamePath, "warm_deci_c=800\nhot_deci_c=850\n");
    assert(loadProfiles(root).allowGame);
    put(dailyPath, "warm_deci_c=760\nhot_deci_c=820\n");
    fallback = loadProfiles(root);
    assert(!fallback.allowGame && fallback.daily.warm == 750 && fallback.daily.hot == 800);
}

static void testSensors(const std::string& root) {
    Sensors sensors;
    assert(sensors.sample(root) == -1);
    // The zone indices deliberately differ from the TSENS client IDs.
    for (int id : {1, 2, 3, 4, 7, 8, 9, 10, 12, 13}) {
        const auto zone = root + "/thermal_zone" + std::to_string(20 - id);
        assert(mkdir(zone.c_str(), 0700) == 0);
        put(zone + "/type", "tsens_tz_sensor" + std::to_string(id) + "\n");
        put(zone + "/temp", "550\n");
    }
    const auto gpu = root + "/thermal_zone7";
    const auto cpu = root + "/thermal_zone19";
    put(gpu + "/temp", "850\n");
    assert(sensors.sample(root) == 850);
    put(cpu + "/temp", "860\n");
    assert(sensors.sample(root) == 860);
    for (const char* invalid : {"", "0", "90", "-1", "95000", "740xyz", "900\n800\n"}) {
        put(gpu + "/temp", invalid);
        assert(sensors.sample(root) == -1);
    }
    put(gpu + "/temp", "660\n");
    assert(sensors.sample(root) == 860);
    put(cpu + "/type", "tsens_tz_sensor13\n");
    assert(sensors.sample(root) == -1);
    assert(sensors.sample(root) == -1);
    put(cpu + "/type", "tsens_tz_sensor1\n");
    assert(sensors.sample(root) == 860);
    assert(unlink((cpu + "/temp").c_str()) == 0);
    assert(sensors.sample(root) == -1);
    put(cpu + "/temp", "660\n");
    assert(sensors.sample(root) == 660);

    const auto vote = root + "/vote";
    assert(!writeLimit(vote.c_str(), limitKhz(Level::Hot)));
    for (auto level : {Level::Hot, Level::Warm, Level::Normal}) {
        put(vote, "");
        assert(writeLimit(vote.c_str(), limitKhz(level)));
        std::string text;
        std::ifstream(vote) >> text;
        assert(text == std::to_string(limitKhz(level)));
    }
    assert(limitKhz(Level::Normal) == 0);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    testProfiles(argv[1]);
    testSensors(argv[1]);
    std::puts("sagit-thermal: profiles, leases, hysteresis, sensor recovery and votes passed");
}
