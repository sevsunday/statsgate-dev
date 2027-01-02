#include "stat_client.h"

#include "ScriptUtils.h"
#include "thread_guard.h"
#include "command.h"
#include "crash_log.h"
#include "dll_client.h"
#include "session_file.h"
#include "text.h"

#include <ExtraUtils.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <google/protobuf/stubs/common.h>
#include <google/protobuf/util/time_util.h>
#include <google/protobuf/util/json_util.h>

#include <Windows.h>

#define CONST const // FK OFF MICROSOFT
#include <commctrl.h>
#undef CONST

#ifdef GetCurrentTime
#undef GetCurrentTime // this interferes with protobuf
#endif

#include <chrono>
#include <cmath>
#include <filesystem>

//#define TRACY_ENABLE
//#define TRACY_ON_DEMAND
//#include <tracy/tracy/Tracy.hpp>

namespace statsgate
{
	MisnExport stat_client::export_funcs {
        .AddObject = stat_client::AddObject,
		.Update = stat_client::Update, 
		.PostRun = stat_client::PostRun,
		.ObjectKilled = stat_client::ObjectKilled
	};

	MisnExport2 stat_client::export2_funcs {
		.m_pPreOrdnanceHitCallback = stat_client::BulletHit,
		.m_pPreSnipeCallback = stat_client::PreSnipe,
		.m_pPostBulletInitCallback = stat_client::BulletInit,
		.m_pPreDamageCallback = stat_client::PreDamage,
		.m_pPostPickupPowerupCallback = stat_client::PickupPowerup,
		.m_pPreMagnetPushCallback = stat_client::MagnetPush,
		.m_pPreMagnetPushOrdnanceCallback = stat_client::MagnetPushOrdnance,
		.m_pPreBuildQueueCallback = stat_client::BuildQueue,
		.m_pPostBuildFinishCallback = stat_client::BuildFinish,
		.m_pPostBuildCancelCallback = stat_client::BuildCancel,
	};

    void stat_client::AddObject(Handle h)
    {
        client()->record_pool_planted(h);
        client()->hooks.get_mission().AddObject(h);
    }

	void stat_client::Update()
	{
		{
			//ZoneScopedN("stat_client::Update")
			crash_log log;
			client()->poll_tick();
			client()->record_update();
		}
		{
			//ZoneScopedN("Strategy02::Update")
			client()->hooks.get_mission().Update();
		}
	}

	void stat_client::PostRun()
	{
		if (client()->recording)
		{
			client()->save_checkpoint(); // everything is on disk before the result box opens
			client()->last_tick();
		}
		client()->hooks.get_mission().PostRun();
	}

	EjectKillRetCodes stat_client::ObjectKilled(Handle DeadObjectHandle, Handle KillersHandle)
	{
		client()->record_object_killed(DeadObjectHandle, KillersHandle);
		return client()->hooks.get_mission().ObjectKilled(DeadObjectHandle, KillersHandle);
	}

	void stat_client::BulletHit(Handle shooterHandle, Handle victimHandle, int ordnanceTeam, const char* pOrdnanceODF)
	{
		client()->record_bullet_hit(shooterHandle, victimHandle, ordnanceTeam, pOrdnanceODF);
		if (auto* cb = client()->hooks.get_mission2().m_pPreOrdnanceHitCallback)
			cb(shooterHandle, victimHandle, ordnanceTeam, pOrdnanceODF);
	}

	void stat_client::PickupPowerup(const int curWorld, Handle me, Handle powerupHandle)
	{
		client()->record_pickup_powerup(curWorld, me, powerupHandle);
		if (auto* cb = client()->hooks.get_mission2().m_pPostPickupPowerupCallback)
			return cb(curWorld, me, powerupHandle);
	}

	PreSnipeReturnCodes stat_client::PreSnipe(const int curWorld, Handle shooterHandle, Handle victimHandle, int ordnanceTeam, const char* pOrdnanceODF)
	{
		client()->record_snipe(curWorld, shooterHandle, victimHandle, ordnanceTeam, pOrdnanceODF);
		if (auto* cb = client()->hooks.get_mission2().m_pPreSnipeCallback)
			return cb(curWorld, shooterHandle, victimHandle, ordnanceTeam, pOrdnanceODF);
		return PRESNIPE_KILLPILOT; // appears to be the default if no callback is registered, no resyncs so far
	}

	void stat_client::BulletInit(Handle shooterHandle, const Matrix& ordnanceMat, const Vector& ordnanceVel,
		int ordnanceTeam, float ordnanceLifespan, const char* pOrdnanceODF)
	{
		client()->record_bullet_init(shooterHandle, ordnanceMat, ordnanceVel, ordnanceTeam, ordnanceLifespan, pOrdnanceODF);
		if (auto* cb = client()->hooks.get_mission2().m_pPostBulletInitCallback)
			cb(shooterHandle, ordnanceMat, ordnanceVel, ordnanceTeam, ordnanceLifespan, pOrdnanceODF);
	}

	void stat_client::PreDamage(const int curWorld, Handle h, const char* pContext, DAMAGE& dmg)
	{
		client()->record_damage(curWorld, h, pContext, dmg);
		if (auto* cb = client()->hooks.get_mission2().m_pPreDamageCallback)
			cb(curWorld, h, pContext, dmg);
	}

