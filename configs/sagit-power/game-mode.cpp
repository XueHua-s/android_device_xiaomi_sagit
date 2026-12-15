// SPDX-License-Identifier: Apache-2.0
#include "game-lease.h"

#include <aidl/android/hardware/power/Mode.h>
#include <android/log.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <sys/system_properties.h>
#include <thread>

namespace aidl::android::hardware::power::impl {
namespace {
using namespace sagit::game;

// Poll only while GAME is asserted. GAME may arrive before the framework
// publishes the lease, and later renewals need no additional Binder calls.
class Bridge {
  public:
    Bridge() {
        publish(Hint{});
        worker_ = std::thread([this] { run(); });
    }

    ~Bridge() {
        {
            std::lock_guard lock(mutex_);
            stop_ = true;
        }
        changed_.notify_one();
        worker_.join();
    }

    void set(Mode mode, bool enabled) {
        {
            std::lock_guard lock(mutex_);
            if (mode == Mode::GAME) {
                modes_.setGame(enabled);
            } else {
                modes_.setLoading(enabled, nowMs());
            }
        }
        changed_.notify_one();
    }

  private:
    bool publish(const Hint& hint) {
        const auto value = hint.encode();
        if (published_ == value) return true;
        if (__system_property_set(kActive, value.c_str()) != 0) {
            if (!failed_) __android_log_print(ANDROID_LOG_WARN, "SagitPower", "Hint write failed");
            failed_ = true;
            return false;
        }
        failed_ = false;
        published_ = value;
        return true;
    }

    void run() {
        std::unique_lock lock(mutex_);
        while (!stop_) {
            char lease[PROP_VALUE_MAX]{};
            if (modes_.game()) __system_property_get("sys.sagit.game.lease", lease);
            const bool ok = publish(modes_.current(lease, nowMs()));
            if (ok && !modes_.game()) {
                changed_.wait(lock);
            } else {
                changed_.wait_for(lock, std::chrono::seconds(1));
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    Modes modes_;
    std::string published_;
    bool failed_ = false;
    bool stop_ = false;
    std::thread worker_;
};

Bridge& bridge() {
    static Bridge instance;
    return instance;
}
}  // namespace

void initDeviceSpecificModes() {
    (void)bridge();
}

bool isDeviceSpecificModeSupported(Mode mode, bool* supported) {
    if (mode != Mode::GAME && mode != Mode::GAME_LOADING) return false;
    *supported = true;
    return true;
}

bool setDeviceSpecificMode(Mode mode, bool enabled) {
    if (mode != Mode::GAME && mode != Mode::GAME_LOADING) return false;
    bridge().set(mode, enabled);
    return true;
}

}  // namespace aidl::android::hardware::power::impl
