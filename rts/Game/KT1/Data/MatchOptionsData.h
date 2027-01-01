/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchOptions: data/kt1/matchoptions.json (baked from game gamedata/kt1/matchoptions.lua) into the Core's registry and
// setup values. Engine-free. The file's shape:
//   { "registry": [ { "id", "kind", "default", "fallback"?, "domain"?, "sim", "locks", "unrated", "runtime", "req",
//                     "requires"?: { "id", "in": [...], "when_value"?: [...] } } ],
//     "legacy": [ { "key", "id", "first", "map"?: { text: value } } ],
//     "restrictions": { name: { "max_tier" } }, "start_resources": { name: [ mass, energy ] } }
// Every problem is an error naming the key; a file with one is refused whole (the rule keeps no registry).

#ifndef KT1_MATCH_OPTIONS_DATA_H
#define KT1_MATCH_OPTIONS_DATA_H

#include <string>

#include "Game/KT1/Core/MatchOptions/MatchOptionsCore.h"
#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

#include "Game/KT1/Core/Common/EcoScale.h"

namespace KT1::Core::MatchOptions {

class DataReader {
public:
	std::string error;   // the first problem, "" when none

	bool Read(std::string_view text, Registry& reg, SetupValues& mv) {
		Data::Node root;
		std::string jsonError;
		if (!Data::ReadObject(text, root, jsonError)) return Fail("matchoptions.json: " + jsonError);
		Registry r;
		SetupValues v;
		const Data::Node* list = root.Find("registry");
		if (list == nullptr || list->kind != Data::Node::Kind::List) return Fail("registry: a list is needed");
		for (std::size_t i = 0; i < list->items.size(); ++i) {
			Option o;
			if (!ReadOption(list->items[i], "registry[" + std::to_string(i + 1) + "]", o)) return false;
			r.options.push_back(std::move(o));
		}
		const Data::Node* legacy = root.Find("legacy");
		if (legacy != nullptr) {
			if (legacy->kind != Data::Node::Kind::List) return Fail("legacy: a list is needed");
			for (std::size_t i = 0; i < legacy->items.size(); ++i) {
				Legacy l;
				if (!ReadLegacy(legacy->items[i], "legacy[" + std::to_string(i + 1) + "]", l)) return false;
				r.legacy.push_back(std::move(l));
			}
		}
		if (const Data::Node* rs = root.Find("restrictions")) {
			if (rs->kind != Data::Node::Kind::Object) return Fail("restrictions: an object is needed");
			for (std::size_t i = 0; i < rs->items.size(); ++i) {
				const Data::Node* t = rs->items[i].Find("max_tier");
				DetMath::LuaNumber n = 0;
				if (t == nullptr || !Number(*t, "restrictions." + rs->keys[i] + ".max_tier", n)) return false;
				v.restrictionMaxTier[rs->keys[i]] = n;
			}
		}
		if (const Data::Node* sr = root.Find("start_resources")) {
			if (sr->kind != Data::Node::Kind::Object) return Fail("start_resources: an object is needed");
			for (std::size_t i = 0; i < sr->items.size(); ++i) {
				const Data::Node& pair = sr->items[i];
				const std::string at = "start_resources." + sr->keys[i];
				DetMath::LuaNumber m = 0, e = 0;
				if (pair.kind != Data::Node::Kind::List || pair.items.size() != 2) return Fail(at + ": [mass, energy] is needed");
				if (!Number(pair.items[0], at + "[1]", m) || !Number(pair.items[1], at + "[2]", e)) return false;
				v.startResources[sr->keys[i]] = {m * Core::Eco().mass, e * Core::Eco().energy};   // the file holds the original's amounts, for both data sets
			}
		}
		reg = std::move(r);
		mv = std::move(v);
		return true;
	}

private:
	bool Fail(std::string why) { if (error.empty()) error = std::move(why); return false; }

	bool Number(const Data::Node& n, const std::string& at, DetMath::LuaNumber& out) {
		if (n.kind != Data::Node::Kind::Number) return Fail(at + ": a number is needed");
		if (Data::ReadNumber(n.text, out) != Data::NumberError::Ok) return Fail(at + ": not a valid number: " + n.text);
		return true;
	}

