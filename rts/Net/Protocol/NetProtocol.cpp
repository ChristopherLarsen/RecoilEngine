/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

// included first due to "WinSock.h has already been included" error on Windows
#include "System/Net/UDPConnection.h"
#include "System/Net/LocalConnection.h"

#include "NetProtocol.h"
#include "Game/ClientSetup.h"
#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Host/HostLeaves.h" // KT1 hook: HostLeaves
#include "Sim/Misc/GlobalConstants.h"
#include "System/LoadSave/DemoRecorder.h"
// #include "System/Net/LocalConnection.h"
// #include "System/Net/UDPConnection.h"
#include "System/Net/UnpackPacket.h"
#include "System/Platform/Threading.h"
#include "System/Config/ConfigHandler.h"
#include "System/GlobalConfig.h"
#include "System/Log/ILog.h"
#include "System/SafeUtil.h"

CONFIG(int, SourcePort).defaultValue(0);


CNetProtocol* clientNet = nullptr;

CNetProtocol::CNetProtocol() {
	static_assert(sizeof(serverConnMem) >= sizeof(netcode::UDPConnection), "");
	static_assert(sizeof(serverConnMem) >= sizeof(netcode::CLocalConnection), "");
	static_assert(sizeof(demoRecordMem) >= sizeof(CDemoRecorder), "");

	memset(serverConnMem, 0, sizeof(serverConnMem));
	memset(demoRecordMem, 0, sizeof(demoRecordMem));

	demoRecordPtr = new (demoRecordMem) CDemoRecorder();
}

CNetProtocol::~CNetProtocol()
{
	lineKeeper.Stop();

	// when the client-server connection is deleted, make sure
	// the server cleans up its corresponding connection to the
	// client
	Send(CBaseNetProtocol::Get().SendQuit(__func__));
	Close(true);
	KT1::HostLeaves::Client::Stop(); // KT1 hook: HostLeaves

	LOG("[NetProto::%s] %s",__func__, serverConnPtr->Statistics().c_str());

	spring::SafeDestruct(serverConnPtr);
	spring::SafeDestruct(demoRecordPtr);
}


void CNetProtocol::InitClient(std::shared_ptr<ClientSetup> clientSetup, const std::string& clientVersion, const std::string& clientPlatform)
{
	userName = clientSetup->myPlayerName;
	userPasswd = clientSetup->myPasswd;

	remoteServer = true;
	serverConnPtr = new (serverConnMem) netcode::UDPConnection(configHandler->GetInt("SourcePort"), clientSetup->hostIP, clientSetup->hostPort);
	serverConnPtr->Unmute();
	serverConnPtr->SendData(CBaseNetProtocol::Get().SendAttemptConnect(userName, userPasswd, clientVersion, clientPlatform, globalConfig.networkLossFactor));
	serverConnPtr->Flush(true);
	KT1::HostLeaves::Client::Start(*this, clientSetup, clientVersion, clientPlatform); // KT1 hook: HostLeaves

	LOG("[NetProto::%s] connecting to IP %s on port %i using name %s", __func__, clientSetup->hostIP.c_str(), clientSetup->hostPort, userName.c_str());
}

void CNetProtocol::InitLocalClient()
{
	// KT1: in a match (GameEndOnConnectionLoss off) this replaces the connection that KeepLine's thread serves
	lineKeeper.Stop();
	remoteServer = false;
	KT1::HostLeaves::Client::Stop(); // KT1 hook: HostLeaves

	serverConnPtr = new (serverConnMem) netcode::CLocalConnection();
	serverConnPtr->Flush();

	LOG("[NetProto::%s] connecting to local server", __func__);
}


void CNetProtocol::AttemptReconnect(const std::string& myVersion, const std::string& myPlatform)
{
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	netcode::UDPConnection conn(*serverConnPtr);

	conn.Unmute();
	conn.SendData(CBaseNetProtocol::Get().SendAttemptConnect(userName, userPasswd, myVersion, myPlatform, globalConfig.networkLossFactor, true));
	conn.Flush(true);

	LOG("[NetProto::%s] reconnecting to server... %ds", __func__, dynamic_cast<decltype(conn)*>(serverConnPtr)->GetReconnectSecs());
}


bool CNetProtocol::NeedsReconnect() {
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	return serverConnPtr->NeedsReconnect();
}

bool CNetProtocol::CheckTimeout(int nsecs, bool initial) const {
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	return serverConnPtr->CheckTimeout(nsecs, initial);
}

