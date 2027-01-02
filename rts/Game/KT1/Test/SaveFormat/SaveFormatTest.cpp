/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Registry SaveFormat, engine-free: the zero-Lua save version bump refuses older saves with a readable message.

#include "../KT1Test.h"

#include "Game/KT1/Core/Registry/SaveFormat.h"
#include "Game/KT1/Core/Registry/ArchiveDefaults.h"

using namespace KT1::Core::Registry;
using KT1::Core::StampRate;

KT1_CASE("SAVEFMT-STAMP", "the stamp written now reads back as the current version and loads") {
	const std::string v = "2025.04.11-kt1 HEAD" + SaveFormatStamp();
	KT1_CHECK_EQ(SAVE_FORMAT_VERSION, 18);
	KT1_CHECK_EQ(SaveFormatOf(v), SAVE_FORMAT_VERSION);
	KT1_CHECK(SaveFormatRefusal(v).empty());
}

KT1_CASE("SAVEFMT-LAYOUT", "01-036/043: recorded layouts override the local setting, unmarked saves keep it") {
	for (bool configured : {false, true}) {
		for (const auto layout : {SaveLayout::Full, SaveLayout::Stock, SaveLayout::Unmarked}) {
			const std::string v = "engine HEAD" + SaveFormatStamp(layout);
			const std::string sealed = v + UNIT_CAP_SAVE_SEAL + "abc:def";
			KT1_CHECK(SaveLayoutOf(v) == layout && SaveLayoutOf(sealed) == layout);
			KT1_CHECK(SaveFormatRefusal(sealed).empty() && SaveFormatOf(v) == SAVE_FORMAT_VERSION);
			KT1_CHECK(LoadFullState(SaveLayoutOf(sealed), configured) == (layout == SaveLayout::Unmarked ? configured : layout == SaveLayout::Full));
		}
	}
	KT1_CHECK(!SaveFormatRefusal("engine HEAD kt1-save-v18 kt1-state=unknown").empty());
	KT1_CHECK(!SaveFormatRefusal("engine HEAD kt1-save-v18 kt1-state=").empty());
	KT1_CHECK(!SaveFormatRefusal("engine HEAD kt1-save-v18 kt1-state").empty());
}

KT1_CASE("SAVEFMT-RATE", "SIM-10HZ: a stamp names its sim rate, and a save of another rate is refused with both rates in the message") {
	const std::string thirty = "2026.09.01-5-gabc supcom", ten = thirty + " gs10";
	KT1_CHECK(StampRate(thirty) == 30 && StampRate(ten) == 10 && StampRate("") == 30);   // KT1 lint: allow frame-literal the rates
	KT1_CHECK(StampRate("1 gsx") == 30 && StampRate("1 gs-fix gs10") == 10 && StampRate("1 gs10x") == 30);   // KT1 lint: allow frame-literal the rates
	for (const auto layout : {SaveLayout::Full, SaveLayout::Stock, SaveLayout::Unmarked}) {
		const std::string tail = SaveFormatStamp(layout) + UNIT_CAP_SAVE_SEAL + "a gs20 map:def";   // names after the format stamp say nothing
		KT1_CHECK(SaveRateRefusal(thirty + tail, thirty).empty() && SaveRateRefusal(ten + tail, ten).empty());
		const std::string old = SaveRateRefusal(thirty + tail, ten), fast = SaveRateRefusal(ten + tail, thirty);
		KT1_CHECK(old.find("runs 30 simulation") != std::string::npos && old.find("runs 10 and") != std::string::npos);
		KT1_CHECK(fast.find("runs 10 simulation") != std::string::npos && fast.find("runs 30 and") != std::string::npos);
	}
	KT1_CHECK(SaveRateRefusal(thirty, thirty).empty() && !SaveRateRefusal(thirty, ten).empty());   // no format stamp at all
}

KT1_CASE("SAVEFMT-SCOPE", "01-043: CREG layout is scoped to one operation and restored on exit") {
	using Scope = LayoutScope;
	const auto before = Scope::Current();
	{
		const Scope stock(false);
		KT1_CHECK(Scope::Current() == false);
		{
			const Scope full(true);
			KT1_CHECK(Scope::Current() == true);
		}
		KT1_CHECK(Scope::Current() == false);
	}
	KT1_CHECK(Scope::Current() == before);
}

