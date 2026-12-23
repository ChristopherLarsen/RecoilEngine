/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: SyncMath - the trigonometry of the rules that change a match, the same on every client.
// Why: std::sin, std::cos, std::atan2 and std::acos come from the C library or the processor (x87 fsin and fpatan on Windows), and
//   their last bits differ between processors and between builds: a desync (DESYNC-AUDIT-2026-12-23, row 2). std::hypot comes from
//   the Windows DLL: use DetMath::Dist2 (a square root is exact everywhere).
// Core may not include the engine. The engine defines these five with its own maths (Rules/Common/SyncMath.cpp, math::), the Core
//   tests with the C library's (Test/KT1SyncMath.cpp): a test may compare them within a tolerance, never bit for bit.
// Drawing and the interface may use the C library.

#ifndef KT1_CORE_COMMON_SYNC_MATH_H
#define KT1_CORE_COMMON_SYNC_MATH_H

namespace KT1::Core::SyncMath {

float Sin(float radians);
float Cos(float radians);
float Asin(float x);
float Acos(float x);
float Atan2(float y, float x);

} // namespace KT1::Core::SyncMath

#endif
