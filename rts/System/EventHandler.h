/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef EVENT_HANDLER_H
#define EVENT_HANDLER_H

#include <string>
#include <vector>

#include "System/EventClient.h"

class CFeature;
class CProjectile;
class CUnit;
struct CExplosionParams;
namespace NanoParticles { struct Event; }
class CWeapon;
struct Command;
struct BuildInfo;
class LuaMaterial;
struct WeaponDef;
namespace KT1::SimHookCalls { // KT1 hook: SimHooks (defined in Game/KT1/Host/SimHooks.cpp)
	void UnitDeleted(const CUnit* unit);
	bool Explosion(int weaponDefID, const WeaponDef* weaponDef, const CExplosionParams& params);
	void ProjectileCreated(const CProjectile* projectile);
	void ProjectileDestroyed(const CProjectile* projectile);
	void UnitDestroyed(const CUnit* unit, const CUnit* attacker, int weaponDefID);
	void UnitDamaged(const CUnit* unit, const CUnit* attacker, float damage, int weaponDefID, int projectileID, bool paralyzer);
	void UnitGiven(const CUnit* unit, int oldTeam, int newTeam);
}

class CEventHandler
{
	public:
		CEventHandler();

		void ResetState();
		void SetupEvents();

		void AddClient(CEventClient* ec);
		void RemoveClient(CEventClient* ec);
		bool HasClient(CEventClient* ec) const {
			return (std::find(handles.begin(), handles.end(), ec) != handles.end());
		}

		bool InsertEvent(CEventClient* ec, const std::string& ciName);
		bool RemoveEvent(CEventClient* ec, const std::string& ciName);

		void GetEventList(std::vector<std::string>& list) const;

		bool IsKnown(const std::string& ciName) const;
		bool IsManaged(const std::string& ciName) const;
		bool IsUnsynced(const std::string& ciName) const;
		bool IsController(const std::string& ciName) const;
		/// Lets the nano particle effect skip building batches nobody listens to.
		bool HasNanoParticleUpdateClients() const { return !listNanoParticleUpdate.empty(); }


	public:
		/**
		 * @name Synced_events
		 * @{
		 */
		void Load(IArchive* archive);

		void GamePreload();
		void GameStart();
		void GameLoaded();
		void GameOver(const std::vector<unsigned char>& winningAllyTeams);
		void GamePaused(int playerID, bool paused);
		void GameFrame(int gameFrame);
		void GameFramePost(int gameFrame);
		void GameID(const unsigned char* gameID, unsigned int numBytes);

		void TeamDied(int teamID);
		void TeamChanged(int teamID);
		bool ResourceExcess(const std::map <int, SResourcePack>& excess);

		void PlayerChanged(int playerID);
		void PlayerAdded(int playerID);
		void PlayerRemoved(int playerID, int reason);

		void UnitCreated(const CUnit* unit, const CUnit* builder);
		void UnitFinished(const CUnit* unit);
		void UnitReverseBuilt(const CUnit* unit);
		void UnitConstructionDecayed(const CUnit* unit, float timeSinceLastBuild, float iterationPeriod, float part);
		void UnitFromFactory(const CUnit* unit, const CUnit* factory, bool userOrders);
		void UnitDestroyed(const CUnit* unit, const CUnit* attacker, int weaponDefID);
		void UnitTaken(const CUnit* unit, int oldTeam, int newTeam);
		void UnitGiven(const CUnit* unit, int oldTeam, int newTeam);


		//FIXME no events
		void RenderUnitPreCreated(const CUnit* unit);
		void RenderUnitCreated(const CUnit* unit, int cloaked);
		void RenderUnitDestroyed(const CUnit* unit);
		void RenderFeaturePreCreated(const CFeature* feature);
		void RenderFeatureCreated(const CFeature* feature);
		void RenderFeatureDestroyed(const CFeature* feature);
		void RenderProjectileCreated(const CProjectile* proj);
		void RenderProjectileDestroyed(const CProjectile* proj);