KT1_CASE("SAVEFMT-OLD", "a save with no stamp (made before the bump) is format 1 and refused with a readable message") {
	const std::string v = "2025.04.11-kt1 HEAD";
	KT1_CHECK_EQ(SaveFormatOf(v), 1);
	const std::string why = SaveFormatRefusal(v);
	KT1_CHECK(!why.empty());
	KT1_CHECK(why.find("older version") != std::string::npos);
	KT1_CHECK(why.find("can no longer be loaded") != std::string::npos);
}

KT1_CASE("SAVEFMT-V2", "L21615: a 1232 or 1233 save (format 2, no idle run or formation priority) is refused as older, whatever its layout or seal") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v2" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 2") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V3", "RR-12, RR-13: a 1234 save (format 3, no pad ask or kept goal) is refused as older, whatever its layout or seal") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v3" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 3") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V4", "a 1235 save (format 4, without the fields of 1236) is refused as older, whatever its layout or seal") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v4" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 4") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V5", "a 1236 save (format 5, the hover lean with a tilt of its own) is refused as older, whatever its layout or seal") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v5" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 5") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V6", "a save of a 1237 trial (format 6, orders without what is left of a gone target) is refused as older, whatever its layout or seal") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v6" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 6") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V7", "a save of 1237 (format 7) is refused as older, in every layout and sealed or not") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v7" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 7") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V8", "a save of 1238 (format 8) is refused as older, in every layout and sealed or not") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v8" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 8") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-V9", "a save of 1239 or 1240 (format 9) is refused as older, in every layout and sealed or not") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v9" + layout + seal);
			KT1_CHECK(why.find("older version") != std::string::npos);
			KT1_CHECK(why.find("save format 9") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-SCALE", "ecoscale: a save from before the economy's new numbers (format 17) is refused with a plain sentence, in every layout and sealed or not") {
	for (const std::string layout : {"", " kt1-state=full", " kt1-state=stock"}) {
		for (const std::string seal : {std::string(), std::string(UNIT_CAP_SAVE_SEAL) + "abc:def"}) {
			const std::string why = SaveFormatRefusal("engine HEAD kt1-save-v17" + layout + seal);
			KT1_CHECK(why.find("older version of Kardashev Type One") != std::string::npos);
			KT1_CHECK(why.find("can no longer be loaded") != std::string::npos);
		}
	}
}

KT1_CASE("SAVEFMT-SEALED", "a sealed (required-package) save keeps the stamp before its seal and still parses") {
	const std::string sealed = "engine HEAD" + SaveFormatStamp() + UNIT_CAP_SAVE_SEAL + "abc:def";
	KT1_CHECK_EQ(SaveFormatOf(sealed), SAVE_FORMAT_VERSION);
	KT1_CHECK(SaveFormatRefusal(sealed).empty());
	KT1_CHECK(HasRequiredPackageSaveSeal(sealed));
	const std::string oldSealed = std::string("engine HEAD") + UNIT_CAP_SAVE_SEAL + "abc:def";
	KT1_CHECK(!SaveFormatRefusal(oldSealed).empty());
}

KT1_CASE("SAVEFMT-NEWER", "a newer format or a malformed stamp is refused, never loaded") {
	KT1_CHECK(SaveFormatRefusal("engine HEAD kt1-save-v19").find("newer version") != std::string::npos);
	KT1_CHECK(SaveFormatRefusal("engine HEAD kt1-save-v14").find("older version") != std::string::npos);   // without headOnTo (1250, 1251)
	KT1_CHECK(SaveFormatRefusal("engine HEAD kt1-save-v16").find("older version") != std::string::npos);   // without the lastAim of 1258 (1257)
	KT1_CHECK_EQ(SaveFormatOf("engine HEAD kt1-save-vX"), 1);
	KT1_CHECK(!SaveFormatRefusal("engine HEAD kt1-save-v1").empty());
}
