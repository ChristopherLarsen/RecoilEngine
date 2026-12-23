/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

// Its own header because it depends on the build variant: only sources that use the macro are
// compiled per variant (rts/builds/CMakeLists.txt, recoil_set_variant_definitions).

#ifdef HEADLESS
	// All OpenGL functions should always exists on HEADLESS.
	// If one does not, we should crash, and it has to be added to glstub.c.
	// No runtime check should be performed, or it can be optimized away
	// by the compiler.
	// This also prevents a compile warning.
	#define IS_GL_FUNCTION_AVAILABLE(functionName) true
#else
	// Check if the functions address is non-NULL.
	#define IS_GL_FUNCTION_AVAILABLE(functionName) (functionName != nullptr)
#endif // HEADLESS
