//
// SPDX-FileCopyrightText: The LineageOS Project
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace meizu::fingerprint {

class AncBackend;

class UdfpsHandler final {
  public:
    using ReadyCallback = std::function<void(uint64_t epoch, bool ready)>;

    explicit UdfpsHandler(AncBackend& backend);
    ~UdfpsHandler();
    void setReadyCallback(ReadyCallback callback);
    bool beginOperation();
    void finishOperation(bool authenticated = false);
    bool containsPoint(float x, float y) const;
    bool pointerDown(uint64_t epoch, int32_t id, int32_t x, int32_t y, float minor, float major);
    // With no ID, release whichever pointer is active (cancel, close or display off).
    void pointerUp(int32_t id = -1);
    // Binder can invalidate a press while the panel is waiting for illumination.
    void invalidateReady();
    // Called on the session executor before acting on a ready or timeout callback.
    bool consumeReady(uint64_t epoch);

  private:
    void waitForReady();
    bool pointerUpLocked();
    AncBackend& mBackend;
    std::mutex mStateMutex;
    int32_t mPointerId = -1;
    bool mMayBeOn = false;
    bool mReadySent = false;
    std::mutex mMutex;
    std::condition_variable mCondition;
    uint64_t mEpoch = 0;
    bool mWaiting = false;
    bool mStopped = false;
    ReadyCallback mCallback;
    std::thread mThread;
};

}  // namespace meizu::fingerprint
