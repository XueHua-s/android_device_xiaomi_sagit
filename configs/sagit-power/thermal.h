// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace sagit {

struct Thresholds {
    int warm;
    int hot;
};

struct Profiles {
    Thresholds daily{750, 800};
    Thresholds game{800, 850};
    bool allowGame = false;
};

Profiles loadProfiles(const std::string& root);

// A new deadline is required after expiration or an out-of-range request.
class GameLease {
  public:
    bool active(std::string_view value, uint64_t nowMs);

  private:
    uint64_t rejected_ = 0;
};

class Sensors {
  public:
    // Returns the highest TSENS temperature in tenths of a degree or -1.
    int sample(const std::string& root);

  private:
    bool discover(const std::string& root);
    std::array<std::string, 10> zones_;
    bool ready_ = false;
};

enum class Level { Normal, Warm, Hot };

Level nextLevel(Thresholds thresholds, Level previous, int temperature);
int limitKhz(Level level);
bool writeLimit(const char* path, int khz);

}  // namespace sagit
