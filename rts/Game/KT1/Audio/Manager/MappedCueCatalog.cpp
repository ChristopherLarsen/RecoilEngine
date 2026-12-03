// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "MappedCueCatalog.h"
#include "SoundManifest.h"

#include "Game/KT1/Data/Json.h"
#include "Game/KT1/Data/Number.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace KT1::Audio {
namespace {

using Data::Node;

bool LuaCatalogValues(const Node& node)
{
	if (node.kind == Node::Kind::Number) {
		float value;
		return Data::ReadNumber(node.text, value) == Data::NumberError::Ok;
	}
	std::unordered_set<std::string_view> keys;
	for (const auto& key : node.keys) {
		if (!keys.insert(key).second)
			return false;
	}
	return std::all_of(node.items.begin(), node.items.end(), LuaCatalogValues);
}

bool Note(std::string_view key)
{
	return !key.empty() && key.front() == '_';
}

bool NumericKey(std::string_view key)
{
	return !key.empty() && std::all_of(key.begin(), key.end(), [](char c) { return c >= '0' && c <= '9'; });
}

bool Absent(const Node* value)
{
	return value == nullptr || value->kind == Node::Kind::Null
		|| (value->kind == Node::Kind::Bool && !value->boolean);
}

bool EmptyTable(const Node* value)
{
	return value != nullptr && (value->kind == Node::Kind::List || value->kind == Node::Kind::Object)
		&& value->items.empty();
}

bool ReadChoiceList(const Node* list, std::vector<std::string>& names)
{
	if (list == nullptr || (list->kind != Node::Kind::List && !EmptyTable(list)))
		return false;
	names.reserve(list->items.size());
	for (const auto& value : list->items) {
		if (value.kind != Node::Kind::String)
			return false;
		names.push_back(value.text);
	}
	return true;
}

bool ReadMap(const Node* source, CueMap& cues)
{
	if (Absent(source) || EmptyTable(source))
		return true;
	if (source->kind != Node::Kind::Object)
		return false;

	for (std::size_t i = 0; i < source->keys.size(); ++i) {
		const auto& key = source->keys[i];
		const auto& list = source->items[i];
		if (Note(key) || Absent(&list))
			continue;
		std::vector<std::string> names;
		if (NumericKey(key) || !ReadChoiceList(&list, names) || !cues.try_emplace(key, std::move(names)).second)
			return false;
	}
	return true;
}

bool ReadOverrides(const Node* source, CueOverrides& overrides)
{
	if (Absent(source) || EmptyTable(source))
		return true;
	if (source->kind != Node::Kind::Object)
		return false;

	for (std::size_t i = 0; i < source->keys.size(); ++i) {
		const auto& unit = source->keys[i];
		const auto& choices = source->items[i];
		if (Note(unit) || Absent(&choices) || EmptyTable(&choices))
			continue;
		if (NumericKey(unit) || choices.kind != Node::Kind::Object)
			return false;
		auto [row, inserted] = overrides.try_emplace(unit);
		if (!inserted)
			return false;
		for (std::size_t j = 0; j < choices.keys.size(); ++j) {
			const auto& sourceKey = choices.keys[j];
			const auto& alternate = choices.items[j];
			if (Note(sourceKey) || Absent(&alternate))
				continue;
			if (NumericKey(sourceKey) || alternate.kind != Node::Kind::String)
				return false;
			if (!row->second.try_emplace(sourceKey, alternate.text).second)
				return false;
		}
	}
	return true;
}

bool ReadEvents(const Node* source, DefaultCueCatalog& catalog)
{
	if (source == nullptr || source->kind != Node::Kind::Object)
		return false;
	for (std::size_t i = 0; i < source->keys.size(); ++i) {
		const auto& name = source->keys[i];
		const auto& value = source->items[i];
		if (Note(name) || Absent(&value))
			continue;
		if (NumericKey(name) || value.kind != Node::Kind::Object)
			return false;
		EventSoundChoices event;
		if (!ReadChoiceList(value.Find("default"), event.defaults)
				|| !ReadMap(value.Find("variants"), event.variants)
				|| !ReadMap(value.Find("family"), event.families)
				|| !catalog.events.try_emplace(name, std::move(event)).second)
			return false;
	}
	return true;
}

bool ReadItems(const Node* source, SoundItems& items)
{
	if (EmptyTable(source))
		return true;
	if (source == nullptr || source->kind != Node::Kind::Object)
		return false;
	for (std::size_t i = 0; i < source->keys.size(); ++i) {
		const auto& name = source->keys[i];
		const auto& value = source->items[i];
		if (Note(name) || Absent(&value))
			continue;
		if (NumericKey(name) || (value.kind != Node::Kind::Object && !EmptyTable(&value)))
			return false;
		if (!items.try_emplace(name, SoundItemChoice{!Absent(value.Find("palette")), !Absent(value.Find("buckets"))}).second)
			return false;
	}
	return true;
}

bool ReadPitches(const Node* source, SoundPitches& pitches)
{
	if (Absent(source) || EmptyTable(source))
		return true;
	if (source->kind != Node::Kind::Object)
		return false;
	for (std::size_t i = 0; i < source->keys.size(); ++i) {
		const auto& name = source->keys[i];
		const auto& value = source->items[i];
		if (Note(name) || Absent(&value))
			continue;
		float pitch;
		if (NumericKey(name) || value.kind != Node::Kind::Number || Data::ReadNumber(value.text, pitch) != Data::NumberError::Ok
				|| !pitches.try_emplace(name, pitch).second)
			return false;
	}
	return true;
}

std::pair<float, float> PitchRange(const SoundPitches& pitches, float fallback)
{
	auto range = std::pair{fallback, fallback};
	for (const auto& entry : pitches) {
		range.first = std::min(range.first, entry.second);
		range.second = std::max(range.second, entry.second);
	}
	return range;
}

bool PitchBucketsFit(const DefaultCueCatalog& catalog)
{
	const bool usesPitch = std::any_of(catalog.items.begin(), catalog.items.end(),
		[](const auto& item) { return item.second.buckets; });
	if (!usesPitch)
		return true;
	const auto [lowFaction, highFaction] = PitchRange(catalog.pitch.faction, 1.0f);
	const auto [lowUnit, highUnit] = PitchRange(catalog.pitch.unit, 0.0f);
	return SoundPitchBucketIndex(lowFaction + lowUnit, catalog.pitch.step).has_value()
		&& SoundPitchBucketIndex(highFaction + highUnit, catalog.pitch.step).has_value();
}

} // namespace