		void UnitIdle(const CUnit* unit);
		void UnitCommand(const CUnit* unit, const Command& command, int playerNum, bool fromSynced, bool fromLua);
		void UnitCmdDone(const CUnit* unit, const Command& command                                              );
		void UnitDamaged(
			const CUnit* unit,
			const CUnit* attacker,
			float damage,
			int weaponDefID,
			int projectileID,
			bool paralyzer);
		void UnitStunned(const CUnit* unit, bool stunned);
		void UnitExperience(const CUnit* unit, float oldExperience);
		void UnitHarvestStorageFull(const CUnit* unit);

		void UnitSelfDestructStarted(const CUnit* unit, float remainingSeconds);
		void UnitSelfDestructCancelled(const CUnit* unit, float remainingSeconds);

		void UnitSeismicPing(const CUnit* unit, int allyTeam,
		                     const float3& pos, float strength);
		void UnitEnteredRadar(const CUnit* unit, int allyTeam);
		void UnitEnteredLos(const CUnit* unit, int allyTeam);
		void UnitLeftRadar(const CUnit* unit, int allyTeam);
		void UnitLeftLos(const CUnit* unit, int allyTeam);

		void UnitEnteredUnderwater(const CUnit* unit);
		void UnitEnteredWater(const CUnit* unit);
		void UnitEnteredAir(const CUnit* unit);
		void UnitLeftUnderwater(const CUnit* unit);
		void UnitLeftWater(const CUnit* unit);
		void UnitLeftAir(const CUnit* unit);

		void UnitLoaded(const CUnit* unit, const CUnit* transport);
		void UnitUnloaded(const CUnit* unit, const CUnit* transport);

		void UnitCloaked(const CUnit* unit);
		void UnitDecloaked(const CUnit* unit);

		bool UnitUnitCollision(const CUnit* collider, const CUnit* collidee);
		bool UnitFeatureCollision(const CUnit* collider, const CFeature* collidee);
		void UnitMoved(const CUnit* unit);
		void UnitMoveFailed(const CUnit* unit);
		void UnitArrivedAtGoal(const CUnit* unit);

		void FeatureCreated(const CFeature* feature);
		void FeatureDestroyed(const CFeature* feature);
		void FeatureDamaged(
			const CFeature* feature,
			const CUnit* attacker,
			float damage,
			int weaponDefID,
			int projectileID);
		void FeatureMoved(const CFeature* feature, const float3& oldpos);

		void ProjectileCreated(const CProjectile* proj, int allyTeam);
		void ProjectileDestroyed(const CProjectile* proj, int allyTeam);

		bool Explosion(int weaponDefID, const WeaponDef* weaponDef, const CExplosionParams& params);

		void StockpileChanged(const CUnit* unit,
		                      const CWeapon* weapon, int oldCount);

		bool CommandFallback(const CUnit* unit, const Command& cmd);
		bool AllowCommand(const CUnit* unit, const Command& cmd, int playerNum, bool fromSynced, bool fromLua);

		std::pair <bool, bool> AllowUnitCreation(const UnitDef* unitDef, const CUnit* builder, const BuildInfo* buildInfo);
		bool AllowUnitTransfer(const CUnit* unit, int newTeam, bool capture);
		bool AllowUnitBuildStep(const CUnit* builder, const CUnit* unit, float part);
		bool AllowUnitCaptureStep(const CUnit* builder, const CUnit* unit, float part);
		bool AllowUnitTransport(const CUnit* transporter, const CUnit* transportee);
		bool AllowUnitTransportLoad(const CUnit* transporter, const CUnit* transportee, const float3& loadPos, bool allowed);
		bool AllowUnitTransportUnload(const CUnit* transporter, const CUnit* transportee, const float3& unloadPos, bool allowed);
		bool AllowUnitCloak(const CUnit* unit, const CUnit* enemy);
		bool AllowUnitDecloak(const CUnit* unit, const CSolidObject* object, const CWeapon* weapon);
		bool AllowUnitKamikaze(const CUnit* unit, const CUnit* target, bool allowed);
		bool AllowFeatureCreation(const FeatureDef* featureDef, int allyTeamID, const float3& pos);
		bool AllowFeatureBuildStep(const CUnit* builder, const CFeature* feature, float part);
		bool AllowResourceLevel(int teamID, const string& type, float level);
		bool AllowResourceTransfer(int oldTeam, int newTeam, const char* type, float amount);
		bool AllowDirectUnitControl(int playerID, const CUnit* unit);
		bool AllowBuilderHoldFire(const CUnit* unit, int action);
		bool AllowStartPosition(int playerID, int teamID, unsigned char readyState, const float3& clampedPos, const float3& rawPickPos);

