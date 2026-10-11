#pragma once

// A-17 PR-B-lite: one character load per connection (docs/worklog/2026-10-12-player-load-pending.md). Pure decisions
// on the DESC's pending flag, used by CInputLogin::CharacterSelect and CInputDB::PlayerLoad / HandlePlayerLoadFailed
// and tested by tools/player-load/test-player-load-pending.cpp. The normal client opens a new connection for every
// character select, so a second select on the same connection is never part of a normal flow.

namespace player_load_pending
{
	// CharacterSelect: true = send GD::PLAYER_LOAD and mark the load pending; false = a load is already pending on this
	// connection, the select is dropped (no db request, no log line)
	inline bool OnSelect(bool& pending)
	{
		if (pending)
			return false;

		pending = true;
		return true;
	}

	// PLAYER_LOAD_SUCCESS: the load answered; the existing flow takes over
	inline void OnSuccess(bool& pending)
	{
		pending = false;
	}

	// PLAYER_LOAD_FAILED: true = the pending load of this connection failed, close it. A failure for a connection with
	// no pending load or with a character already bound is not this connection's load: ignored, nothing is closed
	inline bool OnFailed(bool& pending, bool hasCharacter)
	{
		if (!pending || hasCharacter)
			return false;

		pending = false;
		return true;
	}
}