	PreMagnetPushReturnCodes stat_client::MagnetPush(const int curWorld, Handle pusherHandle, Handle targetHandle, Handle shooterHandle, int pusherTeam, const char* pPusherODF, Vector& deltaVel)
	{
		PreMagnetPushReturnCodes result = PREMAGNETPUSH_ALLOW;
		if (auto* cb = client()->hooks.get_mission2().m_pPreMagnetPushCallback)
			result = cb(curWorld, pusherHandle, targetHandle, shooterHandle, pusherTeam, pPusherODF, deltaVel);
		if (curWorld == 0 && result != PREMAGNETPUSH_DENY)
			client()->record_magnet_force(MAGNET_TARGET_GAME_OBJECT, pusherHandle, shooterHandle, pusherTeam, pPusherODF,
				targetHandle, GetTeamNum(targetHandle), client()->get_odf(targetHandle));
		return result;
	}

	PreMagnetPushReturnCodes stat_client::MagnetPushOrdnance(const int curWorld, Handle pusherHandle, Handle pusherShooter, Handle ordnanceShooter, int ordnanceTeam, const char* pPusherODF, const char* pOrdnanceODF, Vector& deltaVel)
	{
		PreMagnetPushReturnCodes result = PREMAGNETPUSH_ALLOW;
		if (auto* cb = client()->hooks.get_mission2().m_pPreMagnetPushOrdnanceCallback)
			result = cb(curWorld, pusherHandle, pusherShooter, ordnanceShooter, ordnanceTeam, pPusherODF, pOrdnanceODF, deltaVel);
		if (curWorld == 0 && result != PREMAGNETPUSH_DENY)
		{
			// Mines have their own handle, Sonic Wave only has its shooter
			const int team = GetTeamNum(pusherHandle ? pusherHandle : pusherShooter);
			client()->record_magnet_force(MAGNET_TARGET_ORDNANCE, pusherHandle, pusherShooter, team, pPusherODF,
				ordnanceShooter, ordnanceTeam, pOrdnanceODF ? pOrdnanceODF : "");
		}
		return result;
	}

	PreBuildReturnCodes stat_client::BuildQueue(const int curWorld, ::ProducerType producerType, Handle hBuilder, int builderTeam, const char* pItemODF, Handle hUpgradeSource)
	{
		PreBuildReturnCodes result = PREBUILD_ALLOW;
		if (auto* cb = client()->hooks.get_mission2().m_pPreBuildQueueCallback)
			result = cb(curWorld, producerType, hBuilder, builderTeam, pItemODF, hUpgradeSource);
		if (result != PREBUILD_DENY) // the mission can refuse a build, then it never happens
			client()->record_game_build_event(curWorld, producerType, hBuilder, builderTeam, exu2::BuildEventType::QUEUE, pItemODF, 0);
		return result;
	}

	void stat_client::BuildFinish(const int curWorld, ::ProducerType producerType, Handle hBuilder, int builderTeam, const char* pItemODF, Handle hBuiltItem, Handle hUpgradeSource)
	{
		client()->record_game_build_event(curWorld, producerType, hBuilder, builderTeam, exu2::BuildEventType::BUILD, pItemODF, hBuiltItem);
		if (auto* cb = client()->hooks.get_mission2().m_pPostBuildFinishCallback)
			cb(curWorld, producerType, hBuilder, builderTeam, pItemODF, hBuiltItem, hUpgradeSource);
	}

	void stat_client::BuildCancel(const int curWorld, ::ProducerType producerType, Handle hBuilder, int builderTeam, const char* pItemODF, Handle hUpgradeSource)
	{
		client()->record_game_build_event(curWorld, producerType, hBuilder, builderTeam, exu2::BuildEventType::CANCEL, pItemODF, 0);
		if (auto* cb = client()->hooks.get_mission2().m_pPostBuildCancelCallback)
			cb(curWorld, producerType, hBuilder, builderTeam, pItemODF, hUpgradeSource);
	}

	void stat_client::BuildEvent(int curWorld, exu2::ProducerType producerType, Handle producer, int producerTeam, exu2::BuildEventType event, const char* buildItemOdf, Handle buildItem)
	{
		client()->record_build_event(curWorld, producerType, producer, producerTeam, event, buildItemOdf, buildItem);
	}

