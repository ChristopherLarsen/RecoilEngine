/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include "System/Object.h"
#include "System/ContainerUtil.h"
#include "System/creg/STL_Map.h"
#include "System/Log/ILog.h"
#include "System/Platform/CrashHandler.h"
#include "System/Threading/SharedGuard.h" // KT1: reports shared changes made in threaded loops

CR_BIND(CObject, )

CR_REG_METADATA(CObject, (
	CR_MEMBER(sync_id),

	CR_MEMBER(detached),

	CR_MEMBER(listening),
	CR_MEMBER(listeners),
	CR_MEMBER(listenersDepTbl),
	CR_MEMBER(listeningDepTbl),

	CR_SERIALIZER(Serialize)
))

std::atomic<std::int64_t> CObject::cur_sync_id(0);

// supcom: the counter is not in a save, so after a load it stood near zero while the loaded objects kept their high ids. New objects then
// got ids that loaded ones already have, VectorEraseSorted found the other object of that id and erased nothing, and a dead object stayed
// in the lists of the living: the next death told freed memory about it (crash in ~CObject, L22320 and L22334). It starts above every loaded id.
void CObject::Serialize(creg::ISerializer* s)
{
#ifdef USING_CREG
	if (s->IsWriting())
		return;

	std::int64_t cur = cur_sync_id.load();
	while (cur < sync_id && !cur_sync_id.compare_exchange_weak(cur, sync_id)) {}
#endif
}



static bool VectorInsertSorted(std::vector<CObject*>& v, CObject* o)
{
	return (spring::VectorInsertUniqueSorted(v, o, [](const CObject* a, const CObject* b) { return (a->GetSyncID() < b->GetSyncID()); }));
}

static bool VectorEraseSorted(std::vector<CObject*>& v, CObject* o)
{
	return (spring::VectorEraseUniqueSorted(v, o, [](const CObject* a, const CObject* b) { return (a->GetSyncID() < b->GetSyncID()); }));
}



CObject::CObject() : detached(false)
{
	// Note1: this static var is shared between all different types of classes synced & unsynced (CUnit, CFeature, CProjectile, ...)
	//  Still it doesn't break syncness even when synced objects have different sync_ids between clients as long as the sync_id is
	//  creation time dependent and monotonously increasing, so the _order_ remains between clients.

	// Use atomic fetch-and-add, so threads don't read half written data nor write old (= smaller) numbers
	sync_id = ++cur_sync_id;

	assert((sync_id + 1) > sync_id); // check for overflow
}


CObject::~CObject()
{
	assert(!detached);
	detached = true;

	// NB: listenersDepTbl must be iterated sequentially
	// due to the presence of obj->DependentDied(this);
	// The order of naive iteration becomes undefined in
	// case "unsynced" dependencies like DEPENDENCE_SELECTED
	// are present in listenersDepTbl
	// Ex: can't use `for (const auto& p : listenersDepTbl) {}`
	for (std::underlying_type_t<DependenceType> dt = DEPENDENCE_ATTACKER, cnt = 0; dt < DEPENDENCE_COUNT && cnt < listenersDepTbl.size(); ++dt) {
		const auto it = listenersDepTbl.find(dt);
		if (it == listenersDepTbl.end())
			continue;

		++cnt;

		assert(it->second < listeners.size());

		for (CObject* obj: listeners[it->second]) {
			obj->DependentDied(this);

			const auto jt = obj->listeningDepTbl.find(it->first);

			if (jt == obj->listeningDepTbl.end())
				continue;

			VectorEraseSorted(obj->listening[ jt->second ], this);
		}
	}

	for (const auto& p: listeningDepTbl) {
		assert(p.first >= DEPENDENCE_ATTACKER && p.first < DEPENDENCE_COUNT);
		assert(p.second < listening.size());

		for (CObject* obj: listening[p.second]) {
			const auto jt = obj->listenersDepTbl.find(p.first);

			if (jt == obj->listenersDepTbl.end())
				continue;

			VectorEraseSorted(obj->listeners[ jt->second ], this);
		}
	}
}


// NOTE:
//   we can be listening to a single object from several different places
//   objects are responsible for not adding the same dependence more than
//   once, and preferably try to delete the dependence ASAP in order not
//   to waste memory
void CObject::AddDeathDependence(CObject* obj, DependenceType dep)
{
	KT1_SHARED("death link added");
	assert(!detached && !obj->detached);

	// check this explicitly
	if (detached || obj->detached)
		return;

	VectorInsertSorted(const_cast<TSyncSafeSet&>(     GetListening(dep)),  obj);
	VectorInsertSorted(const_cast<TSyncSafeSet&>(obj->GetListeners(dep)), this);
}


void CObject::DeleteDeathDependence(CObject* obj, DependenceType dep)
{
	KT1_SHARED("death link removed");
	assert(!detached);

	if (detached || obj->detached)
		return;

	const auto it =      listeningDepTbl.find(dep);
	const auto jt = obj->listenersDepTbl.find(dep);

	if (it !=      listeningDepTbl.end()) VectorEraseSorted(     listening[ it->second ],  obj);
	if (jt != obj->listenersDepTbl.end()) VectorEraseSorted(obj->listeners[ jt->second ], this);
}