		bool TerraformComplete(const CUnit* unit, const CUnit* build);
		bool MoveCtrlNotify(const CUnit* unit, int data);

		int AllowWeaponTargetCheck(unsigned int attackerID, unsigned int attackerWeaponNum, unsigned int attackerWeaponDefID);
		bool AllowWeaponTarget(
			unsigned int attackerID,
			unsigned int targetID,
			unsigned int attackerWeaponNum,
			unsigned int attackerWeaponDefID,
			float* targetPriority
		);
		bool AllowWeaponInterceptTarget(const CUnit* interceptorUnit, const CWeapon* interceptorWeapon, const CProjectile* interceptorTarget);

		bool UnitPreDamaged(
			const CUnit* unit,
			const CUnit* attacker,
			float damage,
			int weaponDefID,
			int projectileID,
			bool paralyzer,
			float* newDamage,
			float* impulseMult
		);

		bool FeaturePreDamaged(
			const CFeature* feature,
			const CUnit* attacker,
			float damage,
			int weaponDefID,
			int projectileID,
			float* newDamage,
			float* impulseMult
		);

		bool ShieldPreDamaged(
			const CProjectile* projectile,
			const CWeapon* shieldEmitter,
			const CUnit* shieldCarrier,
			bool bounceProjectile,
			const CWeapon* beamEmitter,
			const CUnit* beamCarrier,
			const float3& startPos,
			const float3& hitPos
		);

		bool SyncedActionFallback(const string& line, int playerID);
		/// @}

	public:
		/**
		 * @name Unsynced_events
		 * @{
		 */
		void Save(zipFile archive);

		void UnsyncedHeightMapUpdate(const SRectangle& rect);
		void Update();
		void UpdateTimeOffset(float& timeOffset, float drawSimRatio, float& presentedUpdateSecs);
		void NanoParticleUpdate(const std::vector<NanoParticles::Event>& events);

		void KeyBindingsChanged();
		bool KeyMapChanged();
		bool KeyPress(int keyCode, int scanCode, bool isRepeat);
		bool KeyRelease(int keyCode, int scanCode);
		bool TextInput(const std::string& utf8);
		bool TextEditing(const std::string& utf8, unsigned int start, unsigned int length);
		bool MouseMove(int x, int y, int dx, int dy, int button);
		bool MousePress(int x, int y, int button);
		void MouseRelease(int x, int y, int button);
		bool MouseWheel(bool up, float value);
		bool IsAbove(int x, int y);

		std::string GetTooltip(int x, int y);

		void DefaultCommand(const CUnit* unit, const CFeature* feature, int& cmd);

		void ActiveCommandChanged(const SCommandDescription *cmdDesc);
		void CameraRotationChanged(const float3& rot);
		void CameraPositionChanged(const float3& pos);
		void MiniMapRotationChanged(const float newRot, const float oldRot);
		void MiniMapStateChanged(const bool isMinimized, const bool isMaximized, const bool isSlaved);
		void MiniMapGeometryChanged(const int2 newPos, const int2 newDim, const int2 oldPos, const int2 oldDim);
		bool CommandNotify(const Command& cmd);
		bool AllowQuit();

		bool AddConsoleLine(const std::string& msg, const std::string& section, int level);

		void LastMessagePosition(const float3& pos);

		bool GroupChanged(int groupID);

		void FontsChanged();
		bool GameSetup(const std::string& state, bool& ready,
		               const std::vector< std::pair<int, std::string> >& playerStates);
		void DownloadQueued(int ID, const string& archiveName, const string& archiveType);
		void DownloadStarted(int ID);
		void DownloadFinished(int ID);
		void DownloadFailed(int ID, int errorID);
		void DownloadProgress(int ID, long downloaded, long total);

		std::string WorldTooltip(const CUnit* unit,
		                         const CFeature* feature,
		                         const float3* groundPos);

		bool MapDrawCmd(int playerID, int type,
		                const float3* pos0,
		                const float3* pos1,
		                const std::string* label);

