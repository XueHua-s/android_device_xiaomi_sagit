// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <time.h>

namespace sagit::game {

constexpr char kActive[] = "vendor.sagit.game.active";

#ifdef __ANDROID__
inline uint64_t nowMs() {
    timespec ts{};
    if (clock_gettime(CLOCK_BOOTTIME, &ts) != 0) return 0;
    return ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000;
}
#endif

template <typename T>
bool number(std::string_view text, T& value) {
    if (text.empty()) return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

struct Hint {
    int profile = 0;
    uint64_t expiry = 0;
    uint64_t loadingStart = 0;

    std::string encode() const {
        return std::to_string(profile) + ":" + std::to_string(expiry) + ":" +
               std::to_string(loadingStart);
    }
};

// The system_server lease is profile:deadline. The HAL adds the original
// loading edge. A renewal changes only the deadline, never the load window.
class LeaseGate {
  public:
    Hint parse(std::string_view text, uint64_t now, bool fromHal) {
        if (!now || text.size() < 3 || text[0] < '1' || text[0] > '3' || text[1] != ':') {
            return {};
        }
        Hint hint;
        hint.profile = text[0] - '0';
        text.remove_prefix(2);
        const auto sep = text.find(':');
        if (fromHal != (sep != text.npos)) return {};
        if (!number(text.substr(0, sep), hint.expiry) || hint.expiry <= now ||
            hint.expiry == rejected_) return {};
        if (hint.expiry - now > 30000) {
            rejected_ = hint.expiry;
            return {};
        }
        if (fromHal && (!number(text.substr(sep + 1), hint.loadingStart) ||
                        hint.loadingStart > now)) return {};
        return hint;
    }

  private:
    uint64_t rejected_ = 0;
};

class Modes {
  public:
    void setGame(bool enabled) {
        game_ = enabled;
        if (!enabled) setLoading(false, 0);
    }

    void setLoading(bool enabled, uint64_t now) {
        if (!enabled) {
            start_ = 0;
        } else if (!loading_ && now && (!lastStart_ || now - lastStart_ >= 15000)) {
            start_ = lastStart_ = now;
        }
        loading_ = enabled;
    }

    bool game() const { return game_; }

    Hint current(std::string_view lease, uint64_t now) {
        if (!game_) return {};
        auto hint = gate_.parse(lease, now, false);
        if (hint.profile && start_ && now >= start_ && now - start_ < 5000) {
            hint.loadingStart = start_;
        }
        return hint;
    }

  private:
    LeaseGate gate_;
    bool game_ = false;
    bool loading_ = false;
    uint64_t start_ = 0;
    uint64_t lastStart_ = 0;
};

}  // namespace sagit::game
