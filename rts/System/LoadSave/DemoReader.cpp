/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "DemoReader.h"

#include "Game/GameVersion.h"
#include "Game/KT1/Core/Front/Demo.h" // KT1 MCH-008 v1: the replay version decision
#include "Sim/Misc/GlobalConstants.h"

#include "DemoFileExtension.h"

#ifndef TOOLS
#include "System/Config/ConfigHandler.h"
CONFIG(bool, DisableDemoVersionCheck).defaultValue(false).description("Allow to play every replay file (may crash / cause undefined behaviour in replays)");
#endif

#include "System/Exceptions.h"
#include "System/FileSystem/GZFileHandler.h"
#include "System/FileSystem/FileSystem.h"
#include "System/Log/ILog.h"
#include "System/Net/RawPacket.h"

#include <array>
#include <climits>
#include <stdexcept>
#include <cassert>
#include <cstdlib>
#include <cstring>


static bool CheckDemoHeader(const DemoFileHeader& fileHeader)
{
	if (memcmp(fileHeader.magic, DEMOFILE_MAGIC, sizeof(fileHeader.magic)) != 0)
		return false;

	if (fileHeader.version != DEMOFILE_VERSION)
		return false;

	if (fileHeader.headerSize != sizeof(DemoFileHeader))
		return false;

	if (fileHeader.playerStatElemSize != sizeof(PlayerStatistics))
		return false;
	if (fileHeader.teamStatElemSize != sizeof(TeamStatistics))
		return false;

	// KT1 MCH-008 v1: the version stamp itself, its sim rate included, is judged by the front-end decision
	// (KT1::Core::Front::Decide) in the constructor; the format checks above (magic, version, header/stat sizes) are never clamped
	return true;
}


CDemoReader::CDemoReader(const std::string& filename, float curTime): playbackDemo(new CGZFileHandler(filename, SPRING_VFS_PWD_ALL))
{
	demoName = filename;

	if (!IsDemoExtension(FileSystem::GetExtensionLowerCase(filename)))
		throw content_error("Unsupported demo extension: " + FileSystem::GetExtensionLowerCase(filename));

	// file not found -> exception
	if (!playbackDemo->FileExists())
		throw user_error("Demofile not found: " + filename);

	playbackDemo->Read((char*)&fileHeader, sizeof(fileHeader));
	fileHeader.swab();

#ifndef TOOLS
	const bool disableCheck = configHandler->GetBool("DisableDemoVersionCheck");
#else
	const bool disableCheck = false;
#endif
	// KT1 MCH-008 v1: a development build plays a demo of another build with a warning, as it did under MCH-008-G;
	// the recorded game is not in the header, so only the engine stamp is judged here (the browser checks both)
	using DemoDecision = KT1::Core::Front::DemoDecision;
	const bool allowMismatch = disableCheck || !SpringVersion::IsRelease();
	const auto recorded = KT1::Core::SplitAmounts(fileHeader.versionString);
	const std::string recordedEngine(recorded.engine);
	const auto verdict = KT1::Core::Front::Decide(recordedEngine, "", SpringVersion::GetSync(), "", allowMismatch, recorded.amounts);

	const bool headerFits = CheckDemoHeader(fileHeader);

#ifndef TOOLS
	// KT1 SIM-10HZ-PLAN: a demo of another sim rate is refused in every build and whatever DisableDemoVersionCheck says, since its
	// frames are not ours; the tools only read one
	if (headerFits && verdict.failed == "rate") {
		throw std::runtime_error("[" + std::string(__func__) + "] demo-file \"" + filename + "\" was recorded at "
			+ std::to_string(KT1::Core::StampRate(fileHeader.versionString)) + " simulation steps a second by \"" + fileHeader.versionString
			+ "\"; this engine runs " + std::to_string(GAME_SPEED));
	}
	// KT1 hook: nor one from before the economy numbers changed, whatever build or setting
	if (headerFits && verdict.failed == "amounts")
		throw content_error("This replay was recorded before the game's economy numbers changed and can no longer be watched.");
#endif

	if (!headerFits || verdict.outcome == DemoDecision::Outcome::Refuse) {
		char buf[1024];
		const char* fmt = "[%s] demo-file \"%s\" (%d bytes, magic \"%s\") corrupt or created by a different Spring version, expected \"%s\"";

		memset(buf, 0, sizeof(buf));
		snprintf(buf, sizeof(buf) - 1, fmt, __func__, filename.c_str(), playbackDemo->FileSize(), fileHeader.magic, fileHeader.versionString);

#ifndef TOOLS
		if (!disableCheck)
			throw std::runtime_error(buf);
#endif
		LOG_L(L_WARNING, "%s", buf);
	} else if (verdict.outcome == DemoDecision::Outcome::PlayAsCurrent) {
		LOG_L(L_WARNING, "[%s] demo-file \"%s\": version stamp mismatch, recorded by \"%s\", played as \"%s\" (source: %s)", __func__, filename.c_str(),
			fileHeader.versionString, verdict.played.c_str(), disableCheck ? "DisableDemoVersionCheck" : "development build");
	}

	if (fileHeader.scriptSize != 0) {
		setupScript.resize(fileHeader.scriptSize, 0);
		playbackDemo->Read(const_cast<char*>(setupScript.data()), setupScript.size());
	}

	playbackDemo->Read((char*)&chunkHeader, sizeof(chunkHeader));
	chunkHeader.swab();

	demoTimeOffset = curTime - chunkHeader.modGameTime - 0.1f;
	nextDemoReadTime = curTime - 0.01f;

	const long curPos = playbackDemo->GetPos();
	playbackDemo->Seek(0, std::ios::end);
	playbackDemoSize = playbackDemo->GetPos();

	if (fileHeader.demoStreamSize != 0) {
		bytesRemaining = fileHeader.demoStreamSize;
	} else {
		// Spring crashed while recording the demo: replay until EOF,
		// but at most filesize bytes to block watching demo of running game.
		// For this we must determine the file size.
		// (if this had still used CFileHandler that would have been easier ;-))
		bytesRemaining = playbackDemoSize - curPos;
	}
	playbackDemo->Seek(curPos);
}