bool ParseSoundManifest(std::string_view text, Data::Node& root)
{
	// The released game JSON reader decodes the ordinary escapes and rejects Unicode escape syntax.
	for (std::size_t i = 0; i + 1 < text.size(); ++i) {
		if (text[i] != '\\')
			continue;
		if (text[i + 1] == 'u')
			return false;
		++i;
	}
	std::string error;
	return Data::ReadObject(text, root, error) && LuaCatalogValues(root);
}

std::optional<MappedCueCatalog> ReadMappedCueCatalog(const Data::Node& manifest)
{
	MappedCueCatalog catalog;
	if (!ReadMap(manifest.Find("cuemap"), catalog.cues)
			|| !ReadOverrides(manifest.Find("unitoverrides"), catalog.overrides))
		return std::nullopt;
	return catalog;
}

std::optional<DefaultCueCatalog> ReadDefaultCueCatalog(const Data::Node& manifest)
{
	DefaultCueCatalog catalog;
	if (!ReadEvents(manifest.Find("events"), catalog) || !ReadItems(manifest.Find("items"), catalog.items)
			|| !ReadPitches(manifest.Find("flavourpitch"), catalog.pitch.faction)
			|| !ReadPitches(manifest.Find("unitpitch"), catalog.pitch.unit))
		return std::nullopt;
	const Node* step = manifest.Find("bucket_step");
	if (!Absent(step) && (step->kind != Node::Kind::Number
			|| Data::ReadNumber(step->text, catalog.pitch.step) != Data::NumberError::Ok || catalog.pitch.step <= 0))
		return std::nullopt;
	if (!PitchBucketsFit(catalog))
		return std::nullopt;
	return catalog;
}

} // namespace KT1::Audio
