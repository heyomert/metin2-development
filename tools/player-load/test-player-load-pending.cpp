// TEST TOOL ONLY (no runtime code). Unit tests for server-src/src/game/player_load_pending.h (A-17 PR-B-lite): the
// pending flag a DESC keeps for its character load. game calls the same functions; "DESC" below is only the flag and
// the two facts the decisions read (a bound character, a db request counter).
//
//   c++ -std=c++20 -I server-src/src -o test-player-load-pending tools/player-load/test-player-load-pending.cpp && ./test-player-load-pending
#include "game/player_load_pending.h"

#include <cstdio>
#include <string>

namespace plp = player_load_pending;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	struct Desc	// a new connection: DESC::Initialize sets the flag false
	{
		bool pending = false;
		bool character = false;
		bool closed = false;
		int dbRequests = 0;

		void Select()	// CharacterSelect: the early drop, then OnSelect at the send point
		{
			if (pending)
				return;
			if (plp::OnSelect(pending))
				++dbRequests;
		}

		void Success() { plp::OnSuccess(pending); character = true; }
		void Failed() { if (plp::OnFailed(pending, character)) closed = true; }
	};
}

int main()
{
	{
		Desc d;
		check(!d.pending && d.dbRequests == 0, "new connection starts idle");
		d.Select();
		check(d.pending && d.dbRequests == 1, "idle -> select: pending, one db request");
		d.Select();
		d.Select();
		check(d.pending && d.dbRequests == 1, "pending -> more selects: dropped, no new db request");
		d.Success();
		check(!d.pending && d.character && !d.closed, "pending -> success: pending cleared, connection kept");
		d.Failed();
		check(!d.closed && d.character, "late failure after success: ignored, a playing session is never closed");
	}
	{
		Desc d;
		d.Select();
		d.Failed();
		check(!d.pending && d.closed && d.dbRequests == 1, "pending -> failed: pending cleared, connection closed");
	}
	{
		Desc d;
		d.Failed();
		check(!d.closed && !d.pending, "failure without a pending load (stale answer): ignored");
	}
	{
		Desc d;
		d.Select();
		d.character = true;	// defensive: a character already bound
		d.Failed();
		check(!d.closed, "failure while a character is bound: ignored");
	}
	{
		// Disconnect destroys the DESC with its flag; the next connection is a new DESC
		Desc* p = new Desc;
		p->Select();
		check(p->pending, "pending before disconnect");
		delete p;
		Desc next;
		check(!next.pending && next.dbRequests == 0, "after disconnect a new connection starts clean");
		next.Select();
		check(next.pending && next.dbRequests == 1, "new connection: its first select is accepted");
	}
	{
		// Direct function contract
		bool pending = false;
		check(plp::OnSelect(pending) && pending, "OnSelect: idle -> true, sets pending");
		check(!plp::OnSelect(pending) && pending, "OnSelect: pending -> false, stays pending");
		check(!plp::OnFailed(pending, true) && pending, "OnFailed: character bound -> false, pending kept");
		check(plp::OnFailed(pending, false) && !pending, "OnFailed: pending, no character -> true, cleared");
		check(!plp::OnFailed(pending, false), "OnFailed: not pending -> false");
		pending = true;
		plp::OnSuccess(pending);
		check(!pending, "OnSuccess: clears pending");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
