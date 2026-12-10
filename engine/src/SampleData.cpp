#include "f13ld/SampleData.h"

#include <algorithm>

namespace f13ld
{

std::shared_ptr<const SampleData> SampleData::fromChannels (std::vector<float> l, std::vector<float> r,
                                                            double rate, std::string sampleName,
                                                            std::string sourcePath)
{
    auto data = std::make_shared<SampleData>();

    if (r.empty())
        r = l;

    const auto n = std::min (l.size(), r.size());
    l.resize (n);
    r.resize (n);

    data->left = std::move (l);
    data->right = std::move (r);
    data->sampleRate = rate > 0.0 ? rate : 48000.0;
    data->name = std::move (sampleName);
    data->path = std::move (sourcePath);
    return data;
}

int SamplePool::add (SampleRef sample)
{
    if (sample == nullptr)
        return -1;

    for (std::size_t i = 0; i < slots.size(); ++i)
        if (slots[i] == nullptr)
        {
            slots[i] = std::move (sample);
            return static_cast<int> (i);
        }

    if (static_cast<int> (slots.size()) >= maxSlots)
        return -1;

    slots.push_back (std::move (sample));
    return static_cast<int> (slots.size()) - 1;
}

const SampleData* SamplePool::get (int slot) const noexcept
{
    if (slot < 0 || slot >= static_cast<int> (slots.size()))
        return nullptr;

    return slots[static_cast<std::size_t> (slot)].get();
}

SampleRef SamplePool::getRef (int slot) const
{
    if (slot < 0 || slot >= static_cast<int> (slots.size()))
        return {};

    return slots[static_cast<std::size_t> (slot)];
}

SampleRef SamplePool::remove (int slot, std::uint64_t commandIndexAtRemoval)
{
    if (slot < 0 || slot >= static_cast<int> (slots.size()))
        return {};

    auto ref = std::move (slots[static_cast<std::size_t> (slot)]);
    slots[static_cast<std::size_t> (slot)] = nullptr;

    if (ref != nullptr)
        retired.push_back ({ ref, commandIndexAtRemoval });

    return ref;
}

void SamplePool::collectGarbage (std::uint64_t processedCommands)
{
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [processedCommands] (const Retired& r)
                                   { return processedCommands >= r.freeAfter; }),
                   retired.end());
}

} // namespace f13ld
