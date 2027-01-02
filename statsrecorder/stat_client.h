#pragma once

#include "dll_client.h"
#include "mission_hook.h"
#include "statsgate.h"
#include "text.h"
#include "statsgate.pb.h"

#include <glaze/glaze.hpp>
#include <glaze/toml.hpp>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace statsgate
{
	// MisnExport2 without default constructor to allow designated initializer
	struct MisnExport2 
	{
		PostTargetChangedCallback	m_pPostTargetChangedCallback = nullptr;
		PreGetInCallback			m_pPreGetInCallback = nullptr;
		PreOrdnanceHitCallback		m_pPreOrdnanceHitCallback = nullptr;
		PrePickupPowerupCallback	m_pPrePickupPowerupCallback = nullptr;
		PreSnipeCallback			m_pPreSnipeCallback = nullptr;
		ChatMessageSentCallback		m_pChatMessageSentCallback = nullptr;
		PostBulletInitCallback		m_pPostBulletInitCallback = nullptr;
		PreDamageCallback			m_pPreDamageCallback = nullptr;
		PostPickupPowerupCallback	m_pPostPickupPowerupCallback = nullptr;
		PreMagnetPushCallback		m_pPreMagnetPushCallback = nullptr;
		PreMagnetPushOrdnanceCallback m_pPreMagnetPushOrdnanceCallback = nullptr;
		PreExplosionJoltCallback	m_pPreExplosionJoltCallback = nullptr;
		PreCollisionCallback		m_pPreCollisionCallback = nullptr;
		PreBuildQueueCallback		m_pPreBuildQueueCallback = nullptr;
		PostBuildFinishCallback		m_pPostBuildFinishCallback = nullptr;
		PostBuildCancelCallback		m_pPostBuildCancelCallback = nullptr;

		// Make it convertable to stock this is stupid lol idk why you can't just cast
		// it has the same memory layout
		operator ::MisnExport2() const
		{
			static_assert(sizeof(MisnExport2) == sizeof(::MisnExport2), "update this struct to match ScriptUtils.h");
			::MisnExport2 e;
			std::memcpy(&e, this, sizeof(MisnExport2));
			return e;
		}
	};

	class stat_client
	{
	public:
		enum class type
		{
			freestanding, // injected dll to record autonomously
			hosted_dll,   // integration into DLL mission by map author
			hosted_lua    // integration into Lua mission by map author
		};

		enum class output_format : uint8_t
		{
			proto,
			json
		};

		stat_client(type t, std::atomic_flag* running_freestanding);
		~stat_client();
		static stat_client* client();

		// Freestanding client function
		void poll_mission_change();

		// Hosted client function
		startup_result start_hosted();

		void record_update();
		void record_object_killed(Handle DeadObjectHandle, Handle KillersHandle);
		void record_bullet_hit(Handle shooterHandle, Handle victimHandle, int ordnanceTeam, const char* pOrdnanceODF);
		void record_pickup_powerup(const int curWorld, Handle me, Handle powerupHandle);
		void record_snipe(const int curWorld, Handle shooterHandle, Handle victimHandle, int ordnanceTeam, const char* pOrdnanceODF);
		void record_bullet_init(Handle shooterHandle, const Matrix& ordnanceMat, const Vector& ordnanceVel, int ordnanceTeam, float ordnanceLifespan, const char* pOrdnanceODF);
		void record_damage(const int curWorld, Handle h, const char* pContext, const DAMAGE& dmg);
		void record_build_event(int curWorld, exu2::ProducerType producerType, Handle producer, int producerTeam, exu2::BuildEventType event, const char* buildItemOdf, Handle buildItem);
		void record_game_build_event(int curWorld, ::ProducerType producerType, Handle producer, int producerTeam, exu2::BuildEventType event, const char* item, Handle buildItem);
		void record_magnet_force(MagnetTarget type, Handle pusher, Handle owner, int team, const char* magnet_odf, Handle target, int target_team, const std::string& target_odf);
		void record_resource_state(UpdateTick* tick);
        void record_pool_planted(Handle h);

		void first_tick();
		void poll_tick(); // this function does polling and records handles before record_update()
		void last_tick();

		void save_checkpoint(); // adds everything recorded since the last checkpoint to the partial file
		bool save_recording();
		void recover_partials();
		std::filesystem::path partial_path() const;

		// MisnExport
        static void AddObject(Handle h);
		static void Update();
		static void PostRun();
		static EjectKillRetCodes ObjectKilled(Handle DeadObjectHandle, Handle KillersHandle);

		// MisnExport2
		static void BulletHit(Handle shooterHandle, Handle victimHandle, int ordnanceTeam, const char* pOrdnanceODF);
		static void PickupPowerup(const int curWorld, Handle me, Handle powerupHandle);
		// I'm not sure if PreSnipe is the best callback to use over the ObjectSniped callback in MisnExport,
		// but I think it might be more likely to give valid data since it's before the snipe actually happens.
		static PreSnipeReturnCodes PreSnipe(const int curWorld, Handle shooterHandle, Handle victimHandle, int ordnanceTeam, const char* pOrdnanceODF);
		static void BulletInit(Handle shooterHandle, const Matrix &ordnanceMat, const Vector &ordnanceVel, int ordnanceTeam, float ordnanceLifespan, const char* pOrdnanceODF);
		static void PreDamage(const int curWorld, Handle h, const char* pContext, DAMAGE& dmg);

		// MisnExport2 magnet callbacks, 2.0.207 and up
		static PreMagnetPushReturnCodes MagnetPush(const int curWorld, Handle pusherHandle, Handle targetHandle, Handle shooterHandle, int pusherTeam, const char* pPusherODF, Vector& deltaVel);
		static PreMagnetPushReturnCodes MagnetPushOrdnance(const int curWorld, Handle pusherHandle, Handle pusherShooter, Handle ordnanceShooter, int ordnanceTeam, const char* pPusherODF, const char* pOrdnanceODF, Vector& deltaVel);

		// MisnExport2 build callbacks, 2.0.210 and up
		static PreBuildReturnCodes BuildQueue(const int curWorld, ::ProducerType producerType, Handle hBuilder, int builderTeam, const char* pItemODF, Handle hUpgradeSource);
		static void BuildFinish(const int curWorld, ::ProducerType producerType, Handle hBuilder, int builderTeam, const char* pItemODF, Handle hBuiltItem, Handle hUpgradeSource);
		static void BuildCancel(const int curWorld, ::ProducerType producerType, Handle hBuilder, int builderTeam, const char* pItemODF, Handle hUpgradeSource);

		// Extra Utilities 2, used for build events before 2.0.210
		static void BuildEvent(int curWorld, exu2::ProducerType producerType, Handle producer, int producerTeam, exu2::BuildEventType event, const char* buildItemOdf, Handle buildItem);

	private:
		struct config
		{
			bool enable_recorder;
			std::string output_directory;
			output_format output_format;
		};

		friend struct glz::meta<stat_client::config>;

		static inline const config default_config {
			.enable_recorder = true,
			.output_directory = to_utf8((mod_folder / "stats").wstring()),
			.output_format = output_format::proto
		};

		static inline const std::filesystem::path config_path = mod_folder / "statsgate.toml";
		
		config client_config = default_config; // settings missing from the file keep their default
		const type client_type;
		std::atomic_flag* running_freestanding = nullptr; // for freestanding clients this will have a flag that controls the automatic hooks
		bool recording = false;

		ClientStatSession stat_session;
		std::string session_identifier; // will be a timestamp formatted like OBS recordings

		// The match is also saved to a partial file while it is being played, in case the game crashes
		static constexpr auto CHECKPOINT_INTERVAL = std::chrono::minutes(1);
		static inline const std::filesystem::path partial_folder = mod_folder / "partial";
		std::chrono::steady_clock::time_point last_checkpoint;
		int checkpoint_events = 0; // how many events are in the partial file
		std::unordered_set<uint64_t> checkpoint_players; // the players that are in the partial file
		bool checked_partials = false;
		int recovered_count = 0;

		static inline stat_client* current_instance = nullptr;
		mission_hook hooks;
		static MisnExport export_funcs;
		static MisnExport2 export2_funcs;

		std::unordered_set<std::string> ignored_odfs; // any event containing these odfs will be ignored

		std::unordered_map<uint64_t, PlayerInfo> player_list; // list of players that appeared in the session
		std::vector<Handle> current_tick_handles;
		// The last turn each weapon and target pair was pushed, used to group pushes into one event
		using MagnetGroup = std::tuple<MagnetTarget, Handle, Handle, std::string, Handle, std::string>;
		std::map<MagnetGroup, long> magnet_groups;
		std::unordered_set<Handle> open_constructor_builds; // constructors with a queued building that hasn't finished

		struct pool_counts
		{
			uint32_t total = 0; // including upgraded ones
			uint32_t upgraded = 0;
		};

		// Helper functions
		static void register_instance(stat_client* self);
		void register_commands();
		void write_default_config();
		void register_config();
		uint64_t s64_from_h(Handle h);
		std::string get_odf(Handle h);
		std::optional<uint64_t> is_player(Handle h);
		std::pair<pool_counts, pool_counts> count_pools(); // team 1 and team 2
		ScrapStatus get_scrap_status(int teamnum, const pool_counts& pools);
		std::string get_gameobj_class(Handle h);
        statsgate::Quat get_obj_orientation(Handle h);
	};
}

template <>
struct glz::meta<statsgate::stat_client::output_format>
{
	using enum statsgate::stat_client::output_format;
	static constexpr auto value = enumerate("proto", proto, "json", json);
};
