/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the running sound manager for other native parts (the strategic effects' bridge); none while it is off.

#ifndef KT1_SOUNDS_H
#define KT1_SOUNDS_H

#include "SoundPlayer.h"

namespace KT1::Sounds {

struct Api {
	virtual ~Api() = default;
	virtual void Play(const std::string& event, const Subject& subject, const Options& options) = 0;
	virtual void Warn(const std::string& kind) = 0;        // an alert's voice
};
inline Api*& Current() {
	static Api* current = nullptr;
	return current;
}
bool RemovedWithoutBlast(int unit);                        // a command unit a script removed (StrategicFx)

} // namespace KT1::Sounds

#endif
