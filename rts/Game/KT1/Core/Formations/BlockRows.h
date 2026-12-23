/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: which kind of unit each place of a ground block asks for first (MO4). No engine include.
//
// PARITY:formations.lua (the original's data archive), blocks at lines 127-298 (land), 402-604 (ships): a block has as many
// columns as its size gives, its rows repeat from the first when they are used up, and a place whose kind is used up takes
// the next kind on that place's list. One letter a place, left to right, front row first.

#ifndef KT1_CORE_FORMATIONS_BLOCK_ROWS_H
#define KT1_CORE_FORMATIONS_BLOCK_ROWS_H

#include <cstdint>
#include <span>
#include <string_view>

namespace KT1::Core::Formations {

// Within a land kind the highest tier goes first (:106-114). r is R with the lowest tier first (:109 T1Art): the first choice of
// some places of the 7 and 8 wide compact blocks, and artillery's place on the list of every other kind (:117-122).
// Land queues: F direct fire, R artillery and missiles, A anti-air, S shields, C command and other support, U scouts and radar.
// Ship queues: f frigates and light boats, d destroyers, c cruisers, b battleships, k carriers, n missile submarines, o sonar
// boats, x any other ship, s submarines (a block of their own).
inline constexpr std::string_view LAND_QUEUES = "FRASCU";
inline constexpr std::string_view SHIP_QUEUES = "fdcbknoxs";

// the kinds a place takes, in order
constexpr std::string_view PlaceTakes(char place) {
	switch (place) {
		case 'S': return "SAFrCU";
		case 'A': return "AFrSCU";
		case 'R': return "RFASCU";
		case 'r': return "rFASCU";
		case 'U': return "UASFrC";
		case 'f': return "fdbcknox";
		case 'd': return "dfbcknox";
		case 'c': return "ckbdfnox";
		case 'L': return "bkdcfnox";   // the largest first, guns before anti-air
		case 'l': return "fdcobknx";   // the smallest first, guns before anti-air
		case 'K': return "kbcdfnox";   // the largest first, anti-air before guns
		case 'a': return "cfdokbnx";   // the smallest first, anti-air before guns
		case 'o': return "okcbdfnx";
		case 's': return "snx";
		default: return "FrASCU";
	}
}

namespace BlockRowTables {
using Rows = std::string_view[];
inline constexpr Rows LAND_A8 = {"FFFFFFFF", "AUSRRSUA"};
inline constexpr Rows LAND_A10 = {"FFFFFFFFFF", "ASUSFFSUSA", "FARRAARRAF"};
inline constexpr Rows LAND_A12 = {"FFFFFFFFFFFF", "FSFUSFFSUFSF", "FFAFFAAFFAFF", "ASFRSRRSRFSA"};
inline constexpr Rows LAND_A14 = {"FFFFFFFFFFFFFF", "USFSUSFFSUSFSU", "FAFAFFFFFFAFAF", "ASFSFSAASFSFSA", "RARRARRRRARRAR"};
inline constexpr Rows LAND_A16 = {"FFFFFFFFFFFFFFFF", "USFSFUSFFSUFSFSU", "FAFFAFFAAFFAFFAF", "ASAFAASFFSAAFASA", "FAFUSFFAAFFSUFAF",
                                  "ARRARRARRARRARRA"};
inline constexpr Rows LAND_A18 = {"FFFFFFFFFFFFFFFFFF", "USFSFSUSFFSUSFSFSU", "FFAFAFFFAAFFFAFAFF", "FSFFSFASFFSAFSFFSF",
                                  "UAFFAFFAFFAFFAFFAU", "FSAFSUFSAASFUSFASF", "RRARRARARRARARRARR"};
inline constexpr Rows LAND_A20 = {"FFFFFFFFFFFFFFFFFFFF", "FSUSFFSUSFFSUSFFSUSF", "FAFFAFFFAFFAFFFAFFAF", "FSFASFSASFFSASFSAFSF",
                                  "FAFFAFFAFAAFAFFAFFAF", "USRSRUSRSAASRSURSRSU", "FAFRARRRARRARRRARFAF", "ASRASRSASRRSASRSARSA"};
inline constexpr Rows LAND_B3 = {"FFF"};
inline constexpr Rows LAND_B4 = {"FFFF", "USSU", "ARRA"};
inline constexpr Rows LAND_B5 = {"FFFFF", "FSFSF", "USFSU", "AFRFA"};
inline constexpr Rows LAND_B6 = {"FFFFFF", "FSFFSF", "UAFFAU", "ASRRSA", "FARRAF"};
inline constexpr Rows LAND_B7 = {"FFFFFFF", "FSFSFSF", "FUAFAUF", "FSArASF", "FrASArF", "RURARUR"};
inline constexpr Rows LAND_B8 = {"FFFFFFFF", "FSFSSFSF", "FUAFFAUF", "FSrAArSF", "FrArrArF", "FSUSSUSF", "FRARRARF"};
inline constexpr Rows SHIP_A5 = {"fffff", "dLcLd"};
inline constexpr Rows SHIP_A7 = {"fffffff", "doLdLod", "lalclal"};
inline constexpr Rows SHIP_A9 = {"fffffffff", "dLoLdLoLd", "ldaaoaadl", "dlcKcKcld"};
inline constexpr Rows SHIP_A11 = {"fffffffffff", "ddLlLdLlLdd", "ldaaaoaaadl", "daLoKcKoLad"};
inline constexpr Rows SHIP_B3 = {"fff", "LoL", "dcd"};
inline constexpr Rows SHIP_B5 = {"fffff", "fLdLf", "dlold", "dKcKd", "dacad"};
inline constexpr Rows SHIP_B7 = {"fffffff", "fldddlf", "ddLoLdd", "daacaad", "dcKdKcd", "daaoaad", "dcLcLcd"};
inline constexpr Rows SHIP_B9 = {"fffffffff", "fLoLdLoLf", "ldaaoaadl", "dKcKcKcKd", "ddaacaadd"};
inline constexpr Rows SUBS = {"s"};
} // namespace BlockRowTables

enum class BlockLayer : uint8_t { Land, Ships, Subs };

// the rows of a block `width` columns wide; empty: a width the original has not
constexpr std::span<const std::string_view> BlockRows(BlockLayer layer, bool compact, int32_t width) {
	using namespace BlockRowTables;
	if (layer == BlockLayer::Subs) return SUBS;
	if (layer == BlockLayer::Ships) {
		switch (width) {
			case 3: return SHIP_B3;
			case 5: return compact ? std::span<const std::string_view>(SHIP_B5) : std::span<const std::string_view>(SHIP_A5);
			case 7: return compact ? std::span<const std::string_view>(SHIP_B7) : std::span<const std::string_view>(SHIP_A7);
			case 9: return compact ? std::span<const std::string_view>(SHIP_B9) : std::span<const std::string_view>(SHIP_A9);
			case 11: return SHIP_A11;
			default: return {};
		}
	}
	switch (width) {
		case 3: return LAND_B3;
		case 4: return LAND_B4;
		case 5: return LAND_B5;
		case 6: return LAND_B6;
		case 7: return LAND_B7;
		case 8: return compact ? std::span<const std::string_view>(LAND_B8) : std::span<const std::string_view>(LAND_A8);
		case 10: return LAND_A10;
		case 12: return LAND_A12;
		case 14: return LAND_A14;
		case 16: return LAND_A16;
		case 18: return LAND_A18;
		case 20: return LAND_A20;
		default: return {};
	}
}

// PARITY:formations.lua GetColSpot (1053-1069): the 0-based column of the table for the n-th place (from 0) counted from the
// middle out, in a row of `length` places. A row made one place shorter reads the list from its second place on.
constexpr int32_t PlaceColumn(int32_t length, bool shortened, int32_t n) {
	const int32_t full = length + (shortened ? 1 : 0), col = n + 1 + (shortened ? 1 : 0);
	const int32_t half = (full + 1) / 2;
	const int32_t spot = (col % 2 == 0) ? half + col / 2 : half - col / 2;
	return spot - 1;
}

// the place the n-th column from the middle of row `row` asks for
constexpr char PlaceAt(BlockLayer layer, std::span<const std::string_view> rows, int32_t row, int32_t length, bool shortened, int32_t n) {
	const char any = layer == BlockLayer::Subs ? 's' : layer == BlockLayer::Ships ? 'f' : (row == 0 ? 'F' : 'R');   // DESIGN: a width without a table
	if (rows.empty() || layer == BlockLayer::Subs) return any;
	const std::string_view r = rows[static_cast<size_t>(row) % rows.size()];
	const int32_t c = PlaceColumn(length, shortened, n);
	return c >= 0 && static_cast<size_t>(c) < r.size() ? r[static_cast<size_t>(c)] : any;
}

} // namespace KT1::Core::Formations

#endif
