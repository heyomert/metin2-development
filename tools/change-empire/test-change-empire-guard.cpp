// TEST TOOL ONLY (no runtime code). A-17 g6 empire change: the decision of server-src/src/game/change_empire_guard.h,
// tested as is (the game uses the same header). A model of CHARACTER::ChangeEmpire step 2 (one guild_member SELECT per
// character slot) and of change_empire.quest (yang, Tincture of Kingdoms and the cooldown only on 999) runs the code
// before and after the fix: an executed SELECT must give the same answer as before; only a failed one changes, to 0.
//
//   c++ -std=c++20 -I server-src/src -o test-change-empire-guard tools/change-empire/test-change-empire-guard.cpp && ./test-change-empire-guard
#include "game/change_empire_guard.h"

#include <cstdio>
#include <string>
#include <vector>

namespace ceg = change_empire_guard;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	// libsql ESQLResult, as the test sees it
	enum class Sql { APPLIED, NOT_DELIVERED, ROLLED_BACK, AMBIGUOUS, PERMANENT, UNEXECUTED_AT_QUIT };

	// One slot's SELECT as step 2a delivers it: a failed statement carries no rows
	struct Slot
	{
		Sql result = Sql::APPLIED;
		bool hasRow = false;		// guild_member row for this pid (only when APPLIED)
		bool guildLoaded = false;	// CGuildManager::FindGuild found its guild
	};

	struct Run
	{
		int ret = -1;
		int queries = 0;
	};

	// ChangeEmpire step 2 (+ the rest: marriage is not modelled, the UPDATE succeeds) before the fix
	Run Before(const std::vector<Slot>& slots)
	{
		Run r;
		for (const Slot& s : slots)
		{
			++r.queries;
			const unsigned rows = (s.result == Sql::APPLIED && s.hasRow) ? 1 : 0;
			if (rows > 0 && s.guildLoaded)
			{
				r.ret = 2;
				return r;
			}
		}
		r.ret = 999;
		return r;
	}

	// The same after the fix: the code inserted in front of the unchanged block
	Run After(const std::vector<Slot>& slots)
	{
		Run r;
		for (const Slot& s : slots)
		{
			++r.queries;
			if (ceg::GuildCheckFailed(s.result == Sql::APPLIED))
			{
				r.ret = 0;
				return r;
			}
			const unsigned rows = s.hasRow ? 1 : 0;
			if (rows > 0 && s.guildLoaded)
			{
				r.ret = 2;
				return r;
			}
		}
		r.ret = 999;
		return r;
	}

	// change_empire.quest move_pc: yang, item and cooldown only on 999
	struct Quest
	{
		long long gold = 500000;
		int items = 1;
		bool cooldown = false;
		void Apply(int ret)
		{
			if (ret == 999)
			{
				gold -= 500000;
				--items;
				cooldown = true;
			}
		}
	};

	Slot Free() { return Slot{}; }
	Slot InGuild() { Slot s; s.hasRow = true; s.guildLoaded = true; return s; }
	Slot Orphan() { Slot s; s.hasRow = true; s.guildLoaded = false; return s; }
	Slot Failed(Sql r) { Slot s; s.result = r; return s; }
}

int main()
{
	// The decision itself
	check(!ceg::GuildCheckFailed(true), "APPLIED -> the check is an answer");
	check(ceg::GuildCheckFailed(false), "not APPLIED -> failed check");

	const Sql failures[] = { Sql::NOT_DELIVERED, Sql::ROLLED_BACK, Sql::AMBIGUOUS, Sql::PERMANENT, Sql::UNEXECUTED_AT_QUIT };
	const char* names[] = { "NOT_DELIVERED", "ROLLED_BACK", "AMBIGUOUS", "PERMANENT", "UNEXECUTED_AT_QUIT" };

	// Executed SELECTs: the same answer as before the fix
	const std::vector<std::pair<std::vector<Slot>, const char*>> applied = {
		{ { Free(), Free(), Free(), Free() }, "all four slots without a guild" },
		{ { Free(), InGuild(), Free(), Free() }, "another character in a loaded guild" },
		{ { InGuild(), Free(), Free(), Free() }, "first slot in a loaded guild" },
		{ { Free(), Free(), Free(), InGuild() }, "last slot in a loaded guild" },
		{ { Orphan(), Free(), Free(), Free() }, "orphan guild_member row (guild not loaded)" },
		{ { Orphan(), InGuild(), Free(), Free() }, "orphan row, then a loaded guild" },
	};
	for (const auto& [slots, what] : applied)
	{
		const Run b = Before(slots), a = After(slots);
		check(b.ret == a.ret && b.queries == a.queries, std::string("APPLIED, ") + what + ": same result and queries as before");
	}
	check(After({ Free(), InGuild(), Free(), Free() }).ret == 2, "loaded guild -> 2");
	check(After({ Free(), Free(), Free(), Free() }).ret == 999, "no guild -> 999");
	check(After({ Orphan(), Free(), Free(), Free() }).ret == 999, "orphan row is still not a guild (unchanged)");

	// Failed SELECTs: before, read as "no guild"; after, 0 and nothing taken
	for (int k = 0; k < 5; ++k)
	{
		const std::vector<Slot> slots = { Free(), Failed(failures[k]), Free(), Free() };
		const Run b = Before(slots), a = After(slots);
		check(b.ret == 999, std::string(names[k]) + " on another character's slot: before, the change went through");

		Quest q;
		q.Apply(a.ret);
		check(a.ret == 0 && q.gold == 500000 && q.items == 1 && !q.cooldown,
				std::string(names[k]) + ": after, 0 and the quest keeps yang, item and cooldown");
		check(a.queries == 2, std::string(names[k]) + ": later slots are not queried");
	}

	// The real hole: the failing slot is the character that is in a guild
	{
		Slot s = Failed(Sql::AMBIGUOUS);
		const std::vector<Slot> slots = { Free(), s, Free(), Free() };	// slot 1 would have been InGuild
		check(Before(slots).ret == 999 && After(slots).ret == 0, "guild member's check fails: before 999, after 0");
	}

	// Order: a failure before a loaded guild ends with 0, a loaded guild before a failure still with 2
	check(After({ Failed(Sql::PERMANENT), InGuild(), Free(), Free() }).ret == 0, "failure first -> 0 (fail-closed)");
	check(After({ InGuild(), Failed(Sql::PERMANENT), Free(), Free() }).ret == 2, "loaded guild first -> 2 (as before)");

	// Success path through the quest is unchanged
	{
		Quest q;
		q.Apply(After({ Free(), Free(), Free(), Free() }).ret);
		check(q.gold == 0 && q.items == 0 && q.cooldown, "999 -> quest takes yang and item, sets the cooldown (unchanged)");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
