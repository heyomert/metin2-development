#pragma once

#include <cstdint>

// Guild creation authorization (A-29, docs/worklog/2026-10-11-guild-create-intent-a29.md). No game types here, so
// tools/guild/test-guild-create-intent.cpp tests exactly this code.
//
// CG::ANSWER_MAKE_GUILD used to be accepted at any time: the level 40 requirement and the guild manager NPC lived only
// in guild_manage.quest, and the server did not remember sending GC::REQUEST_MAKE_GUILD. A modified client founded a
// guild at level 1 and far from any NPC (reproduced on the test VM). Now game.request_make_guild issues a one-shot
// intent bound to the guild manager NPC, and AnswerMakeGuild accepts one answer against it.

namespace guild_create_intent
{
	constexpr int MIN_LEVEL = 40;					// guild_manage.quest asks the same level
	constexpr int NPC_MAX_DISTANCE = 1000;			// same scale as SHOP_MAX_DISTANCE (game/shop.h)
	constexpr int64_t TTL_MS = 3 * 60 * 1000;		// the name dialog has no client timeout; a deliberate bound

	enum EResult : int
	{
		OK,
		NO_INTENT,		// no request was issued, or it was already answered
		EXPIRED,
		NPC_GONE,		// the NPC is not on this core any more (despawned, or a new VID after a respawn)
		WRONG_NPC,		// not a guild manager, or not the one the intent was issued for
		TOO_FAR,
		LOW_LEVEL,
	};

	// guild_man1/2/3 in quest/questnpc.txt
	inline bool IsGuildManagerVnum(uint32_t dwVnum)
	{
		return dwVnum == 11000 || dwVnum == 11002 || dwVnum == 11004;
	}

	// game.request_make_guild: the quest's current NPC and the player
	inline EResult CanIssue(bool bNPC, uint32_t dwNPCVnum, int iDistance, int iLevel)
	{
		if (!bNPC)
			return NPC_GONE;
		if (!IsGuildManagerVnum(dwNPCVnum))
			return WRONG_NPC;
		if (iDistance >= NPC_MAX_DISTANCE)
			return TOO_FAR;
		if (iLevel < MIN_LEVEL)
			return LOW_LEVEL;
		return OK;
	}

	// ANSWER_MAKE_GUILD, after the intent was taken off the character: bNPC/dwNPCVnum describe the NPC found by the
	// intent's VID now, dwIntentVnum the one recorded at issue time. The level is enforced here, not by the quest.
	inline EResult CanConsume(bool bIntent, int64_t llElapsedMs, bool bNPC, uint32_t dwNPCVnum, uint32_t dwIntentVnum,
			int iDistance, int iLevel)
	{
		if (!bIntent)
			return NO_INTENT;
		if (llElapsedMs < 0 || llElapsedMs > TTL_MS)
			return EXPIRED;
		if (!bNPC)
			return NPC_GONE;
		if (dwNPCVnum != dwIntentVnum || !IsGuildManagerVnum(dwNPCVnum))
			return WRONG_NPC;
		if (iDistance >= NPC_MAX_DISTANCE)
			return TOO_FAR;
		if (iLevel < MIN_LEVEL)
			return LOW_LEVEL;
		return OK;
	}
}
