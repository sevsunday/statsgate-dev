#include "mission_hook.h"

#include "statsgate.h"
#include "thread_guard.h"

#include <ExtraUtils.h>

#include <cstddef>
#include <cstring>

namespace statsgate
{
	// MisnExport2 has grown over time, so only touch the part that the running game really has
	static size_t game_export2_size()
	{
		if (game_has_build_callbacks())
			return sizeof(MisnExport2);
		if (exu2::GetGameMinorVersion() >= 207)
			return offsetof(MisnExport2, m_pPreBuildQueueCallback);
		return offsetof(MisnExport2, m_pPreMagnetPushCallback);
	}

	mission_hook::mission_hook(const MisnExport& hooks, const MisnExport2& hooks2)
		: old_mission(MisnExport()), old_mission2(MisnExport2()), hooks(hooks), hooks2(hooks2)
	{
	}

	mission_hook::~mission_hook()
	{
		restore();
	}

	void mission_hook::restore()
	{
		if (!current_export)
			return;

		const size_t export2_size = game_export2_size();
		thread_guard guard;

		// Shutting down mid game the exports will be active so we need to reset them,
		// otherwise they will be nullptr in shell since the game already cleaned them up
		// so we do nothing
		if (exu2::GetMissionExport() == current_export)
		{
			*current_export = old_mission;
			if (current_export2)
				std::memcpy(current_export2, &old_mission2, export2_size);
		}
		current_export = nullptr;
		current_export2 = nullptr;
	}

	const MisnExport& mission_hook::get_mission() const
	{
		return old_mission;
	}

	const MisnExport2& mission_hook::get_mission2() const
	{
		return old_mission2;
	}

	void mission_hook::apply_hooks()
	{
		// These read the version from the game's exe, so do it before suspending anything
		const size_t export2_size = game_export2_size();
		const bool has_magnet_callbacks = game_has_magnet_callbacks();
		const bool has_build_callbacks = game_has_build_callbacks();

		thread_guard guard;

		current_export = const_cast<MisnExport*>(exu2::GetMissionExport());
		current_export2 = const_cast<MisnExport2*>(exu2::GetMissionExport2());
		if (!current_export || !current_export2) // the mission ended just now, update() will try again
		{
			current_export = nullptr;
			current_export2 = nullptr;
			return;
		}

		old_mission = *current_export;
		// TODO: add the rest of these
        if (hooks.AddObject)
			current_export->AddObject = hooks.AddObject;
		if (hooks.Update)
			current_export->Update = hooks.Update;
		if (hooks.PostRun)
			current_export->PostRun = hooks.PostRun;
		if (hooks.ObjectKilled)
			current_export->ObjectKilled = hooks.ObjectKilled;

		// Fill misnImport for scriptutils
		misnImport = *current_export->misnImport;

		old_mission2 = MisnExport2();
		std::memcpy(&old_mission2, current_export2, export2_size);
		if (hooks2.m_pChatMessageSentCallback)
			current_export2->m_pChatMessageSentCallback = hooks2.m_pChatMessageSentCallback;
		if (hooks2.m_pPostTargetChangedCallback)
			current_export2->m_pPostTargetChangedCallback = hooks2.m_pPostTargetChangedCallback;
		if (hooks2.m_pPreGetInCallback)
			current_export2->m_pPreGetInCallback = hooks2.m_pPreGetInCallback;
		if (hooks2.m_pPreOrdnanceHitCallback)
			current_export2->m_pPreOrdnanceHitCallback = hooks2.m_pPreOrdnanceHitCallback;
		if (hooks2.m_pPrePickupPowerupCallback)
			current_export2->m_pPrePickupPowerupCallback = hooks2.m_pPrePickupPowerupCallback;
		if (hooks2.m_pPreSnipeCallback)
			current_export2->m_pPreSnipeCallback = hooks2.m_pPreSnipeCallback;
		if (hooks2.m_pPostBulletInitCallback)
			current_export2->m_pPostBulletInitCallback = hooks2.m_pPostBulletInitCallback;
		if (hooks2.m_pPreDamageCallback)
			current_export2->m_pPreDamageCallback = hooks2.m_pPreDamageCallback;
		if (hooks2.m_pPostPickupPowerupCallback)
			current_export2->m_pPostPickupPowerupCallback = hooks2.m_pPostPickupPowerupCallback;
		if (has_magnet_callbacks)
		{
			if (hooks2.m_pPreMagnetPushCallback)
				current_export2->m_pPreMagnetPushCallback = hooks2.m_pPreMagnetPushCallback;
			if (hooks2.m_pPreMagnetPushOrdnanceCallback)
				current_export2->m_pPreMagnetPushOrdnanceCallback = hooks2.m_pPreMagnetPushOrdnanceCallback;
		}
		if (has_build_callbacks)
		{
			if (hooks2.m_pPreBuildQueueCallback)
				current_export2->m_pPreBuildQueueCallback = hooks2.m_pPreBuildQueueCallback;
			if (hooks2.m_pPostBuildFinishCallback)
				current_export2->m_pPostBuildFinishCallback = hooks2.m_pPostBuildFinishCallback;
			if (hooks2.m_pPostBuildCancelCallback)
				current_export2->m_pPostBuildCancelCallback = hooks2.m_pPostBuildCancelCallback;
		}

		hooks_enabled = true;
	}

	void mission_hook::remove_hooks()
	{
		// The game automatically cleans up the current mission export so no need here
		hooks_enabled = false;
		current_export = nullptr;
		current_export2 = nullptr;
		old_mission = MisnExport();
		old_mission2 = MisnExport2();
	}

	void mission_hook::update()
	{
		// Check if you are in a mission based off of the status of the current
		// MisnExport, you can assume MisnExport2 will behave identically so
		// we only have to check one of them. Technically not thread safe so it might
		// break once in a blue moon, should probably be replaced with a hook the main thread hits
		if (exu2::GetMissionExport() == nullptr && hooks_enabled) // you left a mission
		{
			remove_hooks();
		}
		else if (exu2::GetMissionExport() && !hooks_enabled) // you entered a mission
		{
			apply_hooks();
		}
	}
}
