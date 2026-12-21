/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 settings that were renamed: a value saved under the old key counts until the new key is set. No engine include.

#ifndef KT1_CORE_COMMON_SETTING_KEYS_H
#define KT1_CORE_COMMON_SETTING_KEYS_H

#include <string>
#include <string_view>

namespace KT1::Core::SettingKeys {

// the key a setting had before it was renamed; "": never renamed
inline std::string_view OldKey(std::string_view key) {
	if (key == "KardashevFxScale") return "SplinterFxScale";
	if (key == "KardashevDecalScale") return "SplinterDecalScale";
	return {};
}

// a setting's text, the old key's while the new one is not set; get gives "" for a key that is not set
template<class Get> std::string Read(const Get& get, const std::string& key) {
	std::string now = get(key);
	const std::string_view old = OldKey(key);
	return !now.empty() || old.empty() ? now : std::string(get(std::string(old)));
}

// the key that holds the setting's value; isSet tells whether a key is set
template<class IsSet> std::string Holder(const IsSet& isSet, const std::string& key) {
	const std::string_view old = OldKey(key);
	return !old.empty() && !isSet(key) && isSet(std::string(old)) ? std::string(old) : key;
}

} // namespace KT1::Core::SettingKeys

#endif
