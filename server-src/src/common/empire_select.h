#pragma once

// Empire select (A-17 d2, RB-26). Pure decisions shared by db and game, tested as is by
// tools/empire-select/test-empire-select.cpp.
//
// db wrote player_index.empire without reading the result and always answered "selected": when the UPDATE failed, game
// and client went on with the new empire for the session, the character was created at that empire's start point, and
// the next login read the old empire (0 for a new account) again: the client then asks for an empire before the character
// list (RB-26 BEFORE). game also took empire 0 from the client, and allowed a new choice on an account with characters
// whenever its empire was 0 (db then moved those characters to the new empire's village).
//
// Now:
// - only 1..3 is an empire; anything else from the client closes the connection (game) and is never written (db);
// - db changes the empire only of an account without characters (the slot filter is part of the UPDATE, so an older or a
//   broken game cannot get past it) and answers the empire only for a statement that certainly changed that row; any
//   other result, AMBIGUOUS included, answers 0 (not committed). db no longer moves characters on an empire select;
// - game moves the session to the new empire only on that answer. Until a select is answered the session cannot create a
//   character; after an answer that is not a commit it cannot either (AMBIGUOUS may have been applied, so the session
//   value is not trusted any more), until a later select commits or the next login loads the database value again;
// - a session whose empire is not 1..3 cannot select a character (an account left with characters and empire 0).

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace empire_select
{
	constexpr uint8_t NOT_COMMITTED = 0;	// db -> game answer when the empire was not certainly written

	inline bool IsEmpire(uint8_t bEmpire)
	{
		return bEmpire >= 1 && bEmpire <= 3;
	}

	// ---- db ----

	// The statement db runs; nullptr = nothing to run (not an empire). The slot filter keeps an account with characters
	// out: their empire and village are changed only by the empire change item (game/char_change_empire.cpp).
	inline const char* FormatUpdate(char* buf, size_t size, const char* postfix, uint32_t dwAccountID, uint8_t bEmpire)
	{
		if (!IsEmpire(bEmpire))
			return nullptr;

		snprintf(buf, size, "UPDATE player_index%s SET empire=%u WHERE id=%u AND pid1=0 AND pid2=0 AND pid3=0 AND pid4=0",
				postfix, (unsigned) bEmpire, (unsigned) dwAccountID);
		return buf;
	}

	// bApplied: ESQLResult::APPLIED; uiAffectedRows: changed rows (id is the primary key). 0 rows = the account has a
	// character, or the empire already had that value. AMBIGUOUS may have been applied but is not a commit.
	inline bool Committed(bool bApplied, uint32_t uiAffectedRows)
	{
		return bApplied && uiAffectedRows == 1;
	}

	inline uint8_t DbAnswer(bool bCommitted, uint8_t bEmpire)
	{
		return bCommitted && IsEmpire(bEmpire) ? bEmpire : NOT_COMMITTED;
	}

	// ---- game (one per connection; a new login starts IDLE with the database value) ----

	enum EState : uint8_t
	{
		STATE_IDLE,				// the session empire is the database value
		STATE_IN_FLIGHT,		// a select was sent to db, its answer has not come
		STATE_NOT_COMMITTED,	// the last answer was not a commit; the session empire may differ from the database
	};

	struct SSelect
	{
		EState	eState = STATE_IDLE;
		uint8_t	bPending = 0;	// the empire of the select in flight
	};

	enum ERequest : int
	{
		REQUEST_CLOSE,	// not an empire: modified client, close the connection
		REQUEST_REFUSE,	// account has a character, or a select is in flight: nothing sent, tell the client the session empire
		REQUEST_NOOP,	// the session empire already, and it is the database value: nothing sent, tell the client
		REQUEST_SEND,	// send to db; the session waits for the answer
	};

	inline ERequest OnRequest(SSelect& s, uint8_t bSessionEmpire, uint8_t bRequested, bool bHasCharacter)
	{
		if (!IsEmpire(bRequested))
			return REQUEST_CLOSE;

		if (bHasCharacter || s.eState == STATE_IN_FLIGHT)
			return REQUEST_REFUSE;

		if (s.eState == STATE_IDLE && bRequested == bSessionEmpire)
			return REQUEST_NOOP;

		s.eState = STATE_IN_FLIGHT;
		s.bPending = bRequested;
		return REQUEST_SEND;
	}

	enum EAnswer : int
	{
		ANSWER_IGNORED,			// no select in flight: a late or repeated answer changes nothing
		ANSWER_COMMITTED,		// the session empire is the new value
		ANSWER_NOT_COMMITTED,	// the session empire is unchanged
	};

	inline EAnswer OnAnswer(SSelect& s, uint8_t& bSessionEmpire, uint8_t bAnswer)
	{
		if (s.eState != STATE_IN_FLIGHT)
			return ANSWER_IGNORED;

		if (IsEmpire(bAnswer) && bAnswer == s.bPending)
		{
			bSessionEmpire = bAnswer;
			s.eState = STATE_IDLE;
			s.bPending = 0;
			return ANSWER_COMMITTED;
		}

		s.eState = STATE_NOT_COMMITTED;
		s.bPending = 0;
		return ANSWER_NOT_COMMITTED;
	}

	inline bool MayCreateCharacter(const SSelect& s, uint8_t bSessionEmpire)
	{
		return s.eState == STATE_IDLE && IsEmpire(bSessionEmpire);
	}

	inline bool MaySelectCharacter(uint8_t bSessionEmpire)
	{
		return IsEmpire(bSessionEmpire);
	}
}
