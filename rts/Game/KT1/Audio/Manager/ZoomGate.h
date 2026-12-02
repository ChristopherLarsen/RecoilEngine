// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <optional>

namespace KT1::Data {
struct Node;
}

namespace KT1::Audio {

struct ZoomCuts {
	std::optional<double> fire;
	std::optional<double> impact;
};

// A missing cut leaves that cue ungated. An explicit zero remains a value.
ZoomCuts SoundZoomCuts(const Data::Node& manifest);
std::optional<ZoomCuts> LoadSoundZoomCuts(bool design);

} // namespace KT1::Audio
