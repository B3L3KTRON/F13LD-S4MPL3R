#include "LinkSync.h"

#if F13LD_HAS_LINK

#include <ableton/Link.hpp>

#include <atomic>
#include <chrono>

struct LinkSync::Impl
{
    ableton::Link link { 120.0 };
    std::atomic<int> peerCount { 0 };

    Impl()
    {
        link.setNumPeersCallback ([this] (std::size_t n) { peerCount.store (static_cast<int> (n)); });
    }
};

LinkSync::LinkSync() : impl (std::make_unique<Impl>()) {}
LinkSync::~LinkSync() { impl->link.enable (false); }

bool LinkSync::isAvailable() noexcept { return true; }

void LinkSync::setEnabled (bool shouldBeEnabled) { impl->link.enable (shouldBeEnabled); }
bool LinkSync::isEnabled() const noexcept { return impl->link.isEnabled(); }
int LinkSync::peers() const noexcept { return impl->peerCount.load(); }

void LinkSync::requestTempo (double bpm)
{
    auto state = impl->link.captureAppSessionState();
    state.setTempo (bpm, impl->link.clock().micros());
    impl->link.commitAppSessionState (state);
}

double LinkSync::sessionTempo() const
{
    return impl->link.captureAppSessionState().tempo();
}

bool LinkSync::transportForBlock (double outputLatencySeconds, double& beat, double& bpm) const noexcept
{
    if (! impl->link.isEnabled())
        return false;

    const auto state = impl->link.captureAudioSessionState();
    const auto when = impl->link.clock().micros()
                      + std::chrono::microseconds (static_cast<long long> (outputLatencySeconds * 1.0e6));
    beat = state.beatAtTime (when, 4.0);
    bpm = state.tempo();
    return true;
}

#else

struct LinkSync::Impl {};

LinkSync::LinkSync() = default;
LinkSync::~LinkSync() = default;
bool LinkSync::isAvailable() noexcept { return false; }
void LinkSync::setEnabled (bool) {}
bool LinkSync::isEnabled() const noexcept { return false; }
int LinkSync::peers() const noexcept { return 0; }
void LinkSync::requestTempo (double) {}
double LinkSync::sessionTempo() const { return 0.0; }
bool LinkSync::transportForBlock (double, double&, double&) const noexcept { return false; }

#endif
