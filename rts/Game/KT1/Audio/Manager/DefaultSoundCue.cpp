// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "DefaultSoundCue.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace KT1::Audio {
namespace {

const std::vector<std::string>* Choices(const SoundChoiceLists& lists, std::optional<std::string_view> name)
{
	if (!name)
		return nullptr;
	const auto value = lists.find(*name);
	return value == lists.end() ? nullptr : &value->second;
}

float Pitch(const SoundPitches& values, std::string_view key, float fallback)
{
	const auto value = values.find(key);
	return value == values.end() ? fallback : value->second;
}

} // namespace

std::optional<ResolvedSoundItem> SelectDefaultSound(const EventSoundChoices& event, const SoundItems& items,
	std::optional<std::string_view> family, std::optional<std::string_view> variant,
	std::string_view faction, const RandomIndex& chooseIndex)
{
	const auto* names = Choices(event.variants, variant);
	if (names == nullptr)
		names = Choices(event.families, family);
	if (names == nullptr)
		names = &event.defaults;
	const auto index = names->size() == 1 ? std::optional<std::size_t>(0) : chooseIndex(names->size());
	if (!index || *index >= names->size())
		return std::nullopt;

	const auto& name = (*names)[*index];
	const auto meta = items.find(name);
	ResolvedSoundItem selected{name, std::nullopt};
	if (meta != items.end()) {
		selected.metadata = name;
		if (meta->second.palette) {
			selected.name += '_';
			selected.name += faction;
		}
	}
	return selected;
}

std::optional<int> SoundPitchBucketIndex(float pitch, float step)
{
	// Recoil's released Lua uses single-precision numbers. Keep both rounding stages from PitchBucket.
	const float nearest = std::floor(pitch / step + 0.5f);
	const float number = std::floor(nearest * step * 100.0f + 0.5f);
	if (!std::isfinite(number) || static_cast<double>(number) < std::numeric_limits<int>::min()
			|| static_cast<double>(number) > std::numeric_limits<int>::max())
		return std::nullopt;
	return static_cast<int>(number);
}

ResolvedSoundItem ApplySoundPitch(ResolvedSoundItem item, const SoundItems& items,
	const SoundPitchConfig& config, std::string_view faction, std::optional<std::string_view> unit)
{
	if (!item.metadata)
		return item;
	const auto meta = items.find(*item.metadata);
	if (meta == items.end() || !meta->second.buckets)
		return item;

	float pitch = Pitch(config.faction, faction, 1.0f);
	if (unit)
		pitch += Pitch(config.unit, *unit, 0.0f);
	const auto number = SoundPitchBucketIndex(pitch, config.step);
	if (!number)
		return item;

	char suffix[32];
	std::snprintf(suffix, sizeof(suffix), "@p%03d", *number);
	const auto pitched = items.find(item.name + suffix);
	if (pitched != items.end())
		return {pitched->first, pitched->first};
	return item;
}

} // namespace KT1::Audio