		void SunChanged();

		void ViewResize();
		void SupComZoomLevelChanged(int newLevel, int oldLevel);

		// see the DRAW_CALLIN macro for implementations
		void DrawGenesis();
		void DrawWorld();
		void DrawWorldPreUnit();
		void DrawPreDecals();
		void DrawWorldPreParticles(bool drawAboveWater, bool drawBelowWater, bool drawReflection, bool drawRefraction);
		void DrawWaterPost();
		void DrawWorldShadow();
		void DrawShadowPassTransparent();
		void DrawWorldReflection();
		void DrawWorldRefraction();
		void DrawGroundPreForward();
		void DrawGroundPostForward();
		void DrawGroundPreDeferred();
		void DrawGroundDeferred();
		void DrawGroundPostDeferred();
		void DrawUnitsPostDeferred();
		void DrawFeaturesPostDeferred();
		void DrawScreenPost();
		void DrawScreenEffects();
		void DrawScreen();
		void DrawInMiniMap();
		void DrawInMiniMapBackground();

		bool DrawUnit(const CUnit* unit);
		bool DrawFeature(const CFeature* feature);
		bool DrawShield(const CUnit* unit, const CWeapon* weapon);
		bool DrawProjectile(const CProjectile* projectile);
		bool DrawMaterial(const LuaMaterial* material);
		bool DrawSceneDisplay();

		void DrawOpaqueUnitsLua(bool deferredPass, bool drawReflection, bool drawRefraction);
		void DrawOpaqueFeaturesLua(bool deferredPass, bool drawReflection, bool drawRefraction);
		void DrawAlphaUnitsLua(bool drawReflection, bool drawRefraction);
		void DrawAlphaFeaturesLua(bool drawReflection, bool drawRefraction);
		void DrawShadowUnitsLua();
		void DrawShadowFeaturesLua();

		void DrawBuildSquare(int unitDefID, int x, int z, int facing, const std::vector<uint8_t>& statuses);

		/// @brief this UNSYNCED event is generated every GameServer::gameProgressFrameInterval
		/// it skips network queuing and caching and can be used to calculate the current catchup
		/// percentage when reconnecting to a running game
		void GameProgress(int gameFrame);

		void CollectGarbage(bool forced);
		void DbgTimingInfo(DbgTimingInfoType type, const spring_time start, const spring_time end);
		void Pong(uint8_t pingTag, const spring_time pktSendTime, const spring_time pktRecvTime);
		void MetalMapChanged(const int x, const int z);
		/// @}

	private:
		typedef std::vector<CEventClient*> EventClientList;

		enum EventPropertyBits {
			MANAGED_BIT  = (1 << 0), // managed by eventHandler
			UNSYNCED_BIT = (1 << 1), // delivers unsynced information
			CONTROL_BIT  = (1 << 2)  // controls synced information
		};

		class EventInfo {
			public:
				EventInfo() : list(NULL), propBits(0) {}
				EventInfo(const std::string& _name, EventClientList* _list, int _bits)
				: name(_name), list(_list), propBits(_bits) {}
				~EventInfo() {}

				inline const std::string& GetName() const { return name; }
				inline EventClientList* GetList() const { return list; }
				inline int GetPropBits() const { return propBits; }
				inline bool HasPropBit(int bit) const { return propBits & bit; }

			private:
				std::string name;
				EventClientList* list;
				int propBits;
		};

		typedef std::pair<std::string, EventInfo> EventPair;
		typedef std::vector<EventPair> EventMap;

	private:
		void SetupEvent(const std::string& ciName,
		                EventClientList* list, int props);
		void ListInsert(EventClientList& ciList, CEventClient* ec);
		void ListRemove(EventClientList& ciList, CEventClient* ec);

	private:
		CEventClient* mouseOwner;

	private:
		EventMap eventMap;

		EventClientList handles;

	#define SETUP_EVENT(name, props) EventClientList list ## name;
	#define SETUP_UNMANAGED_EVENT(name, props)
		#include "Events.def"
	#undef SETUP_EVENT
	#undef SETUP_UNMANAGED_EVENT
};


extern CEventHandler eventHandler;

#endif /* EVENT_HANDLER_H */
