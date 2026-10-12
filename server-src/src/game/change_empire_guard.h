#pragma once

// Empire change (A-17 g6, docs/engineering/db-step2a-directquery-audit.md): whether a character slot's guild check may be
// used. No game or libsql types here, so tools/change-empire/test-change-empire-guard.cpp tests exactly this code.
//
// CHARACTER::ChangeEmpire asks guild_member for every character of the account: one character in a loaded guild refuses
// the change (2), because the empire belongs to the account and a guild has one empire (CGuild::Invite). A failed SELECT
// returns an empty result (step 2a), which read as "no guild": the account changed empire while another character stayed
// in its guild. Only an executed SELECT is an answer; anything else ends the change with 0, where the quest takes nothing.
// What an executed SELECT means is unchanged: no row or a row whose guild is not loaded lets the change go on.

namespace change_empire_guard
{
	// bApplied: the guild_member SELECT executed without error (ESQLResult::APPLIED). NOT_DELIVERED, PERMANENT, AMBIGUOUS
	// and UNEXECUTED_AT_QUIT carry no rows, so they must not be read as "no guild".
	inline bool GuildCheckFailed(bool bApplied)
	{
		return !bApplied;
	}
}
