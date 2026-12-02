// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#include "MappedCueCatalog.h"

#include "Game/KT1/Data/Json.h"

#include <algorithm>
#include <utility>

namespace KT1::Audio {
namespace {

using Data::Node;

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
		if (NumericKey(key) || (list.kind != Node::Kind::List && !EmptyTable(&list)))
			return false;
		std::vector<std::string> names;
		names.reserve(list.items.size());
		for (const auto& value : list.items) {
			if (value.kind != Node::Kind::String)
				return false;
			names.push_back(value.text);
		}
		if (!cues.try_emplace(key, std::move(names)).second)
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

} // namespace

std::optional<MappedCueCatalog> ReadMappedCueCatalog(const Data::Node& manifest)
{
	MappedCueCatalog catalog;
	if (!ReadMap(manifest.Find("cuemap"), catalog.cues)
			|| !ReadOverrides(manifest.Find("unitoverrides"), catalog.overrides))
		return std::nullopt;
	return catalog;
}

} // namespace KT1::Audio
