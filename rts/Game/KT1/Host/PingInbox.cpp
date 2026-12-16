/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "PingInbox.h"

#include <utility>

namespace KT1::PingInbox {

namespace {
constexpr size_t MOST = 1024;        // DESIGN: kept while no panel takes them
std::vector<Note>& Notes() {
	static auto* notes = new std::vector<Note>;   // never freed: no destructor at exit
	return *notes;
}
std::vector<Gift>& Gifts() {
	static auto* gifts = new std::vector<Gift>;
	return *gifts;
}
} // namespace

void Put(Note note) {
	if (Notes().size() < MOST) Notes().push_back(std::move(note));
}
std::vector<Note> Take() { return std::exchange(Notes(), {}); }
void PutGift(Gift gift) {
	if (Gifts().size() < MOST) Gifts().push_back(std::move(gift));
}
std::vector<Gift> TakeGifts() { return std::exchange(Gifts(), {}); }
void Clear() { Notes().clear(); Gifts().clear(); }

} // namespace KT1::PingInbox
