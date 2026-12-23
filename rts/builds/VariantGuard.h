/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

// Force-included into every source that does not name a build variant. Those sources are compiled
// the same way for spring and spring-headless, without the variant's defines, so ccache reuses the
// object. An error here means a header they include tests one of these names: ask
// SpringVersion::IsHeadless() at run time there instead, or move that part to a .cpp.
#pragma GCC poison HEADLESS NO_SOUND AVI_CAPTURING USE_FONTCONFIG
