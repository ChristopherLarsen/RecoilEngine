/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 flight recorder: opens and closes the files. The hooks are in FlightHooks.h.

#ifndef KT1_FLIGHT_RECORDER_H
#define KT1_FLIGHT_RECORDER_H

namespace KT1::Flight {

void Start();   // main thread, once the settings and the infolog are there; does nothing with KT1FlightRecorder=0
void Stop();    // the run ended by itself: says so in the file. Harmless when it never started or is called again

} // namespace KT1::Flight

#endif
