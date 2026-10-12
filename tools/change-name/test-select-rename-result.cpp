// TEST TOOL ONLY (no runtime code). A-17 d16 rename on the character select screen: the decisions of
// server-src/src/common/select_rename_result.h, tested as is (db uses the same header). A model of
// CClientManager::QUERY_CHANGE_NAME (cache check, name check, UPDATE ... WHERE id=? AND change_name=1) runs the request
// before and after the fix against one player row, so a reply that differs from the database shows up.
//
//   c++ -std=c++20 -I server-src/src -o test-select-rename-result tools/change-name/test-select-rename-result.cpp && ./test-select-rename-result
#include "common/select_rename_result.h"

#include <cstdio>
#include <string>

namespace sr = select_rename;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	enum class Sql { APPLIED, NOT_DELIVERED, AMBIGUOUS_EXECUTED, AMBIGUOUS_NOT_EXECUTED, PERMANENT, DUPLICATE };

	struct Row
	{
		std::string name = "Old";
		int changeName = 1;
		bool exists = true;
	};

	struct World
	{
		Row row;
		bool cached = false;
		std::string takenName = "Taken";	// another character's name
	};

	enum class Reply { CHANGED, FAILED, ALREADY };

	// The UPDATE as the server runs it; bCas: the fixed statement (AND change_name=1). Returns (applied, affected).
	std::pair<bool, unsigned> Update(World& w, const std::string& name, Sql sql, bool bCas)
	{
		const bool executes = sql == Sql::APPLIED || sql == Sql::AMBIGUOUS_EXECUTED;
		bool matched = w.row.exists && (!bCas || w.row.changeName == 1);
		unsigned changed = 0;
		if (executes && matched)
		{
			changed = (w.row.name != name || w.row.changeName != 0) ? 1 : 0;
			w.row.name = name;
			w.row.changeName = 0;
		}
		return { sql == Sql::APPLIED, sql == Sql::APPLIED ? changed : 0 };
	}

	Reply Before(World& w, const std::string& name, Sql sql)
	{
		if (name == w.takenName)
			return Reply::ALREADY;
		Update(w, name, sql, false);
		return Reply::CHANGED;	// the result was never read
	}

	Reply After(World& w, const std::string& name, Sql sql)
	{
		if (sr::RefuseCached(w.cached))
			return Reply::FAILED;
		if (name == w.takenName)
			return Reply::ALREADY;
		auto [applied, affected] = Update(w, name, sql, true);
		switch (sr::AfterUpdate(applied, affected, sql == Sql::DUPLICATE))
		{
			case sr::REPLY_CHANGED: return Reply::CHANGED;
			case sr::REPLY_ALREADY: return Reply::ALREADY;
			default: return Reply::FAILED;
		}
	}
}

int main()
{
	// The decisions
	check(sr::AfterUpdate(true, 1, false) == sr::REPLY_CHANGED, "APPLIED + 1 -> changed");
	check(sr::AfterUpdate(true, 0, false) == sr::REPLY_FAILED, "APPLIED + 0 -> failed");
	check(sr::AfterUpdate(false, 0, true) == sr::REPLY_ALREADY, "PERMANENT duplicate (1062) -> already");
	check(sr::AfterUpdate(false, 0, false) == sr::REPLY_FAILED, "other failure -> failed");
	check(sr::AfterUpdate(false, 1, false) == sr::REPLY_FAILED, "not APPLIED even with a stale count -> failed");
	check(sr::RefuseCached(true) && !sr::RefuseCached(false), "player cache present -> refused, absent -> go on");

	// Normal rename: same reply before and after, database matches
	{
		World b, a;
		check(Before(b, "New", Sql::APPLIED) == Reply::CHANGED && After(a, "New", Sql::APPLIED) == Reply::CHANGED,
				"normal rename: changed before and after");
		check(a.row.name == "New" && a.row.changeName == 0, "normal rename: database has the new name, flag 0");
	}
	{
		World a;
		a.row.name = "Same";
		check(After(a, "Same", Sql::APPLIED) == Reply::CHANGED && a.row.changeName == 0, "rename to the current name: flag 1 -> 0 is a change");
	}
	{
		World b, a;
		check(Before(b, "Taken", Sql::APPLIED) == Reply::ALREADY && After(a, "Taken", Sql::APPLIED) == Reply::ALREADY,
				"name of another character: already, before and after");
		check(a.row.name == "Old" && a.row.changeName == 1, "name taken: nothing changed");
	}

	// Failures: before, "changed" with the database unchanged; after, failed and the flag stays 1
	for (Sql s : { Sql::NOT_DELIVERED, Sql::PERMANENT, Sql::AMBIGUOUS_NOT_EXECUTED })
	{
		World b, a;
		const Reply rb = Before(b, "New", s), ra = After(a, "New", s);
		check(rb == Reply::CHANGED && b.row.name == "Old", "failed UPDATE: before, client told 'changed' while the database kept the old name");
		check(ra == Reply::FAILED && a.row.name == "Old" && a.row.changeName == 1, "failed UPDATE: after, failed, flag stays 1 (retry)");
	}
	{
		World a;
		check(After(a, "New", Sql::AMBIGUOUS_EXECUTED) == Reply::FAILED && a.row.name == "New" && a.row.changeName == 0,
				"AMBIGUOUS that executed: failed reply, database renamed (relog shows it; no loss)");
		check(After(a, "Other", Sql::APPLIED) == Reply::FAILED && a.row.name == "New",
				"retry after an executed AMBIGUOUS: CAS finds flag 0 -> failed, name kept");
	}
	{
		World a;
		check(After(a, "New", Sql::DUPLICATE) == Reply::ALREADY && a.row.name == "Old", "UNIQUE duplicate (A-28): already, nothing changed");
	}

	// Two requests before the answer (modified client): before, renamed twice; after, only the first applies
	{
		World b, a;
		Before(b, "First", Sql::APPLIED);
		Before(b, "Second", Sql::APPLIED);
		check(b.row.name == "Second", "double request: before, the second request renamed again");
		const Reply r1 = After(a, "First", Sql::APPLIED), r2 = After(a, "Second", Sql::APPLIED);
		check(r1 == Reply::CHANGED && r2 == Reply::FAILED && a.row.name == "First", "double request: after, first changed, second failed (CAS)");
	}

	// Player row gone (deleted meanwhile): APPLIED + 0
	{
		World a;
		a.row.exists = false;
		check(After(a, "New", Sql::APPLIED) == Reply::FAILED, "row missing: APPLIED + 0 -> failed");
	}

	// Defensive cache check: refused before any statement
	{
		World a;
		a.cached = true;
		check(After(a, "New", Sql::APPLIED) == Reply::FAILED && a.row.name == "Old" && a.row.changeName == 1,
				"player cache present: refused, nothing written");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
