/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Rows of kt1-frames.txt.gz: "S <us> <thread> <address> <address> ..." from the innermost call out. An address in the engine is an
// offset in hex; "=" is the same calls as this thread's last sample; one in a library is "<number>+<offset>" with the library named once by "M <number> <file>". "T <thread> main".
// Nothing here allocates or takes a lock while a thread is stopped: that thread may hold it.
#include "KT1StackSampler.h"

#if defined(_WIN32) && defined(__x86_64__)
#include "KT1FrameBench.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace KT1::StackSampler {
namespace {

constexpr int DEPTH = 40;                                       // DESIGN: calls kept a sample
constexpr auto EVERY = std::chrono::milliseconds(20);           // DESIGN: 50 samples a second
constexpr int LIST_EVERY = 100;                                 // DESIGN: samples between two looks for new threads

struct Watched { DWORD id; HANDLE handle; std::string last; };
struct Module { uintptr_t from, to; };
std::atomic<bool> quit{false};
std::thread sampler;
DWORD mainThread = 0;

void List(std::vector<Watched>& threads) {
	const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	if (all == INVALID_HANDLE_VALUE) return;
	THREADENTRY32 entry{};
	entry.dwSize = sizeof(entry);
	for (BOOL more = Thread32First(all, &entry); more; more = Thread32Next(all, &entry)) {
		const DWORD id = entry.th32ThreadID;
		if (entry.th32OwnerProcessID != GetCurrentProcessId() || id == GetCurrentThreadId()) continue;
		if (std::any_of(threads.begin(), threads.end(), [id](const Watched& w) { return w.id == id; })) continue;
		const HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | SYNCHRONIZE, FALSE, id);
		if (h == nullptr) continue;
		if (GetProcessIdOfThread(h) == GetCurrentProcessId()) threads.push_back({id, h, {}});
		else CloseHandle(h);
	}
	CloseHandle(all);
}

struct ResumeOnExit {
	HANDLE thread;
	~ResumeOnExit() { ResumeThread(thread); }
};

int Walk(HANDLE thread, std::array<uintptr_t, DEPTH>& out) {
	alignas(16) CONTEXT context{};
	context.ContextFlags = CONTEXT_FULL;
	if (SuspendThread(thread) == static_cast<DWORD>(-1)) return 0;
	const ResumeOnExit resume{thread};
	int n = 0;
	MEMORY_BASIC_INFORMATION stack{};
	if (GetThreadContext(thread, &context) && VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &stack, sizeof(stack)) != 0
			&& stack.State == MEM_COMMIT && (stack.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 && stack.RegionSize >= sizeof(DWORD64)) {
		const DWORD64 low = reinterpret_cast<DWORD64>(stack.BaseAddress), high = low + stack.RegionSize - sizeof(DWORD64);
		while (n < DEPTH && context.Rip != 0 && context.Rsp >= low && context.Rsp <= high) {   // off its stack: a bad record
			out[n++] = context.Rip;
			DWORD64 base = 0;
			const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
			if (function == nullptr) {                          // a leaf without a record: the return address is on top
				if (n > 1) break;                               // deeper in it is no code we know
				DWORD64 caller = 0;
				if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(context.Rsp), &caller, sizeof(caller), nullptr)) break;
				context.Rip = caller;
				context.Rsp += sizeof(DWORD64);
				continue;
			}
			void* handler = nullptr;
			DWORD64 frame = 0;
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, function, &context, &handler, &frame, nullptr);
		}
	}
	return n;
}

struct Names {
	Module engine{};
	std::vector<Module> known;

	static Module RangeOf(HMODULE h) {
		const auto base = reinterpret_cast<uintptr_t>(h);
		const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
		const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
		return {base, base + nt->OptionalHeader.SizeOfImage};
	}
	Names(): engine(RangeOf(GetModuleHandleW(nullptr))) {}

	void Add(std::string& row, uintptr_t address) {
		char text[40];
		if (address >= engine.from && address < engine.to) {
			std::snprintf(text, sizeof(text), " %llx", static_cast<unsigned long long>(address - engine.from));
			row += text;
			return;
		}
		size_t i = 0;
		while (i < known.size() && !(address >= known[i].from && address < known[i].to)) ++i;
		if (i == known.size()) {
			HMODULE h = nullptr;
			if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCSTR>(address), &h)) {
				row += " ?";
				return;
			}
			known.push_back(RangeOf(h));
			char file[MAX_PATH] = {};
			GetModuleFileNameA(h, file, sizeof(file) - 1);
			FreeLibrary(h);
			const std::string whole = file;
			FrameBench::Row("M " + std::to_string(i) + " " + whole.substr(whole.find_last_of("\\/") + 1));
		}
		std::snprintf(text, sizeof(text), " %d+%llx", static_cast<int>(i), static_cast<unsigned long long>(address - known[i].from));
		row += text;
	}
};

void Run() {
	std::vector<Watched> threads;
	Names names;
	std::array<uintptr_t, DEPTH> calls{};
	std::string row;
	uint64_t missed = 0;
	FrameBench::Row("T " + std::to_string(mainThread) + " main");
	for (int n = 0; !quit; ++n) {
		if (n % LIST_EVERY == 0) List(threads);
		const std::string at = std::to_string(FrameBench::Now());
		for (size_t i = 0; i < threads.size();) {
			if (WaitForSingleObject(threads[i].handle, 0) == WAIT_OBJECT_0) {   // it has ended
				CloseHandle(threads[i].handle);
				threads.erase(threads.begin() + static_cast<std::ptrdiff_t>(i));
				continue;
			}
			const int depth = Walk(threads[i].handle, calls);
			if (depth > 0) {
				row.clear();
				for (int k = 0; k < depth; ++k) names.Add(row, calls[k]);
				const std::string head = "S " + at + " " + std::to_string(threads[i].id);
				FrameBench::Row(head + (row == threads[i].last ? " =" : row));
				threads[i].last.swap(row);
			} else ++missed;
			++i;
		}
		std::this_thread::sleep_for(EVERY);
	}
	FrameBench::Row("H samples_missed " + std::to_string(missed));
	for (const Watched& w : threads) CloseHandle(w.handle);
}

} // namespace

void Start() {
	mainThread = GetCurrentThreadId();
	quit = false;
	sampler = std::thread(Run);
}
void Stop() {
	quit = true;
	if (sampler.joinable()) sampler.join();
}

} // namespace KT1::StackSampler
#else
namespace KT1::StackSampler {
	void Start() {}
	void Stop() {}
}
#endif
