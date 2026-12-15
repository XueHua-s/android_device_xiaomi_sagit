// SPDX-License-Identifier: Apache-2.0
#include "thermal.h"

#include <algorithm>
#include <charconv>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#include <sys/system_properties.h>
#include <time.h>
#endif

namespace sagit {
namespace {

// msm8998.dtsi CPU mitigation profiles 0..7 and GPU aliases gpu_1, gpu.
// Thermal zone indices are assigned at probe time and are not sensor IDs.
constexpr std::array<std::string_view, 10> kSensors = {
    "tsens_tz_sensor1", "tsens_tz_sensor2", "tsens_tz_sensor3", "tsens_tz_sensor4",
    "tsens_tz_sensor7", "tsens_tz_sensor8", "tsens_tz_sensor9", "tsens_tz_sensor10",
    "tsens_tz_sensor12", "tsens_tz_sensor13",
};

std::string readText(const std::string& path) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    char buffer[128];
    ssize_t count = read(fd, buffer, sizeof(buffer));
    close(fd);
    if (count <= 0 || count == sizeof(buffer)) return {};
    if (buffer[count - 1] == '\n') --count;
    return std::string(buffer, count);
}

template <typename T>
bool decimal(std::string_view text, T* value) {
    if (text.empty()) return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, *value);
    return result.ec == std::errc{} && result.ptr == end;
}

// These two keys belong only to this supplemental service. Refuse to
// relax the built-in ceilings, even when the installed file is malformed.
bool loadThresholds(const std::string& path, Thresholds* limits) {
    const std::string text = readText(path);
    constexpr std::string_view warm = "warm_deci_c=";
    constexpr std::string_view hot = "\nhot_deci_c=";
    const auto sep = text.find(hot);
    if (text.find(warm) != 0 || sep == std::string::npos) return false;
    const std::string_view view(text);
    Thresholds next{};
    if (!decimal(view.substr(warm.size(), sep - warm.size()), &next.warm) ||
        !decimal(view.substr(sep + hot.size()), &next.hot) ||
        next.warm < 500 || next.warm > limits->warm ||
        next.hot > limits->hot || next.hot < next.warm + 50) {
        return false;
    }
    *limits = next;
    return true;
}

}  // namespace

Profiles loadProfiles(const std::string& root) {
    Profiles profiles;
    profiles.allowGame = loadThresholds(root + "/daily/thermal-engine.conf", &profiles.daily) &&
                         loadThresholds(root + "/game/thermal-engine.conf", &profiles.game);
    return profiles;
}

bool GameLease::active(std::string_view value, uint64_t nowMs) {
    uint64_t until;
    if (!decimal(value, &until) || until <= nowMs || !nowMs || until == rejected_) return false;
    if (until - nowMs > 30000) {
        rejected_ = until;
        return false;
    }
    return true;
}

bool Sensors::discover(const std::string& root) {
    DIR* dir = opendir(root.c_str());
    if (!dir) return false;
    zones_.fill({});
    size_t found = 0;
    while (auto* entry = readdir(dir)) {
        if (std::string_view(entry->d_name).find("thermal_zone") != 0) continue;
        const auto path = root + "/" + entry->d_name;
        const auto type = readText(path + "/type");
        const auto sensor = std::find(kSensors.begin(), kSensors.end(), type);
        if (sensor == kSensors.end()) continue;
        auto& zone = zones_[sensor - kSensors.begin()];
        if (!zone.empty()) {
            found = 0;
            break;
        }
        zone = path;
        ++found;
    }
    closedir(dir);
    return found == zones_.size();
}

int Sensors::sample(const std::string& root) {
    if (!ready_) ready_ = discover(root);
    if (!ready_) return -1;
    int peak = 0;
    for (size_t i = 0; i < zones_.size(); ++i) {
        int value;
        // TYPE3 passes raw deci-degrees through thermal_core. Reject changes
        // to zone identity or units and retry discovery on the next sample.
        if (readText(zones_[i] + "/type") != kSensors[i] ||
            !decimal(readText(zones_[i] + "/temp"), &value) ||
            value < 150 || value > 1500) {
            ready_ = false;
            return -1;
        }
        peak = std::max(peak, value);
    }
    return peak;
}

Level nextLevel(Thresholds limits, Level previous, int temperature) {
    constexpr int hysteresis = 50;
    if (temperature < 0 || temperature >= limits.hot ||
        (previous == Level::Hot && temperature >= limits.hot - hysteresis)) {
        return Level::Hot;
    }
    if (temperature >= limits.warm ||
        (previous != Level::Normal && temperature >= limits.warm - hysteresis)) {
        return Level::Warm;
    }
    return Level::Normal;
}

int limitKhz(Level level) {
    // Only vote on the supplemental big-cluster ceiling. The kernel rounds
    // down to a supported OPP. Zero withdraws just this service's vote.
    if (level == Level::Hot) return 1497600;
    if (level == Level::Warm) return 1804800;
    return 0;
}

bool writeLimit(const char* path, int khz) {
    const auto value = std::to_string(khz);
    int fd = open(path, O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return false;
    ssize_t count = write(fd, value.data(), value.size());
    close(fd);
    return count == static_cast<ssize_t>(value.size());
}

}  // namespace sagit

#ifdef __ANDROID__
int main() {
    using namespace sagit;
    constexpr char tag[] = "SagitThermal";
    constexpr char vote[] = "/sys/module/sagit_thermal_vote/parameters/big_max_khz";
    const auto profiles = loadProfiles("/vendor/etc/sagit");
    if (!profiles.allowGame) {
        __android_log_print(ANDROID_LOG_WARN, tag, "Missing or invalid config, daily only");
    }
    GameLease lease;
    Sensors sensors;
    Level level = Level::Hot;
    int applied = -1;
    bool writeFailed = false;
    bool lastGame = false;
    bool lastFault = false;
    for (;;) {
        char value[PROP_VALUE_MAX]{};
        timespec ts{};
        __system_property_get("vendor.sagit.thermal.game_until_ms", value);
        const bool game = profiles.allowGame && clock_gettime(CLOCK_BOOTTIME, &ts) == 0 &&
                          lease.active(value, ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000);
        const int peak = sensors.sample("/sys/class/thermal");
        level = nextLevel(game ? profiles.game : profiles.daily, level, peak);
        const int requested = limitKhz(level);
        const bool fault = peak < 0;
        if (game != lastGame || fault != lastFault || (requested != applied && !writeFailed)) {
            __android_log_print(fault ? ANDROID_LOG_WARN : ANDROID_LOG_INFO, tag,
                                "profile=%s peak_deci_c=%d requested_khz=%d",
                                game ? "game" : "daily", peak, requested);
        }
        lastGame = game;
        lastFault = fault;
        if (requested != applied || writeFailed) {
            if (writeLimit(vote, requested)) {
                applied = requested;
                if (writeFailed) __android_log_print(ANDROID_LOG_INFO, tag, "Vote recovered");
                writeFailed = false;
            } else {
                if (!writeFailed) __android_log_print(ANDROID_LOG_WARN, tag, "Vote failed, retrying");
                writeFailed = true;
            }
        }
        // No wake locks or wakeup alarms. The factory protections run
        // independently while this service sleeps or the device suspends.
        const bool active = game || level != Level::Normal || writeFailed;
        sleep(fault ? 5 : (active ? 1 : (peak >= 600 ? 2 : 5)));
    }
}
#endif
