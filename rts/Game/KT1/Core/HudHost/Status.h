/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U01: the UI-519 status line. No engine or markup types.

#ifndef KT1_CORE_HUDHOST_STATUS_H
#define KT1_CORE_HUDHOST_STATUS_H

#include <string>
#include <string_view>

namespace KT1::Core::HudHost {

struct StatusParts {
	std::string matchMode, order, freeCamera, buildKeys;
	bool operator==(const StatusParts&) const = default;

	std::string Line() const {
		std::string line;
		for (const std::string* part : {&matchMode, &order, &freeCamera, &buildKeys}) {
			if (part->empty()) continue;
			if (!line.empty()) line += "   ";
			line += *part;
		}
		return line;
	}
};

inline StatusParts Status(bool hidden, int command, std::string_view name, std::string_view cameraMode, bool preview,
                          bool replay = false, bool observing = false) {
	StatusParts parts;
	if (hidden) return parts;
	if (replay) parts.matchMode = "Replay";
	else if (observing) parts.matchMode = "Observing";
	if (command != 0) {
		std::string label(name);       // plan item 14: never a raw command id
		if (!label.empty() && label.front() >= 'a' && label.front() <= 'z') label.front() -= 'a' - 'A';
		parts.order = (label.empty() ? std::string("Order") : "Order: " + label) + " · right click cancels";
	}
	if (cameraMode == "free" || cameraMode == "rot" || cameraMode == "fps") parts.freeCamera = "Free camera";
	if (preview) parts.buildKeys = "Build keys: press again for the next item";
	return parts;
}

} // namespace KT1::Core::HudHost

#endif