CDemoReader::~CDemoReader()
{
	delete playbackDemo;
}


netcode::RawPacket* CDemoReader::GetData(const float readTime)
{
	if (ReachedEnd())
		return nullptr;

	// when paused, modGameTime does not increase (ie. we
	// always pass the same readTime value) so no separate
	// check needed
	if (readTime >= nextDemoReadTime) {
		netcode::RawPacket* buf = new netcode::RawPacket(chunkHeader.length);
		if (playbackDemo->Read((char*)(buf->data), chunkHeader.length) < chunkHeader.length) {
			delete buf;
			bytesRemaining = 0;
			return nullptr;
		}
		bytesRemaining -= chunkHeader.length;

		if (!ReachedEnd()) {
			// read next chunk header
			if (playbackDemo->Read((char*)&chunkHeader, sizeof(chunkHeader)) < sizeof(chunkHeader)) {
				delete buf;
				bytesRemaining = 0;
				return nullptr;
			}
			chunkHeader.swab();
			nextDemoReadTime = chunkHeader.modGameTime + demoTimeOffset;
			bytesRemaining -= sizeof(chunkHeader);
		}
		if (readTime < 0) {
			delete buf;
			return nullptr;
		}
		return buf;
	}

	return nullptr;
}

bool CDemoReader::ReachedEnd()
{
	return (bytesRemaining <= 0 || playbackDemo->Eof() || (playbackDemo->GetPos() > playbackDemoSize));
}


void CDemoReader::LoadStats()
{
	// Stats are not available if Spring crashed while writing the demo.
	if (fileHeader.demoStreamSize == 0)
		return;

	const int curPos = playbackDemo->GetPos();
	playbackDemo->Seek(fileHeader.headerSize + fileHeader.scriptSize + fileHeader.demoStreamSize);

	winningAllyTeams.clear();
	playerStats.clear();
	teamStats.clear();

	for (int allyTeamNum = 0; allyTeamNum < fileHeader.winningAllyTeamsSize; ++allyTeamNum) {
		unsigned char winnerAllyTeam;
		playbackDemo->Read((char*) &winnerAllyTeam, sizeof(unsigned char));
		winningAllyTeams.push_back(winnerAllyTeam);
	}

	for (int playerNum = 0; playerNum < fileHeader.numPlayers; ++playerNum) {
		PlayerStatistics buf;
		playbackDemo->Read(reinterpret_cast<char*>(&buf), sizeof(PlayerStatistics));
		buf.swab();
		playerStats.push_back(buf);
	}

	{ // Team statistics follow player statistics.
		teamStats.resize(fileHeader.numTeams);
		// Read the array containing the number of team stats for each team.
		std::array<int, MAX_TEAMS> numStatsPerTeam;

		assert(fileHeader.numTeams <= numStatsPerTeam.size());
		numStatsPerTeam.fill(0);
		playbackDemo->Read(reinterpret_cast<char*>(numStatsPerTeam.data()), fileHeader.numTeams);

		for (int teamNum = 0; teamNum < fileHeader.numTeams; ++teamNum) {
			for (int i = 0; i < numStatsPerTeam[teamNum]; ++i) {
				TeamStatistics buf;
				playbackDemo->Read(reinterpret_cast<char*>(&buf), sizeof(TeamStatistics));
				buf.swab();
				teamStats[teamNum].push_back(buf);
			}
		}
	}

	playbackDemo->Seek(curPos);
}