	bool ToValue(const Data::Node& n, const std::string& at, Value& out) {
		switch (n.kind) {
			case Data::Node::Kind::Bool: out = Value::Bool(n.boolean); return true;
			case Data::Node::Kind::String: out = Value::String(n.text); return true;
			case Data::Node::Kind::Number: {
				DetMath::LuaNumber x = 0;
				if (!Number(n, at, x)) return false;
				out = Value::Number(x);
				return true;
			}
			default: return Fail(at + ": a boolean, number or string is needed");
		}
	}

	bool Values(const Data::Node* n, const std::string& at, std::vector<Value>& out) {
		if (n == nullptr || n->kind != Data::Node::Kind::List) return Fail(at + ": a list is needed");
		for (std::size_t i = 0; i < n->items.size(); ++i) {
			Value v;
			if (!ToValue(n->items[i], at + "[" + std::to_string(i + 1) + "]", v)) return false;
			out.push_back(std::move(v));
		}
		return true;
	}

	bool Text(const Data::Node& obj, const char* key, const std::string& at, std::string& out) {
		const Data::Node* n = obj.Find(key);
		if (n == nullptr || n->kind != Data::Node::Kind::String) return Fail(at + "." + key + ": a string is needed");
		out = n->text;
		return true;
	}

	bool Flag(const Data::Node& obj, const char* key, const std::string& at, bool& out) {
		const Data::Node* n = obj.Find(key);
		if (n == nullptr) { out = false; return true; }
		if (n->kind != Data::Node::Kind::Bool) return Fail(at + "." + key + ": true or false is needed");
		out = n->boolean;
		return true;
	}

	bool ReadOption(const Data::Node& n, const std::string& at, Option& o) {
		if (n.kind != Data::Node::Kind::Object) return Fail(at + ": an object is needed");
		std::string kind;
		if (!Text(n, "id", at, o.id) || !Text(n, "kind", at, kind)) return false;
		if (kind == "enum") o.kind = OptionKind::Enum;
		else if (kind == "int_list") o.kind = OptionKind::IntList;
		else if (kind == "bool") o.kind = OptionKind::Bool;
		else return Fail(at + ".kind: enum, int_list or bool is needed, not " + kind);
		const Data::Node* def = n.Find("default");
		if (def == nullptr || !ToValue(*def, at + ".default", o.def)) return Fail(at + ".default: missing");
		if (o.kind != OptionKind::Bool && !Values(n.Find("domain"), at + ".domain", o.domain)) return false;
		if (const Data::Node* fb = n.Find("fallback")) { if (!ToValue(*fb, at + ".fallback", o.fallback)) return false; }   // MCH-001 v2 R3
		if (!Flag(n, "sim", at, o.sim) || !Flag(n, "locks", at, o.locks) || !Flag(n, "unrated", at, o.unrated) ||
			!Flag(n, "runtime", at, o.runtime)) return false;
		if (const Data::Node* rq = n.Find("requires")) {
			if (rq->kind != Data::Node::Kind::Object) return Fail(at + ".requires: an object is needed");
			o.hasRequires = true;
			if (!Text(*rq, "id", at + ".requires", o.req.id) || !Values(rq->Find("in"), at + ".requires.in", o.req.in)) return false;
			if (const Data::Node* wv = rq->Find("when_value")) {
				o.req.hasWhenValue = true;
				if (!Values(wv, at + ".requires.when_value", o.req.whenValue)) return false;
			}
		}
		return true;
	}

	bool ReadLegacy(const Data::Node& n, const std::string& at, Legacy& l) {
		if (n.kind != Data::Node::Kind::Object) return Fail(at + ": an object is needed");
		if (!Text(n, "key", at, l.key) || !Text(n, "id", at, l.id) || !Flag(n, "first", at, l.first)) return false;
		if (const Data::Node* m = n.Find("map")) {
			if (m->kind != Data::Node::Kind::Object) return Fail(at + ".map: an object is needed");
			l.hasMap = true;
			for (std::size_t i = 0; i < m->items.size(); ++i) {
				Value v;
				if (!ToValue(m->items[i], at + ".map." + m->keys[i], v)) return false;
				l.map[m->keys[i]] = v;
			}
		}
		return true;
	}
};

} // namespace KT1::Core::MatchOptions

#endif
