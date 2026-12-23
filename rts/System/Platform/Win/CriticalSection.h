/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef CRITICALSECTION_H
#define CRITICALSECTION_H

#if   defined(_WIN32)

// no <windows.h> here: this header reaches most of the engine, and windows.h costs each file about 3 s to compile
#include <atomic>
#include <cstddef>
#include "System/Misc/SpringTime.h"


struct _RTL_CRITICAL_SECTION; // CRITICAL_SECTION

class CriticalSection
{
private:
	typedef _RTL_CRITICAL_SECTION native_type;

	// sizeof(CRITICAL_SECTION); CriticalSection.cpp static_asserts it
	static constexpr size_t NATIVE_SIZE = (sizeof(void*) == 8) ? 40 : 24;

public:
	typedef native_type* native_handle_type;

	CriticalSection() noexcept;
	~CriticalSection();

	CriticalSection(const CriticalSection&) = delete;
	CriticalSection& operator=(const CriticalSection&) = delete;

	void lock();
	bool try_lock() noexcept;
	void unlock();

	native_handle_type native_handle() { return reinterpret_cast<native_handle_type>(&mtx[0]); }

protected:
	alignas(void*) unsigned char mtx[NATIVE_SIZE];
};



class win_signal {
public:
	win_signal() noexcept;
	~win_signal();

	win_signal(const win_signal&) = delete;
	win_signal& operator=(const win_signal&) = delete;

	void wait();
	void wait_for(spring_time t);
	void notify_all(const int min_sleepers = 1);

protected:
	std::atomic_int sleepers;
	void* event; // HANDLE
};

#endif

#endif // CRITICALSECTION_H
