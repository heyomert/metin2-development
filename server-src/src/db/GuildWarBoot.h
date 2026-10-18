#pragma once

// Guild war reservations at db start (A-17 d28, RB-28). Pure decisions and the boot order, tested as is by
// tools/guild/test-guild-war-boot.cpp.
//
// Each reservation read at boot got its bets with one SELECT, and a failed SELECT (no result set, 0 rows) was taken as "no
// bet". A reservation that was in progress, or whose time had passed, was then drawn: closed for good (started=1, winner=0)
// and refunded only for the bets that had been read, so none (RB-28 BEFORE: one killed bet SELECT, the 10000 bet of that war
// never refunded, and a closed reservation is never read again). A reservation still ahead was kept with no bet and paid or
// refunded later from that empty list.
//
// Now a reservation is drawn or kept only after its bets were read (db/StartupRead.h: applied with a result set, 0 rows =
// no bet). The bet SELECT is a read-only startup statement and gets the same classes as the guild read: waited on before
// the main loop when it can come back, a few attempts for a client/protocol state, db does not start otherwise. A new
// reservation made at run time has no bets by construction (its id was just given by the INSERT), so it reads nothing.

#include <vector>

namespace guild_war_boot
{
	enum EAction : int
	{
		ACTION_DRAW,	// close it as a draw and refund its bets
		ACTION_KEEP,	// keep it in memory, it starts later
	};

	// bInProgress: started=1 and winner=-1 (db stopped during the war, or the war ended without closing the reservation).
	// llSecondsLeft: reservation time minus now. The same rule as before this change.
	inline EAction ActionFor(bool bInProgress, long long llSecondsLeft)
	{
		return (bInProgress || llSecondsLeft < 0) ? ACTION_DRAW : ACTION_KEEP;
	}

	// For each reservation in order: its bets first (loadBets returns true only when they were read); then draw or keep.
	// Returns false at the first reservation whose bets were not read: nothing was done for it or for the ones after it,
	// and db must not start (the reservations stay as they are in the database).
	template <typename Row, typename LoadBets, typename Action, typename Draw, typename Keep>
	bool Boot(std::vector<Row>& rows, LoadBets loadBets, Action action, Draw draw, Keep keep)
	{
		for (Row& row : rows)
		{
			if (!loadBets(row))
				return false;

			if (action(row) == ACTION_DRAW)
				draw(row);
			else
				keep(row);
		}

		return true;
	}
}
