/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/**
 * @brief error messages
 * Error handling based on platform.
 */


#include "errorhandler.h"

#include <chrono>
#include <cstdlib>
#include <string>
#include <functional>

#include "System/SpringExitCode.h"
#include "System/Log/ILog.h"
#include "System/Log/LogSinkHandler.h"
#include "System/Threading/SpringThreading.h"

#if !defined(DEDICATED)
	#include "System/SpringApp.h"
	#include "System/Platform/Threading.h"
#endif
#if !defined(DEDICATED) && !defined(HEADLESS)
	#include "Net/GameServer.h"
	#include "Net/Protocol/NetProtocol.h"
	#include "System/Platform/MessageBox.h"
#endif
#ifdef DEDICATED
	#include "Net/GameServer.h"
	#include "System/SafeUtil.h"
#endif


static void ExitSpringProcessAux(bool waitForExit, bool exitSuccess)
{
	// wait a bit before forcing the kill
	if (waitForExit)
		spring::this_thread::sleep_for(std::chrono::seconds(5));

	logSinkHandler.SetSinking(false);

#ifdef _MSC_VER
	if (!exitSuccess)
		TerminateProcess(GetCurrentProcess(), spring::EXIT_CODE_CRASHED);
#endif

	exit(spring::EXIT_CODE_CRASHED);
}


#ifdef DEDICATED
static void ExitSpringProcess(const char* msg, const char* caption, unsigned int flags)
{
	LOG_L(L_ERROR, "[%s] errorMsg=\"%s\" msgCaption=\"%s\"", __func__, msg, caption);

	spring::SafeDelete(gameServer);
	ExitSpringProcessAux(false, true);
}

#else

static void ExitSpringProcess(const char* msg, const char* caption, unsigned int flags)
{
	LOG_L(L_FATAL, "[%s] errorMsg=\"%s\" msgCaption=\"%s\" mainThread=%d", __func__, msg, caption, Threading::IsMainThread());

	switch (SpringApp::PostKill(Threading::Error(caption, msg, flags))) {
		case -1: {
			// main thread; either gets to ESPA first and cleans up our process or exit is forced by this
			std::function<void()> forcedExitFunc = [&]() { ExitSpringProcessAux(true, false); };
			spring::thread forcedExitThread = spring::thread(forcedExitFunc);

			// .join can (very rarely) throw a no-such-process exception if it runs in parallel with exit
			assert(forcedExitThread.joinable());
			forcedExitThread.detach();

			SpringApp::Kill(false);
		} break;
		case 0: { assert(false); } break; // [unreachable] thread failed to post, ESPA
		case 1: {        return; } break; // thread posted successfully
	}

	ExitSpringProcessAux(false, false);
}
#endif


bool NoCrashDialog()
{
	for (const char* name: {"KARDASHEV_NO_CRASH_DIALOG", "SPRING_NO_CRASH_DIALOG"}) {
		const char* v = std::getenv(name);

		if (v != nullptr && v[0] != '\0' && !(v[0] == '0' && v[1] == '\0'))
			return true;
	}

	return false;
}

void ErrorMessageBox(const char* msg, const char* caption, unsigned int flags)
{
	#if (!defined(DEDICATED) && !defined(HEADLESS))
	if (Threading::IsMainThread() && !NoCrashDialog()) {
		// the thread that throws up this message-box will be blocked
		// until it is clicked away which can cause spurious detected
		// hangs, so deregister it here (by forwarding an empty error)
		// note: main also does the talking for other threads via Run
		SpringApp::PostKill({});
		// KT1: a game in a crash dialog is dead; the others must not wait for its player until somebody closes the dialog
		if (clientNet != nullptr)
			clientNet->GiveUpLine();
		if (gameServer != nullptr)
			gameServer->KT1GiveUp(); // KT1 hook: HostLeaves
		Platform::MsgBox(msg, caption, flags);
	}
	#endif

	ExitSpringProcess(msg, caption, flags);
}

