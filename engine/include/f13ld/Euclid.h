#pragma once

namespace f13ld
{

/** True if step `index` of a Euclidean rhythm (hits spread over steps,
    rotated by rotation) is a hit. Pure function, real-time safe.
    E(3, 8) = x..x..x. */
constexpr bool euclidHit (int index, int steps, int hits, int rotation) noexcept
{
    if (steps <= 0 || hits <= 0)
        return false;

    if (hits >= steps)
        return true;

    long long i = (static_cast<long long> (index) + rotation) % steps;
    if (i < 0)
        i += steps;

    return (i * hits) % steps < hits;
}

} // namespace f13ld
