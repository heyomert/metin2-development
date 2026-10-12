#pragma once

#include <cstdint>

// Rename on the character select screen (A-17 d16, docs/engineering/db-step2a-directquery-audit.md): what db answers
// after its UPDATE. No game or libsql types here, so tools/change-name/test-select-rename-result.cpp tests exactly
// this code.
//
// A character whose player.change_name is 1 must get a new name before it can be selected. db ran
// "UPDATE player SET name, change_name=0 WHERE id" and always answered "changed": a failed or not applied statement
// told game and client a name the database did not have, and a second request (modified client, game's flag is
// only cleared by the answer) renamed the character again. The UPDATE now also requires change_name=1, so only the
// first request can apply, and only a statement that certainly changed that row is a change.

namespace select_rename
{
	enum EReply : int
	{
		REPLY_CHANGED,	// DG::CHANGE_NAME
		REPLY_FAILED,	// DG::PLAYER_CREATE_FAILED: client shows "invalid name", the flag stays 1, the player can retry
		REPLY_ALREADY,	// DG::PLAYER_CREATE_ALREADY: client shows "name already in use"
	};

	// bCached: db holds a player cache for this pid. The select list never offers a rename then (it takes the cached
	// row and clears bChangeName), and a load is refused while the flag is 1, so this is not a normal state; renaming
	// would leave the cached table, which the next load uses, with the old name. Refused before anything is written.
	inline bool RefuseCached(bool bCached)
	{
		return bCached;
	}

	// bApplied: ESQLResult::APPLIED; uiAffectedRows: changed rows (change_name 1 -> 0 always changes the row);
	// bDuplicate: PERMANENT with ER_DUP_ENTRY (only once player.name is UNIQUE, roadmap A-28). AMBIGUOUS may have been
	// applied but is still a failure: no item or fee is involved, and a relog shows what the database holds.
	inline EReply AfterUpdate(bool bApplied, uint32_t uiAffectedRows, bool bDuplicate)
	{
		if (bApplied && uiAffectedRows == 1)
			return REPLY_CHANGED;

		return bDuplicate ? REPLY_ALREADY : REPLY_FAILED;
	}
}
