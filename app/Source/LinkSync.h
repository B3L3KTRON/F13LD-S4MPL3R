#pragma once

#include <memory>

/** Ableton Link: shares tempo and beat phase with other apps on the network.
    Built only when F13LD_WITH_LINK is on (Link is GPLv2+ or under Ableton's
    proprietary license). Without it, every call is a harmless no-op. */
class LinkSync
{
public:
    LinkSync();
    ~LinkSync();

    static bool isAvailable() noexcept;

    void setEnabled (bool shouldBeEnabled);
    bool isEnabled() const noexcept;
    int peers() const noexcept;

    /** Message thread: propose a new tempo to the session. */
    void requestTempo (double bpm);
    /** Message thread: the session's tempo. */
    double sessionTempo() const;

    /** Audio thread: beat (quantum 4) and tempo at the moment this block is heard. */
    bool transportForBlock (double outputLatencySeconds, double& beat, double& bpm) const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
