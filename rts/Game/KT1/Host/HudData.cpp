/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudData.h"
#include "HudMatchReads.h"

#include "Game/KT1/Core/HudKit/UnitText.h"
#include "Game/KT1/Data/Number.h"

#include "Sim/Units/UnitDefHandler.h"
#include "System/FileSystem/FileHandler.h"
#include "System/Log/ILog.h"

#include <memory>

namespace KT1::HudData {
namespace {

using Core::HudKit::Strings;
using Core::HudKit::TextTable;

// a match's tables; the definitions' place tells another match, the config another language
struct Store {
	const void* match = nullptr;
	std::string lang;
	std::map<std::string, std::unique_ptr<Data::Node>> tables;   // null: the build has none
	Strings texts, units, weapons;
};

bool Exists(const std::string& path) { return CFileHandler::FileExists(path, SPRING_VFS_ZIP); }
bool Design() {
	const auto set = HudMatch::ModOption("data");
	if (set == "design") return true;
	return set.empty() && !Exists("data/tables/gamedata/eco_roster.json");
}

std::unique_ptr<Data::Node> Read(const std::string& name) {
	std::string text, error;
	if (!TableText(name, text)) return nullptr;
	auto root = std::make_unique<Data::Node>();
	if (!Data::ReadObject(text, *root, error)) {
		LOG_L(L_WARNING, "[KT1 HUD] %s: %s", name.c_str(), error.c_str());
		return nullptr;
	}
	return root;
}

TextTable Texts(const std::string& name) {
	TextTable out;
	const auto root = Read(name);
	if (root == nullptr) return out;
	for (size_t i = 0; i < root->keys.size(); ++i) {
		const auto& item = root->items[i];
		auto& entry = out[root->keys[i]];
		if (item.kind == Data::Node::Kind::String) entry.text = item.text;
		for (size_t k = 0; k < item.keys.size(); ++k) (item.keys[k] == "by" ? entry.by : entry.forms[item.keys[k]]) = item.items[k].text;
	}
	return out;
}

Store& Now() {
	static Store store;
	auto lang = HudMatch::Config("i18n_lang");
	if (lang.empty()) lang = "en";
	const void* match = unitDefHandler->GetUnitDefsVec().data();
	if (store.match == match && store.lang == lang) return store;
	store = {};
	store.match = match;
	store.lang = lang;
	store.texts = Strings(lang, Texts("strings/" + lang), Texts("strings/en"), HudMatch::ModOption("i18n_dev") == "1");
	store.units = Strings(lang, Texts("strings/units_" + lang), Texts("strings/units_en"), false);
	store.weapons = Strings(lang, Texts("strings/weapons_" + lang), Texts("strings/weapons_en"), false);
	return store;
}

} // namespace

bool TableText(const std::string& name, std::string& out) {
	std::string path = std::string("data/tables/sets/") + (Design() ? "design" : "parity") + "/" + name + ".json";
	if (!Exists(path)) path = "data/tables/" + name + ".json";
	if (!Exists(path)) return false;
	CFileHandler file(path, SPRING_VFS_ZIP);
	out.clear();
	return file.LoadStringData(out);
}

const Data::Node* Table(const std::string& name) {
	auto& tables = Now().tables;
	const auto found = tables.find(name);
	if (found != tables.end()) return found->second.get();
	return tables.emplace(name, Read(name)).first->second.get();
}
const Data::Node& Combat() {
	static const Data::Node none;
	const auto* table = Table(Design() ? "design/rules" : "gamedata/cmb_roster");
	return table == nullptr ? none : *table;
}
std::string T(const std::string& key, const Core::HudKit::TextArgs& args) { return Now().texts.T(key, args); }
std::string Plain(const std::string& key) { return Now().texts.Plain(key); }
std::string UnitText(const std::string& def, const char* field) { return Now().units.Plain("unit." + def + "." + field); }
std::string WeaponText(const std::string& def) { return Now().weapons.Plain("weapon." + def); }
std::string UnitName(const std::string& def, const std::string& title) {
	const auto name = UnitText(def, "name");
	return name.empty() ? title : name;
}
std::string CallSignLine(const std::string& def) { return Core::HudKit::CallSignLine(UnitText(def, "callsign"), T("hud.card.call_sign")); }

std::vector<std::pair<std::string, float>> ArmourMults(const std::string& armour) {
	std::vector<std::pair<std::string, float>> rows;
	const auto* table = Combat().Find("armour");
	if (table == nullptr) return rows;
	const auto* row = table->Find(armour);
	if (row == nullptr) row = table->Find("unassigned");
	for (size_t i = 0; row != nullptr && i < row->keys.size(); ++i) {
		float m = 1.0f;
		if (Data::ReadNumber(row->items[i].text, m) == Data::NumberError::Ok) rows.emplace_back(row->keys[i], m);
	}
	return rows;
}

} // namespace KT1::HudData
