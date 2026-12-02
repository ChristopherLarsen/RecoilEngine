// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "CueSelection.h"

namespace KT1::Audio {

using SoundChoiceLists = std::map<std::string, std::vector<std::string>, std::less<>>;

struct EventSoundChoices {
	std::vector<std::string> defaults;
	SoundChoiceLists variants;
	SoundChoiceLists families;
};

struct SoundItemChoice {
	bool palette = false;
	bool buckets = false;
};

using SoundItems = std::map<std::string, SoundItemChoice, std::less<>>;
using SoundPitches = std::map<std::string, float, std::less<>>;

struct SoundPitchConfig {
	float step = 0.02f;  // DESIGN: default snd_manager.lua bucket step.
	SoundPitches faction;
	SoundPitches unit;
};

struct ResolvedSoundItem {
	std::string name;
	std::optional<std::string> metadata;
};

std::optional<ResolvedSoundItem> SelectDefaultSound(const EventSoundChoices& event, const SoundItems& items,
	std::optional<std::string_view> family, std::optional<std::string_view> variant,
	std::string_view faction, const RandomIndex& chooseIndex);

std::optional<int> SoundPitchBucketIndex(float pitch, float step);

ResolvedSoundItem ApplySoundPitch(ResolvedSoundItem item, const SoundItems& items,
	const SoundPitchConfig& config, std::string_view faction, std::optional<std::string_view> unit);

} // namespace KT1::Audio