void CNetProtocol::SetTimeout(int nsecs)
{
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	serverConnPtr->SetTimeout(nsecs);
	KT1::HostLeaves::Client::Ruled(nsecs); // KT1 hook: HostLeaves
}

bool CNetProtocol::Connected() const
{
	return (serverConnPtr->GetDataReceived() > 0);
}

std::string CNetProtocol::ConnectionStr() const
{
	return serverConnPtr->GetFullAddress();
}

std::shared_ptr<const netcode::RawPacket> CNetProtocol::Peek(unsigned ahead) const
{
	// KT1: KeepLine's thread may add to the queue (at its end, so an index stays good between two calls)
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	if (KT1::HostLeaves::Client::Halted()) return {}; // KT1 hook: HostLeaves
	return serverConnPtr->Peek(ahead);
}

void CNetProtocol::DeleteBufferPacketAt(unsigned index)
{
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	return serverConnPtr->DeleteBufferPacketAt(index);
}


float CNetProtocol::GetPacketTime(int frameNum) const
{
	// startTime is not yet defined pre-simframe
	if (frameNum < 0)
		return gu->gameTime;

	return (gu->startTime + frameNum * INV_GAME_SPEED);
}


std::shared_ptr<const netcode::RawPacket> CNetProtocol::GetData(int frameNum)
{
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	std::shared_ptr<const netcode::RawPacket> ret = KT1::HostLeaves::Client::Next(*serverConnPtr); // KT1 hook: HostLeaves (was: serverConnPtr->GetData())

	if (ret == nullptr)
		return ret;
	if (ret->data[0] == NETMSG_GAMEDATA)
		return ret;

	if (demoRecordPtr->IsValid())
		demoRecordPtr->SaveToDemo(ret->data, ret->length, GetPacketTime(frameNum));

	return ret;
}


void CNetProtocol::Send(const netcode::RawPacket* pkt) { Send(std::shared_ptr<const netcode::RawPacket>(pkt)); }
void CNetProtocol::Send(std::shared_ptr<const netcode::RawPacket> pkt)
{
	std::lock_guard<spring::spinlock> lock(serverConnMutex);
	if (!KT1::HostLeaves::Client::Sent(*pkt)) return; // KT1 hook: HostLeaves
	serverConnPtr->SendData(pkt);
}


__FORCE_ALIGN_STACK__
void CNetProtocol::UpdateLoop()
{
	Threading::SetThreadName("heartbeat");

	while (keepUpdating) {
		Update();
		spring_msecs(100).sleep();
	}
}

void CNetProtocol::Update()
{
	lineKeeper.GameServed(spring_gettime().toMilliSecsi());
	UpdateLine();
	KT1::HostLeaves::Client::Served(*this); // KT1 hook: HostLeaves (not for KeepLine's thread: a game that hangs has no part in the choice of a host)
}

// PARITY:faf-re net/CNetUDPConnector.cpp:162-163 (the lines have a thread of their own), CNetUDPConnection.cpp:1094-1095, 1137-1138 (it
// sends a sign of life at a fixed interval, whatever the game does)
void CNetProtocol::KeepLine()
{
	if (!remoteServer)
		return;

	const auto now = [] { return spring_gettime().toMilliSecsi(); };
	lineKeeper.Start(now(), [this, now] {
		return Threading::CreateNewThread([this, now] {
			Threading::SetThreadName("keepline");
			lineKeeper.Run(now, [this] { UpdateLine(); }, [] { spring_msecs(100).sleep(); });
		});
	});
}

void CNetProtocol::UpdateLine()
{
	// any call to clientNet->Send is unsafe while heartbeat thread exists, i.e. during loading
	std::lock_guard<spring::spinlock> lock(serverConnMutex);

	serverConnPtr->Update();
}

void CNetProtocol::Close(bool flush)
{
	std::lock_guard<spring::spinlock> lock(serverConnMutex);

	serverConnPtr->Close(flush);
}


// NOTE: has to use swap rather than assign because of Reset
void CNetProtocol::SetDemoRecorder(CDemoRecorder&& r) { std::swap(*demoRecordPtr, r); }
void CNetProtocol::ResetDemoRecorder() { SetDemoRecorder({}); }

unsigned int CNetProtocol::GetNumWaitingServerPackets() const { std::lock_guard<spring::spinlock> lock(serverConnMutex); return (serverConnPtr->GetPacketQueueSize()); }
unsigned int CNetProtocol::GetNumWaitingPingPackets() const { std::lock_guard<spring::spinlock> lock(serverConnMutex); return (serverConnPtr->GetNumQueuedPings()); }

