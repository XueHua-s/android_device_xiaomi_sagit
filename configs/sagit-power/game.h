// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "game-lease.h"

#include <array>

namespace sagit::game {

constexpr char kSnapshot[] = "vendor.sagit.game.snapshot";
constexpr char kThermal[] = "vendor.sagit.thermal.game_until_ms";
constexpr char kUfs[] = "vendor.sagit.game.ufs";

struct Profile {
    int topBoost;
    int backgroundBoost;
    int cpuMask;
    bool gameThermal;
    bool disableIdler;
    int loadingBoost;
    int loadingMs;
    int readAhead;
};

using Profiles = std::array<Profile, 3>;

bool parseProfiles(const std::string& text, Profiles& profiles);

enum Node : size_t { TopBoost, PreferIdle, BackBoost, BackCpus, SystemCpus, RestrictedCpus, Idler, Count };
using Values = std::array<int, Count>;
constexpr int kAbsent = -101;

int parseNode(Node node, std::string_view text);
std::string formatNode(Node node, int value);

class Runtime {
  public:
    virtual ~Runtime() = default;
    virtual int readNode(Node node) = 0;
    virtual bool writeNode(Node node, int value) = 0;
    virtual bool loadingVote(uint32_t durationMs) = 0;
    virtual std::string property(const char* key) = 0;
    virtual bool set(const char* key, const std::string& value) = 0;

    // Profile changes and lease renewals may shorten an existing loading
    // edge. They must never extend it or submit a second nonzero request.
    uint64_t loadingEnd(uint64_t start, uint64_t deadline) {
        if (start != edge_ || deadline < end_) end_ = deadline;
        edge_ = start;
        return end_;
    }

    uint64_t loadingRemaining(uint64_t now) const { return end_ > now ? end_ - now : 0; }

    bool limitUntil(uint64_t deadline, uint64_t now) {
        if (deadline == previousDeadline_) return true;
        if (deadline && previousDeadline_ != UINT64_MAX && previousDeadline_ > now) return true;
        uint64_t remaining = deadline > now ? deadline - now : 0;
        if (remaining > 5000 || !loadingVote(static_cast<uint32_t>(remaining))) return false;
        previousDeadline_ = deadline;
        return true;
    }

  private:
    uint64_t edge_ = 0;
    uint64_t end_ = 0;
    uint64_t previousDeadline_ = UINT64_MAX;
};

bool apply(Runtime& device, const Profiles* profiles, Hint hint, uint64_t now);

}  // namespace sagit::game
