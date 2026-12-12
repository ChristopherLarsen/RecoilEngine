/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/SatLink/SatLink.h"

namespace KT1::Core::SatLink {

Result SatLink::BaseReady() {
	ready = true;
	if (sat != NO_SAT || queued) return {};
	queued = true;
	return {Act::QueueSatellite, NO_SAT};
}

Result SatLink::SatelliteBuilt(int32_t unit) {
	queued = false;
	if (!ready || sat != NO_SAT || launching) return {Act::RemoveExtra, unit};
	sat = unit;
	launching = true;
	return {Act::Launch, unit};
}

Result SatLink::SatelliteDied(int32_t unit) {
	if (unit != sat) return {};
	sat = NO_SAT;
	launching = false;
	if (!ready || queued) return {};
	queued = true;
	return {Act::QueueSatellite, NO_SAT};
}

Result SatLink::BaseDied() {
	const int32_t s = sat;
	sat = NO_SAT; launching = false; queued = false; ready = false;
	return s == NO_SAT ? Result() : Result{Act::KillSatellite, s};
}

Result SatLink::BaseCaptured() {
	// a base arriving with its satellite in the wild keeps it (no new launch); one without satellite asks again
	if (sat != NO_SAT) return {Act::TransferSatellite, sat};
	return ready ? BaseReady() : Result();
}

} // namespace KT1::Core::SatLink
