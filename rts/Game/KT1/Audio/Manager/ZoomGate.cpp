// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "ZoomGate.h"

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

#include <algorithm>
#include <charconv>

namespace KT1::Audio {
namespace {

using Data::Node;

const Node* Field(const Node* owner, std::string_view key)
{
	return owner != nullptr && owner->kind == Node::Kind::Object ? owner->Find(key) : nullptr;
}

bool IsNote(std::string_view key)
{
	return !key.empty() && key.front() == '_';
}

bool IsNumbered(std::string_view key)
{
	return !key.empty() && std::all_of(key.begin(), key.end(), [](char c) { return c >= '0' && c <= '9'; });
}

const Node* Index(const Node* table, double index)
{
	if (table == nullptr)
		return nullptr;
	if (table->kind == Node::Kind::List && index >= 1 && index <= table->items.size()) {
		const auto slot = static_cast<std::size_t>(index);
		return slot == index ? &table->items[slot - 1] : nullptr;
	}
	for (std::size_t i = 0; i < table->keys.size(); ++i) {
		const auto& key = table->keys[i];
		double number;
		if (IsNumbered(key) && std::from_chars(key.data(), key.data() + key.size(), number).ec == std::errc{} && number == index)
			return &table->items[i];
	}
	return nullptr;
}

const Node* Lookup(const Node* table, const Node* key)
{
	if (key == nullptr)
		return nullptr;
	if (key->kind == Node::Kind::String && !IsNote(key->text) && !IsNumbered(key->text))
		return Field(table, key->text);
	double index;
	if (key->kind == Node::Kind::Number && Data::ReadNumber(key->text, index) == Data::NumberError::Ok)
		return Index(table, index);
	return nullptr;
}

bool Matches(bool fire, std::string_view key)
{
	const auto factionEnd = key.find('.');
	if (factionEnd == 0 || factionEnd == key.npos)
		return false;
	key.remove_prefix(factionEnd + 1);
	const auto familyEnd = key.find('.');
	if (familyEnd == 0 || familyEnd == key.npos)
		return false;
	const auto family = key.substr(0, familyEnd);
	key.remove_prefix(familyEnd + 1);
	const auto cue = key.substr(0, key.find('.'));
	return !cue.empty() && (fire ? cue.substr(0, 5) == "fire_" : family == "impact");
}

std::optional<double> ItemCut(const Node& manifest, const Node& name)
{
	const Node* item = Lookup(Field(&manifest, "items"), &name);
	const Node* tierName = Field(item, "tier");
	const Node* tier = Lookup(Field(&manifest, "tiers"), tierName);
	const Node* cut = Field(tier, "zoom_cut");
	double height;
	if (cut == nullptr || cut->kind != Node::Kind::Number || Data::ReadNumber(cut->text, height) != Data::NumberError::Ok)
		return std::nullopt;
	return height;
}

bool AddList(const Node& manifest, const Node* list, std::optional<double>& maximum)
{
	if (list == nullptr || list->kind == Node::Kind::Null)
		return true;
	// gen_data converts numeric object keys into Lua indices, and ipairs stops at the first absent item.
	for (std::size_t i = 0; i < list->items.size(); ++i) {
		const Node* name = Index(list, i + 1);
		if (name == nullptr || name->kind == Node::Kind::Null)
			break;
		const auto height = ItemCut(manifest, *name);
		if (!height)
			return false;
		if (!maximum || *height > *maximum)
			maximum = height;
	}
	return true;
}

bool AddGroups(const Node& manifest, const Node* groups, std::optional<double>& maximum)
{
	if (groups == nullptr)
		return true;
	for (std::size_t i = 0; i < groups->items.size(); ++i) {
		if (groups->kind == Node::Kind::Object && IsNote(groups->keys[i]))
			continue;
		if (!AddList(manifest, &groups->items[i], maximum))
			return false;
	}
	return true;
}

std::optional<double> Cut(const Node& manifest, const char* event, bool fire)
{
	const Node* choices = Field(Field(&manifest, "events"), event);
	if (choices == nullptr || choices->kind == Node::Kind::Null || (choices->kind == Node::Kind::Bool && !choices->boolean))
		return std::nullopt;
	std::optional<double> maximum;
	if (!AddList(manifest, Field(choices, "default"), maximum)
			|| !AddGroups(manifest, Field(choices, "variants"), maximum)
			|| !AddGroups(manifest, Field(choices, "family"), maximum))
		return std::nullopt;

	const Node* cues = Field(&manifest, "cuemap");
	if (cues != nullptr && cues->kind == Node::Kind::Object) {
		for (std::size_t i = 0; i < cues->keys.size(); ++i) {
			const auto& key = cues->keys[i];
			if (!IsNote(key) && Matches(fire, key) && !AddList(manifest, &cues->items[i], maximum))
				return std::nullopt;
		}
	}
	return maximum;
}

} // namespace

ZoomCuts SoundZoomCuts(const Data::Node& manifest)
{
	return {Cut(manifest, "fire", true), Cut(manifest, "impact", false)};
}

} // namespace KT1::Audio
