#pragma once

#include <cstdint>

namespace f13ld
{

/** Small, fast, seedable random generator (SplitMix64).
    Real-time safe: no allocation, no locks. Every object in the engine owns
    its own Rng, so a session seed can reproduce a whole performance. */
class Rng
{
public:
    explicit Rng (std::uint64_t seed = 0x9E3779B97F4A7C15ull) noexcept : state (seed) {}

    void reseed (std::uint64_t seed) noexcept { state = seed; }

    std::uint64_t next() noexcept
    {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    /** Uniform in [0, 1). */
    double uniform() noexcept { return static_cast<double> (next() >> 11) * (1.0 / 9007199254740992.0); }

    double range (double lo, double hi) noexcept { return lo + (hi - lo) * uniform(); }

    /** Uniform integer in [0, n). Returns 0 for n <= 0. */
    int below (int n) noexcept { return n > 0 ? static_cast<int> (next() % static_cast<std::uint64_t> (n)) : 0; }

    bool chance (double probability) noexcept { return uniform() < probability; }

private:
    std::uint64_t state;
};

/** Derives a well-mixed child seed, e.g. one per player from the session seed. */
inline std::uint64_t deriveSeed (std::uint64_t base, std::uint64_t salt) noexcept
{
    Rng r (base ^ (salt * 0xD1B54A32D192ED03ull));
    return r.next();
}

} // namespace f13ld
