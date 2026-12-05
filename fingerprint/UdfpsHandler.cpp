//
// SPDX-FileCopyrightText: The LineageOS Project
// SPDX-License-Identifier: Apache-2.0
//

#define LOG_TAG "UdfpsHandler"
#include "UdfpsHandler.h"

#include "AncBackend.h"

#include <android/log.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <utility>

namespace meizu::fingerprint {
namespace {
constexpr char kFod[] = "/sys/devices/platform/main_touch.0/gesture/fod_en";
constexpr char kHbm[] = "/sys/kernel/display_drivers/hbm";
constexpr char kReady[] = "/sys/kernel/display_drivers/hbm_ready_status";
constexpr char kResult[] = "/sys/kernel/display_drivers/fp_result";

bool writeNode(const char* path, char value) {
    int fd;
    do { fd = open(path, O_WRONLY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
    if (fd < 0) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "Open %s: %s", path, strerror(errno));
        return false;
    }
    ssize_t size;
    do { size = write(fd, &value, 1); } while (size < 0 && errno == EINTR);
    int error = errno;
    close(fd);
    if (size == 1) return true;
    __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "Write %s=%c: %s", path, value,
                        size < 0 ? strerror(error) : "short write");
    return false;
}

bool setFod(bool enabled) { return writeNode(kFod, enabled ? '1' : '0'); }
bool setHbm(bool enabled) { return writeNode(kHbm, enabled ? '6' : '7'); }
bool setResult(bool authenticated) { return writeNode(kResult, authenticated ? '1' : '0'); }

bool isReady() {
    int fd;
    do { fd = open(kReady, O_RDONLY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
    if (fd < 0) return false;
    char value = 0;
    ssize_t size;
    do { size = read(fd, &value, 1); } while (size < 0 && errno == EINTR);
    close(fd);
    return size == 1 && value == '1';
}

}  // namespace

UdfpsHandler::UdfpsHandler(AncBackend& backend)
    : mBackend(backend), mThread([this] { waitForReady(); }) {}

UdfpsHandler::~UdfpsHandler() {
    {
        std::lock_guard lock(mMutex);
        mStopped = true;
    }
    mCondition.notify_all();
    mThread.join();
}

void UdfpsHandler::setReadyCallback(ReadyCallback callback) {
    std::lock_guard lock(mMutex);
    mCallback = std::move(callback);
}

bool UdfpsHandler::beginOperation() {
    std::lock_guard lock(mStateMutex);
    if (!pointerUpLocked() || !setResult(false)) return false;
    return setFod(true);
}

void UdfpsHandler::finishOperation(bool authenticated) {
    std::lock_guard lock(mStateMutex);
    // The kernel uses fp_result to choose normal brightness or AOD on exit.
    setResult(authenticated);
    pointerUpLocked();
    setFod(false);
}

void UdfpsHandler::invalidateReady() {
    {
        std::lock_guard lock(mMutex);
        ++mEpoch;
        mWaiting = false;
    }
    mCondition.notify_all();
}

bool UdfpsHandler::pointerDown(uint64_t epoch, int32_t pointerId, int32_t x, int32_t y,
                                   float minor, float major) {
    std::lock_guard stateLock(mStateMutex);
    if (mPointerId == pointerId) {
        std::lock_guard readyLock(mMutex);
        mEpoch = epoch;
        mWaiting = !mReadySent;
        mCondition.notify_all();
        return true;
    }
    if (!pointerUpLocked() || !setResult(false)) return false;
    mPointerId = pointerId;
    mReadySent = false;
    mMayBeOn = true;
    mBackend.pointerDown(pointerId, x, y, minor, major);
    if (!setHbm(true)) {
        pointerUpLocked();
        return false;
    }
    {
        std::lock_guard lock(mMutex);
        mEpoch = epoch;
        mWaiting = true;
    }
    mCondition.notify_all();
    return true;
}

void UdfpsHandler::pointerUp(int32_t id) {
    std::lock_guard lock(mStateMutex);
    if (id < 0 || id == mPointerId) pointerUpLocked();
}

bool UdfpsHandler::pointerUpLocked() {
    bool success = true;
    invalidateReady();
    if (mPointerId >= 0) {
        int32_t id = mPointerId;
        mPointerId = -1;
        mBackend.pointerUp(id);
    }
    if (mMayBeOn) {
        if (setHbm(false)) mMayBeOn = false;
        else success = false;
    }
    mReadySent = false;
    return success;
}

bool UdfpsHandler::containsPoint(float x, float y) const {
    return x >= 0 && x < 1264 && y >= 0 && y < 2780;
}

bool UdfpsHandler::consumeReady(uint64_t epoch) {
    std::lock_guard stateLock(mStateMutex);
    std::lock_guard readyLock(mMutex);
    if (epoch != mEpoch || mReadySent || mPointerId < 0) return false;
    mReadySent = true;
    return true;
}

void UdfpsHandler::waitForReady() {
    using namespace std::chrono_literals;
    std::unique_lock lock(mMutex);
    while (!mStopped) {
        mCondition.wait(lock, [this] { return mStopped || mWaiting; });
        if (mStopped) return;
        uint64_t epoch = mEpoch;
        auto deadline = std::chrono::steady_clock::now() + 750ms;
        while (mWaiting && mEpoch == epoch && !mStopped) {
            lock.unlock();
            bool ready = isReady();
            lock.lock();
            if (!mWaiting || mEpoch != epoch || mStopped) break;
            if (ready || std::chrono::steady_clock::now() >= deadline) {
                mWaiting = false;
                auto callback = mCallback;
                lock.unlock();
                if (callback) callback(epoch, ready);
                lock.lock();
                break;
            }
            mCondition.wait_for(lock, 5ms);
        }
    }
}

}  // namespace meizu::fingerprint