	stat_client::stat_client(type t, std::atomic_flag* running_freestanding)
		: client_type(t), running_freestanding(running_freestanding), hooks(export_funcs, export2_funcs)
	{
		exu2::VerifyVersion();
		// Functions are normally looked up the first time they are called, which can hang while other threads are suspended
		__HrLoadAllImportsForDll("ExtraUtilities2.dll");
		register_instance(this);
		{
			thread_guard guard; // the game could be using its console at the same time
			register_commands();
		}
		register_config();

		try
		{
			std::filesystem::create_directories(mod_folder);
			std::filesystem::create_directories(mod_folder / "stats");
		}
		catch (const std::filesystem::filesystem_error& e)
		{
            exu2::PrintConsoleMessage("[statsgate] WARNING: failed to create mod directories {}", e.what());
		}

        // This fixes the bug where ObjectDestroyed callbacks for ai units do not trigger unless
        // the map author calls this function, this might get fixed in a future beta build.
        // Update: disabled temporarily until we find a better solution
        // WantBotKillMessages();

		// The launcher waits for one of these before it tells the player that the recorder is ready
		const wchar_t* status = client_config.enable_recorder ? L"statsgate-ready" : L"statsgate-disabled";
		if (HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, status))
		{
			SetEvent(event);
			CloseHandle(event);
		}
	}

	stat_client::~stat_client()
	{
		hooks.restore();
		thread_guard guard;
		exu2::IFace_DeleteItem("stats");
	}

	stat_client* stat_client::client()
	{
		return current_instance;
	}

	void stat_client::poll_mission_change()
	{
		if (client_type != type::freestanding) [[unlikely]]
			throw stat_exception("Automatic mission hooking isn't supported on hosted clients");

		if (client_config.enable_recorder == false)
			return;

		recover_partials();
		hooks.update();
	}

	startup_result stat_client::start_hosted()
	{
		if (client_type != type::hosted_dll &&
			client_type != type::hosted_lua) [[unlikely]]
            return startup_result::failed_internal_error;

		if (client_config.enable_recorder == false)
			return startup_result::failed_user_disabled;

		recover_partials();
		hooks.apply_hooks();

        return startup_result::success;
	}

	void stat_client::record_update()
	{
		if (!recording)
		{
			switch (client_type)
			{
				case type::freestanding:
				{
					if (running_freestanding->test(std::memory_order::acquire) == false)
						break;
					[[fallthrough]];
				}
				case type::hosted_dll:
				case type::hosted_lua:
				{
					first_tick();
					recording = true;
				}
			}
		}

		auto* tick = stat_session.add_event_stream()->mutable_update_tick();
		long cur_turn = GetLockstepTurn();
		tick->set_tick(cur_turn);

		// It's easier to just scan every team slot to see if a player is innit
		for (int teamnum = 1; teamnum <= 10; teamnum++)
		{
			uint64_t steamid = exu2::GetSteam64(teamnum);
			if (!steamid)
				continue;

			if (!player_list.contains(steamid))
			{
				PlayerInfo info;
				info.set_steam64(steamid);
				info.set_teamnum(teamnum);
				info.set_nickname(clean_text(GetPlayerName(GetPlayerHandle(teamnum))));
				player_list.emplace(steamid, info);
			}

			auto* player = tick->add_players();
			player->set_player(exu2::GetSteam64(teamnum));
			Handle h = GetPlayerHandle(teamnum); // teamnum should be guaranteed to be a player at this point

			Vector pos = GetPosition(h);
			Vec3 message_pos;
			message_pos.set_x(pos.x);
			message_pos.set_y(pos.y);
			message_pos.set_z(pos.z);
			*player->mutable_position() = message_pos;

			Vector veloc = GetVelocity(h);
			player->set_speed(std::hypot(veloc.x, veloc.y, veloc.z));

			// I didn't realize these were integers but it's probably better to process this data as float
			player->set_health(static_cast<float>(GetCurHealth(h)));
			player->set_ammo(static_cast<float>(GetCurAmmo(h)));
			player->set_odf(get_odf(h));

			player->set_has_target(GetUserTarget(teamnum) ? true : false);
		}

		record_resource_state(tick);

		stat_session.mutable_header()->set_last_tick(cur_turn);

		if (std::chrono::steady_clock::now() - last_checkpoint >= CHECKPOINT_INTERVAL)
			save_checkpoint();
	}

	void stat_client::record_object_killed(Handle DeadObjectHandle, Handle KillersHandle)
	{
		auto* unit = stat_session.add_event_stream()->mutable_unit_destroyed();
		unit->set_tick(GetLockstepTurn());

		int killer_team = GetTeamNum(KillersHandle);
		std::string killer_odf = get_odf(KillersHandle);
		std::string victim_odf = get_odf(DeadObjectHandle);

		if (ignored_odfs.contains(killer_odf) || ignored_odfs.contains(victim_odf))
			return;

		// This filters out pod/crate pickups, flame mine impacts and other misc things we shouldn't be recording
		if (killer_team == 0 && killer_odf.empty())
			return;

		if (auto killer = is_player(KillersHandle))
			unit->set_killer(*killer);
		unit->set_killer_team(killer_team);
		unit->set_killer_odf(std::move(killer_odf));
        unit->set_killer_handle(KillersHandle);

		if (auto victim = is_player(DeadObjectHandle))
			unit->set_victim(*victim);
		unit->set_victim_team(GetTeamNum(DeadObjectHandle));
		unit->set_victim_odf(std::move(victim_odf));
        unit->set_victim_handle(DeadObjectHandle);
	}

	void stat_client::record_bullet_hit(Handle shooterHandle, Handle victimHandle, [[maybe_unused]] int ordnanceTeam, const char* pOrdnanceODF)
	{
		// Record all hits from player fired ordnance, todo for replays: record all hits even AI
		auto shooter = is_player(shooterHandle);
		auto victim = is_player(victimHandle);
		if (!shooter)
			return;

		auto* hit = stat_session.add_event_stream()->mutable_bullet_hit();

		hit->set_tick(GetLockstepTurn());

		if (shooter)
			hit->set_shooter(*shooter);

		hit->set_ordnance_odf(clean_text(pOrdnanceODF));

		if (victim)
			hit->set_victim(*victim);

		hit->set_victim_odf(get_odf(victimHandle));
		hit->set_shooter_odf(get_odf(shooterHandle));

		Vector sp = GetPosition(shooterHandle);
		Vector vp = GetPosition(victimHandle);
		hit->set_distance_to_target(std::hypot(vp.x - sp.x, vp.y - sp.y, vp.z - sp.z));
	}

	void stat_client::record_pickup_powerup(const int curWorld, Handle me, Handle powerupHandle)
	{
		// This callback is triggered on visual worlds for some reason and sends duplicate events
		if (curWorld != 0)
			return;

		auto* pickup = stat_session.add_event_stream()->mutable_pickup_powerup();

		pickup->set_tick(GetLockstepTurn());

		if (auto p = is_player(me))
			pickup->set_picker(*p);
		pickup->set_picker_team(GetTeamNum(me));
		pickup->set_picker_odf(get_odf(me));

		pickup->set_powerup_team(GetTeamNum(powerupHandle));
		pickup->set_powerup_odf(get_odf(powerupHandle));
	}

	void stat_client::record_snipe(const int curWorld, Handle shooterHandle, Handle victimHandle, [[maybe_unused]] int ordnanceTeam, [[maybe_unused]] const char* pOrdnanceODF)
	{
		if (curWorld != 0)
			return;

		auto* snipe = stat_session.add_event_stream()->mutable_unit_sniped();

		snipe->set_tick(GetLockstepTurn());
		
		if (auto p = is_player(shooterHandle))
			snipe->set_shooter(*p);
		snipe->set_shooter_team(GetTeamNum(shooterHandle));
		snipe->set_shooter_odf(get_odf(shooterHandle));

		if (auto p = is_player(victimHandle))
			snipe->set_victim(*p);
		snipe->set_victim_team(GetTeamNum(victimHandle));
		snipe->set_victim_odf(get_odf(victimHandle));
	}

	void stat_client::record_bullet_init(Handle shooterHandle, [[maybe_unused]] const Matrix& ordnanceMat,
            [[maybe_unused]] const Vector& ordnanceVel, [[maybe_unused]] int ordnanceTeam, [[maybe_unused]] float ordnanceLifespan, const char* pOrdnanceODF)
	{
		if (!is_player(shooterHandle))
			return;

		auto* init = stat_session.add_event_stream()->mutable_bullet_init();
		init->set_tick(GetLockstepTurn());
		init->set_shooter(s64_from_h(shooterHandle));
		init->set_ordnance_odf(clean_text(pOrdnanceODF));
	}

	void stat_client::record_damage(const int curWorld, Handle h, const char* pContext, const DAMAGE& dmg)
	{
		if (curWorld != 0)
			return;

		// Many events for collisions are fired off which do not provide any meaningful data
		if (dmg.damageType == DAMAGE_TYPE_COLLISION)
			return;

		// Unless there's evidence this is important we should ignore it
		if (dmg.damageType == DAMAGE_TYPE_UNKNOWN)
			return;

		long current_tick = GetLockstepTurn();

		auto* damage = stat_session.add_event_stream()->mutable_damage_dealt();
		damage->set_tick(current_tick);

		if (auto shooter = is_player(dmg.owner))
			damage->set_shooter(*shooter);

		damage->set_shooter_team(GetTeamNum(dmg.owner));
		damage->set_shooter_odf(get_odf(dmg.owner));
        damage->set_shooter_handle(dmg.owner);

		if (auto victim = is_player(h))
			damage->set_victim(*victim);

		damage->set_victim_team(GetTeamNum(h));
		damage->set_victim_odf(get_odf(h));
        damage->set_victim_handle(h);

		if (pContext) // pContext can be null if the damage is water and some other weird stuff
			damage->set_ordnance_odf(clean_text(pContext));
		damage->set_amount(dmg.value);
	}

	// Todo put this somewhere else idek
	template <typename ProtoEnum, typename ExuEnum>
	ProtoEnum translate_enum(ExuEnum e)
	{
		return static_cast<ProtoEnum>(std::to_underlying(e) + 1); // this is dumb I can't wait for reflection
	}

	void stat_client::record_build_event(int curWorld, exu2::ProducerType producerType, [[maybe_unused]] Handle producer, int producerTeam, exu2::BuildEventType event, const char* buildItemOdf, Handle buildItem)
	{
		// SUPER UNTESTED, there are duplicate events if multiworld is not 0, only applicable in multiplayer.
		// I have no idea what happens if you modify the items in this callback when world isn't 0.
		if (curWorld != 0)
			return;

		auto* build_event = stat_session.add_event_stream()->mutable_build_event();

		build_event->set_tick(GetLockstepTurn());
		build_event->set_type(translate_enum<statsgate::BuildEventType>(event));
		build_event->set_producer(translate_enum<statsgate::ProducerType>(producerType));
		build_event->set_teamnum(producerTeam);
		build_event->set_build_odf(clean_text(buildItemOdf));
		if (IsAround(buildItem))
		{
			statsgate::Vec3 message_pos;
			Vector pos = GetPosition(buildItem);
			message_pos.set_x(pos.x);
			message_pos.set_y(pos.y);
			message_pos.set_z(pos.z);
			*build_event->mutable_build_position() = message_pos;
            build_event->set_build_handle(buildItem);

            Quat mq = get_obj_orientation(buildItem);

            *build_event->mutable_build_orientation() = mq;
		}
	}

	// Converts a build event from the game's own callbacks into the same form the Extra Utilities 2 hooks give
	void stat_client::record_game_build_event(int curWorld, ::ProducerType producerType, Handle producer, int producerTeam, exu2::BuildEventType event, const char* item, Handle buildItem)
	{
		if (curWorld != 0 || !recording)
			return;

		exu2::ProducerType producer_type;
		switch (producerType)
		{
			case PRODUCER_FACTORY: producer_type = exu2::ProducerType::FACTORY; break;
			case PRODUCER_ARMORY: producer_type = exu2::ProducerType::ARMORY; break;
			case PRODUCER_CONSTRUCTIONRIG: producer_type = exu2::ProducerType::CONSTRUCTOR; break;
			default: return; // deploying recyclers and scavengers were never recorded
		}

		if (producer_type == exu2::ProducerType::CONSTRUCTOR)
		{
			// Ordering a new building sends a cancel right before its queue event,
			// so a cancel only counts if this constructor has an open build
			if (event == exu2::BuildEventType::QUEUE)
				open_constructor_builds.insert(producer);
			else if (open_constructor_builds.erase(producer) == 0 && event == exu2::BuildEventType::CANCEL)
				return;
		}

		// The game gives "fvscav_vsr:1", "fbkiln_vsr" and "apiong", recordings have "fvscav_vsr.odf", "fbkiln_vsr.odf"
		// and "apiong", except that a finished armory item does have the extension
		std::string odf = item ? item : "";
		odf = odf.substr(0, odf.find(':'));
		const bool no_extension = producer_type == exu2::ProducerType::ARMORY && event != exu2::BuildEventType::BUILD;
		if (!odf.empty() && !no_extension && !odf.ends_with(".odf"))
			odf += ".odf";

		record_build_event(curWorld, producer_type, producer, producerTeam, event, odf.c_str(), buildItem);
	}

	void stat_client::record_magnet_force(MagnetTarget type, Handle pusher, Handle owner, int team, const char* magnet_odf, Handle target, int target_team, const std::string& target_odf)
	{
		if (!recording)
			return;

		// The game calls this every turn for everything being pushed, so a new event
		// is only written once the same pair has been quiet for a second
		constexpr long QUIET_TURNS = 20;
		const std::string weapon = clean_text(magnet_odf);
		const long turn = GetLockstepTurn();
		auto [group, is_new] = magnet_groups.try_emplace({ type, pusher, owner, weapon, target, target_odf }, turn);
		const bool was_quiet = turn - group->second > QUIET_TURNS;
		group->second = turn;
		if (!is_new && !was_quiet)
			return;

		auto* magnet = stat_session.add_event_stream()->mutable_magnet_force();
		magnet->set_tick(turn);
		if (auto player = is_player(owner))
			magnet->set_magnet_owner(*player);
		magnet->set_magnet_team(team);
		magnet->set_magnet_odf(weapon);
		magnet->set_magnet_target(type);
		magnet->set_magnet_handle(pusher);
		magnet->set_target_team(target_team);
		magnet->set_target_odf(clean_text(target_odf.c_str()));
	}

	void stat_client::record_resource_state(UpdateTick* tick)
	{
		auto* team1 = tick->mutable_team1_resources();
		team1->set_current_scrap(GetScrap(1));
		team1->set_max_scrap(GetMaxScrap(1));
		team1->set_scrap_status(get_scrap_status(1));
		team1->set_pool_count(get_pool_count(1));
		team1->set_upgrade_count(get_upgrade_count(1));

		auto* team2 = tick->mutable_team2_resources();
		team2->set_current_scrap(GetScrap(6));
		team2->set_max_scrap(GetMaxScrap(6));
		team2->set_scrap_status(get_scrap_status(6));
		team2->set_pool_count(get_pool_count(6));
		team2->set_upgrade_count(get_upgrade_count(6));
	}

    void stat_client::record_pool_planted(Handle h)
    {
        if (GetCurWorld() != 0 || !IsAround(h))
            return;

        std::string obj_class = get_gameobj_class(h);
        if (obj_class != "CLASS_EXTRACTOR")
            return;

        auto* plant = stat_session.add_event_stream()->mutable_pool_planted();
        plant->set_tick(GetLockstepTurn());
        plant->set_teamnum(GetTeamNum(h));
        Vector pos = GetPosition(h);
        auto* message_pos = plant->mutable_position();
        message_pos->set_x(pos.x);
        message_pos->set_y(pos.y);
        message_pos->set_z(pos.z);
        *plant->mutable_orientation() = get_obj_orientation(h);
    }

	void stat_client::first_tick()
	{
		auto now = std::chrono::system_clock::now();
		session_identifier = std::format("{:%Y-%m-%d-%H-%M-%S}", std::chrono::floor<std::chrono::seconds>(now));
		exu2::PrintConsoleMessage("Started stat session {}", session_identifier);
		if (recovered_count > 0)
			exu2::PrintConsoleMessage("Recovered {} unfinished recording(s), see the recovered folder", std::exchange(recovered_count, 0));

		open_constructor_builds.clear();
		magnet_groups.clear();
		if (!game_has_build_callbacks())
			exu2::SetBuildEventCallback(stat_client::BuildEvent);

		StatHeader header;
		header.set_map(clean_text(GetMissionFilename()));
		*header.mutable_start_time() = google::protobuf::util::TimeUtil::GetCurrentTime();
		header.set_tick_rate(exu2::GetTPS());

		header.set_active_config_mod(clean_text(exu2::GetActiveConfigMod()));

		header.set_terrain_min_x(GetTerrainMinX());
		header.set_terrain_max_x(GetTerrainMaxX());
		header.set_terrain_min_y(GetTerrainMinY());
		header.set_terrain_max_y(GetTerrainMaxY());
		header.set_terrain_min_z(GetTerrainMinZ());
		header.set_terrain_max_z(GetTerrainMaxZ());

		header.set_shutdown_requested(false);

		switch (GetRaceOfTeam(1))
		{
			case 'i':
			{
				header.set_team1_race(RACE_ISDF);
				break;
			}
			case 'f':
			{
				header.set_team1_race(RACE_SCION);
				break;
			}
			case 'e':
			{
				header.set_team1_race(RACE_HADEAN);
				break;
			}
			default:
				header.set_team1_race(RACE_UNSPECIFIED);
		}

		switch (GetRaceOfTeam(6))
		{
			case 'i':
			{
				header.set_team2_race(RACE_ISDF);
				break;
			}
			case 'f':
			{
				header.set_team2_race(RACE_SCION);
				break;
			}
			case 'e':
			{
				header.set_team2_race(RACE_HADEAN);
				break;
			}
			default:
				header.set_team2_race(RACE_UNSPECIFIED);
		}

		*stat_session.mutable_header() = header;

		checkpoint_events = 0;
		checkpoint_players.clear();
		last_checkpoint = std::chrono::steady_clock::now();
	}

	void stat_client::save_checkpoint()
	{
		last_checkpoint = std::chrono::steady_clock::now();

		ClientStatSession piece;
		auto* header = piece.mutable_header();
		*header = stat_session.header();
		header->set_author_nickname(clean_text(GetPlayerName(GetPlayerHandle())));
		header->set_author_steam64(exu2::GetSteam64());

		// Merging pieces adds up their lists, so each player and event can only be in one piece
		for (const auto& [steamid, player] : player_list)
		{
			if (!checkpoint_players.contains(steamid))
				*header->add_players() = player;
		}
		for (int i = checkpoint_events; i < stat_session.event_stream_size(); i++)
			*piece.add_event_stream() = stat_session.event_stream(i);

		std::error_code error;
		std::filesystem::create_directories(partial_folder, error);
		if (!session_file::append_piece(partial_path(), piece))
		{
			exu2::PrintConsoleMessage("[statsgate] WARNING: couldn't save the match so far, trying again in a minute");
			return;
		}

		checkpoint_events = stat_session.event_stream_size();
		for (const auto& player : header->players())
			checkpoint_players.insert(player.steam64());
	}

	std::filesystem::path stat_client::partial_path() const
	{
		return partial_folder / std::format("{}.partial", session_identifier);
	}

	void stat_client::recover_partials()
	{
		if (std::exchange(checked_partials, true))
			return;

		try
		{
			std::filesystem::path output = to_wide(client_config.output_directory);
			if (!std::filesystem::exists(output))
				output = mod_folder / "stats";
			recovered_count = session_file::recover(partial_folder, output);
		}
		catch (const std::exception&)
		{
			// Never let an old file stop the recorder, it is tried again next time
		}
	}

	bool stat_client::save_recording()
	{
		const std::string name = std::format("{}.binpb.gz", session_identifier);
		if (session_file::write(std::filesystem::path(to_wide(client_config.output_directory)) / name, stat_session))
			return true;

		// The chosen folder can be read only or on a full or disconnected drive
		std::error_code error;
		std::filesystem::create_directories(mod_folder / "stats", error);
		if (!session_file::write(mod_folder / "stats" / name, stat_session))
			return false;

		exu2::PrintConsoleMessage("[statsgate] WARNING: couldn't save to {}, used the default folder instead", client_config.output_directory);
		return true;
	}

	void stat_client::poll_tick()
	{
		size_t buf_size;
		GetAllGameObjectHandles(buf_size, nullptr);
		current_tick_handles.resize(buf_size);
		GetAllGameObjectHandles(buf_size, current_tick_handles.data());
	}

	void stat_client::last_tick()
	{
		HWND hwnd = FindWindowW(L"BZCC Main Window", nullptr);

		TASKDIALOG_BUTTON buttons[4];
		buttons[0] = { .nButtonID = OUTCOME_TEAM1_WIN, .pszButtonText = L"Team 1 Win" };
		buttons[1] = { .nButtonID = OUTCOME_TEAM2_WIN, .pszButtonText = L"Team 2 Win" };
		buttons[2] = { .nButtonID = OUTCOME_DRAW, .pszButtonText = L"Draw"};
		buttons[3] = { .nButtonID = OUTCOME_GAME_CANCELLED, .pszButtonText = L"Game Cancelled"};

		// This doesn't account for multiple commanders in one game and I don't really care about that edge case
		std::string cmdr_t1, cmdr_t2;
		for (const auto& [_, player] : player_list)
		{
			if (player.teamnum() == 1)
				cmdr_t1 = player.nickname();

			if (player.teamnum() == 6)
				cmdr_t2 = player.nickname();
		}

		std::wstring team_overview = std::format(L"Team 1 Cmdr: {} - Team 2 Cmdr: {}",
			std::wstring(cmdr_t1.begin(), cmdr_t1.end()),
			std::wstring(cmdr_t2.begin(), cmdr_t2.end())
		);

		TASKDIALOGCONFIG cfg{};
		cfg.cbSize = sizeof(TASKDIALOGCONFIG);
		cfg.hwndParent = hwnd;
		cfg.pszWindowTitle = L"statsgate";
		cfg.cButtons = 4;
		cfg.pButtons = buttons;
		cfg.pszMainInstruction = L"Please select the outcome of the game";
		cfg.pszContent = team_overview.c_str();
		cfg.nDefaultButton = 0;

		Outcome outcome = OUTCOME_UNSPECIFIED;
		TaskDialogIndirect(&cfg, reinterpret_cast<int*>(&outcome), nullptr, nullptr);
		// Todo: directx fullscreen stuff these functions dont work to fix black screen after prompt
		// InvalidateRect(hwnd, nullptr, true);
		// UpdateWindow(hwnd);

		auto* header = stat_session.mutable_header();

		header->set_game_outcome(outcome);

		// These need to be in the last tick because it can sometimes be undefined if the host is recording stats in the first tick
		header->set_author_nickname(clean_text(GetPlayerName(GetPlayerHandle())));
		header->set_author_steam64(exu2::GetSteam64());

		for (const auto& [_, player] : player_list)
		{
			auto* recorded_player = header->add_players();
			*recorded_player = player;
		}

        if (!std::filesystem::exists(to_wide(client_config.output_directory)))
        {
            exu2::PrintConsoleMessage("WARNING: stat output directory does not exist, falling back to default. "
                                      "Double check your config file and consider deleting it to restore defaults.");
            client_config = default_config;
        }

		if (save_recording())
		{
			exu2::PrintConsoleMessage("Finalized stat session {}.binpb.gz", session_identifier);
			std::error_code error;
			std::filesystem::remove(partial_path(), error);
		}
		else
		{
			// The partial file is kept, so the match is recovered the next time the recorder starts.
			// It was written before the player picked a result, so add that.
			ClientStatSession result;
			result.mutable_header()->set_game_outcome(outcome);
			session_file::append_piece(partial_path(), result);

			exu2::PrintConsoleMessage("Failed to finalize stat session {}", session_identifier);
			const std::wstring message = std::format(L"The recording couldn't be saved. Check that the drive isn't full and that this folder "
				L"can be written to:\n\n{}\n\nstatsgate will try again the next time you start it.", to_wide(client_config.output_directory));
			MessageBoxW(FindWindowW(L"BZCC Main Window", nullptr), message.c_str(), L"statsgate", MB_ICONERROR);
		}

		stat_session.Clear();
		player_list.clear(); // clear it for the next game
		session_identifier.clear();
		recording = false;
	}

	// Helper functions

	void stat_client::register_instance(stat_client* self)
	{
		current_instance = self;
	}

	void stat_client::register_commands()
	{
		const char* splash_message = "statsgate.dll v{} by VTrider, special thanks to F9bomber, Sev, and the rest of the VSR community! "
								     "Be sure to visit vtstats.bz for the latest data!";

        exu2::PrintConsoleMessage(splash_message, version);
        exu2::VarSys_RegisterHandler("stats", command::handler, 0);
        exu2::VarSys_RegisterHandler("stats.client", command::handler, 0);
        exu2::VarSys_RegisterHandler("stats.config", command::handler, 0);
        exu2::VarSys_RegisterHandler("stats.debug", command::handler, 0);

		command cmd_debug_allocated("stats.debug.allocations", [this]()
		{
			exu2::PrintConsoleMessage("Current allocations: {:.3f} mb", static_cast<double>(stat_session.SpaceUsedLong()) / 1e6);
		});

		command cmd_recording_active("stats.client.recording", [this]()
		{
			exu2::PrintConsoleMessage("{}", recording);
		});

		command about("stats.about", [splash_message]()
		{
			exu2::PrintConsoleMessage(splash_message, version);
		});

		command shutdown("stats.shutdown", [this]()
		{
			if (client_type != type::freestanding)
			{
				PrintConsoleMessage("Shutdown is not supported for hosted clients, please exit the mission");
				return;
			}

			if (recording)
			{
				stat_session.mutable_header()->set_shutdown_requested(true);
				save_checkpoint();
				last_tick();
			}

			PrintConsoleMessage("Shutting down");

			// Extra Utilities 2 stays loaded if another mod uses it, don't let it call us after we are gone
			if (!game_has_build_callbacks())
				exu2::SetBuildEventCallback(nullptr);

			running_freestanding->clear(std::memory_order::release);
		});

		command enabled("stats.config.enabled", [this]()
		{
			exu2::PrintConsoleMessage("{}", client_config.enable_recorder);
		});

		const std::string client_type_str = [this]()
		{
			using enum type;
			switch (client_type)
			{
			case freestanding:
				return "freestanding";
			case hosted_dll:
				return "hosted_dll";
			case hosted_lua:
				return "hosted_lua";
			default:
				std::unreachable();
			}
		}();
		IFace_CreateString("stats.client.type", client_type_str.c_str());
		exu2::VarSys_SetVarFlag("stats.client.type", exu2::VarFlag::CONST, true);
	}

	void stat_client::write_default_config()
	{
		// The folder doesn't exist yet the first time the recorder runs
		std::error_code folder_error;
		std::filesystem::create_directories(config_path.parent_path(), folder_error);

		std::string text;
		if (auto error = glz::write_toml(default_config, text))
		{
			exu2::PrintConsoleMessage("statsgate: Failed to regenerate default config, {}", glz::format_error(error, text));
			return;
		}

		std::ofstream file(config_path, std::ios::binary);
		file << text;
		file.close();
		if (!file)
			exu2::PrintConsoleMessage("statsgate: Failed to write the default config file");
	}

	void stat_client::register_config()
	{
		if (!std::filesystem::exists(config_path))
			write_default_config();

		std::ifstream file(config_path, std::ios::binary);
		if (!file)
			return; // client_config already has the default settings

		const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		if (auto error = glz::read_toml(client_config, text))
		{
			exu2::PrintConsoleMessage("statsgate: Failed to parse config, please delete the file, falling back to default config: {}", glz::format_error(error, text));
			client_config = default_config;
		}

		if (client_config.output_format == output_format::json)
			exu2::PrintConsoleMessage("statsgate: WARNING: saving as json isn't supported yet, matches are saved as proto");
	}

	uint64_t stat_client::s64_from_h(Handle h)
	{
		if (IsPlayer(h))
			return exu2::GetSteam64(GetTeamNum(h));

		return 0;
	}

	std::string stat_client::get_odf(Handle h)
	{
		char odf[ODF_MAX_LEN];
		GetObjInfo(h, Get_ODF, odf);
		return clean_text(odf);
	}

	std::optional<uint64_t> stat_client::is_player(Handle h)
	{
		uint64_t maybe_s64 = s64_from_h(h);
		if (!maybe_s64)
			return std::nullopt;

		return maybe_s64;
	}

	uint32_t stat_client::get_pool_count(int teamnum)
	{
		uint32_t count = 0;
		for (Handle h : current_tick_handles)
		{
			if (GetTeamNum(h) != teamnum)
				continue;

			if (get_gameobj_class(h) == "CLASS_EXTRACTOR")
				count++;
		}

		return count;
	}

	uint32_t stat_client::get_upgrade_count(int teamnum)
	{
		uint32_t count = 0;
		for (Handle h : current_tick_handles)
		{
			if (GetTeamNum(h) != teamnum)
				continue;

			// There's probably a better way to detect an upgrade but the stock and hadean upgrades don't share the same
			// virtual classes so this is the only way I can think of. There might be a config in the future to set this to a custom
			// value for mods outside of stock and VSR.
			if (get_gameobj_class(h) == "CLASS_EXTRACTOR")
			{
				if (auto result = exu2::GetODFFloat(get_odf(h), "ExtractorClass", "scrapDelay"); result.has_value())
					if (result == 0.5f)
						count++;
			}
		}
		return count;
	}

	ScrapStatus stat_client::get_scrap_status(int teamnum)
	{
		uint32_t pool_count = get_pool_count(teamnum);
		uint32_t upg_count = get_upgrade_count(teamnum);
		uint32_t current_scrap = GetScrap(teamnum);

		// Hardcoded for stock/VSR like upg detection for now
		constexpr uint32_t pool_scrap_hold = 20;

		if (current_scrap < upg_count * pool_scrap_hold)
		{
			return SCRAP_STATUS_RED;
		}
		else if (current_scrap < pool_count * pool_scrap_hold)
		{
			return SCRAP_STATUS_YELLOW;
		}
		else
		{
			return SCRAP_STATUS_GREEN;
		}
	}

	std::string stat_client::get_gameobj_class(Handle h)
	{
		char odf[ODF_MAX_LEN];
		GetObjInfo(h, Get_GOClass, odf);
		return std::string(odf);
	}

    statsgate::Quat stat_client::get_obj_orientation(Handle h)
    {
        Matrix m;
        GetPosition(h, m);
        glm::mat3 mat(m.right.x, m.right.y, m.right.z, 
                      m.up.x, m.up.y, m.up.z, 
                      m.front.x, m.front.y, m.front.z
        );
        glm::quat q(mat);

        statsgate::Quat mq;
        mq.set_x(q.x);
        mq.set_y(q.y);
        mq.set_z(q.z);
        mq.set_w(q.w);

        return mq;
    }
}
