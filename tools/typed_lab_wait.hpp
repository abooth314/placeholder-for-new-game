#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

namespace curved::activation_lab {
// Tool-only, scoped polling delay. Own one instance on the polling thread and
// reuse it across waits. This does not change process/system timer resolution,
// request a periodic timer, busy-spin, or alter the GPU work submitted per poll.
class PollWait {
public:
    explicit PollWait(bool high_resolution=false):high_resolution_(high_resolution),owner_(std::this_thread::get_id()) {
        if(!high_resolution_)return;
#ifdef _WIN32
#if defined(_WIN32_WINNT) && _WIN32_WINNT >= 0x0600
#ifdef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
        constexpr DWORD flags=CREATE_WAITABLE_TIMER_HIGH_RESOLUTION;
#else
        // The documented API flag's numeric value for older MinGW headers.
        // Keep this local instead of changing Windows feature/macro settings.
        constexpr DWORD flags=0x00000002UL;
#endif
        timer_=CreateWaitableTimerExW(nullptr,nullptr,flags,TIMER_MODIFY_STATE|SYNCHRONIZE);
        if(!timer_)windows_failure("CreateWaitableTimerExW(high resolution)",GetLastError());
#else
        throw std::runtime_error("High-resolution polling requires a Windows API target of0x0600 or later");
#endif
#else
        throw std::runtime_error("High-resolution polling requires a Windows waitable timer");
#endif
    }
    ~PollWait() noexcept {
#ifdef _WIN32
        if(timer_)CloseHandle(timer_);
#endif
    }
    PollWait(const PollWait&)=delete;
    PollWait&operator=(const PollWait&)=delete;
    PollWait(PollWait&&)=delete;
    PollWait&operator=(PollWait&&)=delete;

    void pause() {
        const auto started=std::chrono::steady_clock::now();
        if(!high_resolution_) {
            // Preserve the original laboratory polling delay exactly when the
            // explicit opt-in is absent; only timing/count observations are new.
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } else {
            if(std::this_thread::get_id()!=owner_)
                throw std::logic_error("High-resolution PollWait must stay on its owning thread");
#ifdef _WIN32
            LARGE_INTEGER due{};due.QuadPart=-10000LL; // Relative1ms in100ns units.
            if(!SetWaitableTimer(timer_,&due,0,nullptr,nullptr,FALSE))
                windows_failure("SetWaitableTimer(high resolution)",GetLastError());
            const DWORD result=WaitForSingleObject(timer_,INFINITE);
            if(result==WAIT_FAILED)windows_failure("WaitForSingleObject(high-resolution timer)",GetLastError());
            if(result!=WAIT_OBJECT_0)
                throw std::runtime_error("Unexpected high-resolution timer wait result="+std::to_string(result));
#else
            // Constructor rejects this mode before any pause can be called.
            throw std::logic_error("Unavailable high-resolution polling timer");
#endif
        }
        wait_seconds_+=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
        ++wait_count_;
    }

    bool high_resolution() const noexcept {return high_resolution_;}
    std::uint64_t wait_count() const noexcept {return wait_count_;}
    double wait_seconds() const noexcept {return wait_seconds_;}

private:
#ifdef _WIN32
    [[noreturn]] static void windows_failure(const char *operation,DWORD error) {
        throw std::system_error(static_cast<int>(error),std::system_category(),operation);
    }
    HANDLE timer_=nullptr;
#endif
    bool high_resolution_;
    std::thread::id owner_;
    std::uint64_t wait_count_=0;
    double wait_seconds_=0;
};
} // namespace curved::activation_lab
