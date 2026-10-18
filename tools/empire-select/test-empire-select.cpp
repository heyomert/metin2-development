// TEST TOOL ONLY (no runtime code). A-17 d2 empire select: the decisions and the session state of
// server-src/src/common/empire_select.h, run as is (db and game use the same header) against a model of the
// player_index row, the account's characters, game's session and the client. The model db applies the statement db
// would send, reading its slot filter from the statement text itself. The flow before this change is modelled too
// (Legacy*) and must fail the same checks: the checks find the RB-26 BEFORE inconsistency.
//
//   c++ -std=c++20 -I server-src/src -o test-empire-select tools/empire-select/test-empire-select.cpp && ./test-empire-select
#include "common/empire_select.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace es = empire_select;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		if (!ok || getenv("VERBOSE"))
			printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	// What the statement reports and whether the server executed it (libsql: 0 rows for any failed statement)
	enum class R { APPLIED, NOT_DELIVERED, AMBIGUOUS_NOT_RUN, AMBIGUOUS_RAN, PERMANENT, UNEXECUTED };
	const R kAll[] = { R::APPLIED, R::NOT_DELIVERED, R::AMBIGUOUS_NOT_RUN, R::AMBIGUOUS_RAN, R::PERMANENT, R::UNEXECUTED };

	const char* Name(R r)
	{
		switch (r)
		{
			case R::APPLIED: return "APPLIED";
			case R::NOT_DELIVERED: return "NOT_DELIVERED";
			case R::AMBIGUOUS_NOT_RUN: return "AMBIGUOUS(not run)";
			case R::AMBIGUOUS_RAN: return "AMBIGUOUS(ran)";
			case R::PERMANENT: return "PERMANENT";
			case R::UNEXECUTED: return "UNEXECUTED_AT_QUIT";
		}
		return "?";
	}

	bool Ran(R r) { return r == R::APPLIED || r == R::AMBIGUOUS_RAN; }
	bool Definite(R r) { return r != R::AMBIGUOUS_RAN && r != R::AMBIGUOUS_NOT_RUN; }

	int CreateEmpireOf(int x) { return x; }	// a character records the empire whose start point it was created at

	struct Character
	{
		int createdEmpire;	// start point it was created at
		int position;		// stands for map/x/y
	};

	struct World
	{
		// database
		uint8_t dbEmpire = 0;
		std::vector<Character> chars;	// the account's characters (slots)
		int statements = 0;				// empire UPDATEs sent
		// game session (one login)
		uint8_t session = 0;
		es::SSelect sel;
		bool closed = false;
		// client
		uint8_t client = 0;
		// db -> game answers still to deliver
		std::vector<uint8_t> answers;

		bool HasCharacter() const { return !chars.empty(); }
	};

	World Start(uint8_t empire, int nChars)
	{
		World w;
		w.dbEmpire = empire;
		for (int i = 0; i < nChars; ++i)
			w.chars.push_back({ empire, 100 + i });
		w.session = empire;
		w.client = empire;
		return w;
	}

	// db QUERY_EMPIRE_SELECT on the model; the statement's slot filter is read from its text
	uint8_t Db(World& w, uint8_t bEmpire, R r, bool* pRan = nullptr)
	{
		char buf[256];
		const char* q = es::FormatUpdate(buf, sizeof(buf), "", 5, bEmpire);
		if (pRan)
			*pRan = false;
		if (!q)
			return es::NOT_COMMITTED;

		++w.statements;
		const bool slotFilter = strstr(q, "AND pid1=0 AND pid2=0 AND pid3=0 AND pid4=0") != nullptr;
		const bool matches = !slotFilter || !w.HasCharacter();
		uint32_t rows = 0;
		if (Ran(r) && matches && w.dbEmpire != bEmpire)
		{
			w.dbEmpire = bEmpire;
			rows = 1;
			if (pRan)
				*pRan = true;
		}
		const bool bApplied = r == R::APPLIED;
		return es::DbAnswer(es::Committed(bApplied, bApplied ? rows : 0), bEmpire);
	}

	// game CInputDB::EmpireSelect
	es::EAnswer Deliver(World& w, uint8_t bAnswer)
	{
		const es::EAnswer e = es::OnAnswer(w.sel, w.session, bAnswer);
		if (e != es::ANSWER_IGNORED)
			w.client = w.session;	// GC::EMPIRE with the session empire (commit or not)
		return e;
	}

	// client SendSelectEmpirePacket (sets its own value first) + game CInputLogin::Empire; bNow: db answers at once
	es::ERequest Select(World& w, uint8_t bEmpire, R r, bool bNow = true)
	{
		w.client = bEmpire;
		const es::ERequest q = es::OnRequest(w.sel, w.session, bEmpire, w.HasCharacter());
		switch (q)
		{
			case es::REQUEST_CLOSE: w.closed = true; break;
			case es::REQUEST_REFUSE:
			case es::REQUEST_NOOP: w.client = w.session; break;
			case es::REQUEST_SEND:
			{
				const uint8_t a = Db(w, bEmpire, r);
				if (bNow)
					Deliver(w, a);
				else
					w.answers.push_back(a);
				break;
			}
		}
		return q;
	}

	void DeliverPending(World& w)
	{
		for (uint8_t a : w.answers)
			Deliver(w, a);
		w.answers.clear();
	}

	// game CInputLogin::CharacterCreate
	bool Create(World& w)
	{
		if (!es::MayCreateCharacter(w.sel, w.session))
			return false;
		w.chars.push_back({ CreateEmpireOf(w.session), 200 + int(w.chars.size()) });
		return true;
	}

	// a new login: game loads the account table (empire) from the database
	void Relog(World& w)
	{
		w.session = w.dbEmpire;
		w.sel = es::SSelect();
		w.client = w.session;
		w.answers.clear();	// answers for the old connection find no descriptor
	}

	// ---- the flow before this change ----
	uint8_t LegacyDb(World& w, uint8_t bEmpire, R r)
	{
		++w.statements;
		if (Ran(r))
		{
			w.dbEmpire = bEmpire;			// UPDATE player_index SET empire WHERE id, result not read
			for (Character& c : w.chars)	// and every character moved to the village
				c.position = 900 + bEmpire;
		}
		return bEmpire;	// always "selected"
	}

	void LegacySelect(World& w, uint8_t bEmpire, R r)
	{
		w.client = bEmpire;
		if (bEmpire >= 4)
		{
			w.closed = true;
			return;
		}
		if (w.session != 0 && w.HasCharacter())
			return;
		w.session = LegacyDb(w, bEmpire, r);
		w.client = w.session;
	}

	bool LegacyCreate(World& w)
	{
		w.chars.push_back({ CreateEmpireOf(w.session), 200 + int(w.chars.size()) });
		return true;
	}

	// ---- invariants ----
	// The database holds a character created at another empire's start point than the account's empire, or an empire
	// that is not 1..3 next to characters: the RB-26 inconsistency
	bool Consistent(const World& w)
	{
		if (w.HasCharacter() && !es::IsEmpire(w.dbEmpire))
			return false;
		for (const Character& c : w.chars)
			if (c.createdEmpire != w.dbEmpire)
				return false;
		return true;
	}

	std::vector<int> Positions(const World& w)
	{
		std::vector<int> v;
		for (const Character& c : w.chars)
			v.push_back(c.position);
		return v;
	}

	// T1 the empire domain, on both sides
	void TestDomain()
	{
		for (int e : { 0, 4, 5, 255 })
		{
			World w = Start(0, 0);
			const es::ERequest q = Select(w, uint8_t(e), R::APPLIED);
			check(q == es::REQUEST_CLOSE && w.closed && w.statements == 0 && w.dbEmpire == 0,
				"T1 game closes on empire " + std::to_string(e) + ", nothing sent");
			char buf[256];
			check(es::FormatUpdate(buf, sizeof(buf), "", 5, uint8_t(e)) == nullptr, "T1 db writes nothing for empire " + std::to_string(e));
			World d = Start(0, 0);
			check(Db(d, uint8_t(e), R::APPLIED) == es::NOT_COMMITTED && d.statements == 0 && d.dbEmpire == 0,
				"T1 db answers not committed for empire " + std::to_string(e) + " (an older game sending it)");
		}
		for (int e : { 1, 2, 3 })
			check(es::IsEmpire(uint8_t(e)), "T1 empire " + std::to_string(e) + " is valid");
		char buf[256];
		check(std::string(es::FormatUpdate(buf, sizeof(buf), "", 5, 2)) ==
			"UPDATE player_index SET empire=2 WHERE id=5 AND pid1=0 AND pid2=0 AND pid3=0 AND pid4=0", "T1 exact db statement");
		check(es::NOT_COMMITTED == 0 && !es::IsEmpire(es::NOT_COMMITTED), "T1 the not-committed answer is never an empire");
	}

	// T2 a new account (empire 0, no character) selects Chunjo, every result class
	void TestNewAccount()
	{
		for (R r : kAll)
		{
			const std::string n = std::string("T2 new account, ") + Name(r);
			World w = Start(0, 0);
			Select(w, 2, r);
			if (r == R::APPLIED)
			{
				check(w.dbEmpire == 2 && w.session == 2 && w.client == 2 && w.sel.eState == es::STATE_IDLE, n + ": db, game and client at 2");
				check(Create(w) && w.chars.back().createdEmpire == 2, n + ": character created at the empire 2 start point");
				Relog(w);
				check(w.session == 2 && es::MaySelectCharacter(w.session) && Consistent(w), n + ": relog loads 2, character list");
				continue;
			}
			check(w.session == 0 && w.client == 0 && w.sel.eState == es::STATE_NOT_COMMITTED, n + ": session and client stay 0");
			if (Definite(r))
				check(w.dbEmpire == 0, n + ": db empire unchanged (definite failure)");
			else
				check(w.dbEmpire == 0 || w.dbEmpire == 2, n + ": db empire old or new (AMBIGUOUS)");
			check(!Create(w) && w.chars.empty(), n + ": no character can be created");
			Relog(w);
			check(w.session == w.dbEmpire && w.client == w.dbEmpire && w.chars.empty() && Consistent(w),
				n + ": relog loads the database value, no character, consistent");
			check(r != R::AMBIGUOUS_RAN || w.session == 2, n + ": an AMBIGUOUS that ran is the value the next login shows");
		}
	}

	// T3 an account whose characters were all deleted (empire 3) selects Shinsoo
	void TestReselectEmptyAccount()
	{
		for (R r : kAll)
		{
			const std::string n = std::string("T3 empty account empire 3, ") + Name(r);
			World w = Start(3, 0);
			Select(w, 1, r);
			if (r == R::APPLIED)
			{
				check(w.dbEmpire == 1 && w.session == 1 && w.client == 1, n + ": db, game and client at 1");
				continue;
			}
			check(w.session == 3 && w.client == 3 && !Create(w), n + ": session and client stay 3, no character");
			check(Definite(r) ? w.dbEmpire == 3 : (w.dbEmpire == 3 || w.dbEmpire == 1), n + ": db empire unchanged (definite) or old/new (AMBIGUOUS)");
			// the session value is no longer trusted: choosing 3 again goes to db (no no-op), which changes no row
			const int before = w.statements;
			const uint8_t dbBeforeSame = w.dbEmpire;
			check(Select(w, 3, R::APPLIED) == es::REQUEST_SEND && w.statements == before + 1, n + ": after a non-commit the same value is sent, not a no-op");
			if (dbBeforeSame == 3)
				check(w.sel.eState == es::STATE_NOT_COMMITTED && w.session == 3 && !Create(w), n + ": db still 3, same value changes no row, still not committed");
			else
				check(w.sel.eState == es::STATE_IDLE && w.session == 3 && w.dbEmpire == 3 && w.client == 3,
					n + ": db had taken 1 (AMBIGUOUS ran), choosing 3 changes the row back and commits");
			check(Select(w, 2, R::APPLIED) == es::REQUEST_SEND && w.session == 2 && w.dbEmpire == 2 && w.client == 2 && Create(w),
				n + ": a later select that commits clears it");
		}
	}

	// T4 an account with a character never changes its empire through the select (game refuses, db filters)
	void TestAccountWithCharacter()
	{
		for (uint8_t start : { uint8_t(0), uint8_t(2) })
			for (R r : kAll)
			{
				const std::string n = "T4 account with a character, empire " + std::to_string(start) + ", " + Name(r);
				World w = Start(start, 1);
				const auto pos = Positions(w);
				check(Select(w, 1, r) == es::REQUEST_REFUSE && w.statements == 0, n + ": game refuses, nothing sent");
				check(w.dbEmpire == start && Positions(w) == pos && w.client == start, n + ": empire, positions and client unchanged");
				check(es::MaySelectCharacter(w.session) == (start != 0), n + ": character select only with a real empire");
				// an older or broken game that sends it anyway: db's slot filter
				World d = Start(start, 1);
				check(Db(d, 1, r) == es::NOT_COMMITTED && d.dbEmpire == start && Positions(d) == pos, n + ": db filter keeps empire and positions");
			}
		World w = Start(0, 1);
		check(!Create(w), "T4 empire 0 with a character: no new character");
	}

	// T5 the same empire as the session: no-op, no db statement, no state change, no stale answer
	void TestNoop()
	{
		World w = Start(3, 0);
		check(Select(w, 3, R::APPLIED) == es::REQUEST_NOOP && w.statements == 0 && w.sel.eState == es::STATE_IDLE && w.client == 3,
			"T5 same empire, IDLE: no-op, nothing sent, stays IDLE, client shows 3");
		check(Deliver(w, 3) == es::ANSWER_IGNORED && w.session == 3 && w.sel.eState == es::STATE_IDLE, "T5 a stray answer after a no-op is ignored");
		check(Create(w), "T5 after a no-op a character can be created");
		World n = Start(0, 0);
		check(Select(n, 2, R::APPLIED) == es::REQUEST_SEND, "T5 a new account (empire 0) never has a no-op");
	}

	// T6 one select at a time; creation waits for the answer; repeated, late and mismatched answers
	void TestInFlight()
	{
		World w = Start(0, 0);
		check(Select(w, 2, R::APPLIED, false) == es::REQUEST_SEND && w.sel.eState == es::STATE_IN_FLIGHT, "T6 select sent, in flight");
		check(!Create(w) && w.chars.empty(), "T6 no character while the answer has not come (fast client)");
		check(Select(w, 1, R::APPLIED) == es::REQUEST_REFUSE && w.client == 0 && w.statements == 1, "T6 a second select in flight is refused");
		DeliverPending(w);
		check(w.session == 2 && w.client == 2 && w.dbEmpire == 2 && w.sel.eState == es::STATE_IDLE, "T6 the answer commits 2");
		check(Deliver(w, 2) == es::ANSWER_IGNORED && w.session == 2, "T6 a repeated answer is ignored");
		check(Deliver(w, es::NOT_COMMITTED) == es::ANSWER_IGNORED && w.session == 2 && Create(w), "T6 a late failure answer changes nothing");

		World m = Start(0, 0);
		Select(m, 2, R::APPLIED, false);
		m.answers = { 3 };	// an answer that is not for this select
		DeliverPending(m);
		check(m.session == 0 && m.sel.eState == es::STATE_NOT_COMMITTED && !Create(m), "T6 an answer for another empire is not a commit");

		World l = Start(0, 0);
		Select(l, 2, R::APPLIED, false);
		const std::vector<uint8_t> late = l.answers;
		Relog(l);
		for (uint8_t a : late)
			check(Deliver(l, a) == es::ANSWER_IGNORED, "T6 an answer for the previous login is ignored");
		check(l.session == 2 && Consistent(l), "T6 the new login holds what the database holds");
	}

	// T7 every sequence of up to four steps from every start keeps the invariants after each step
	struct Op { int kind; uint8_t e; R r; };	// 0 select now, 1 select later, 2 deliver, 3 create, 4 relog

	void TestExhaustive()
	{
		std::vector<Op> ops;
		for (uint8_t e : { uint8_t(1), uint8_t(2), uint8_t(3) })
			for (R r : kAll)
			{
				ops.push_back({ 0, e, r });
				ops.push_back({ 1, e, r });
			}
		ops.push_back({ 2, 0, R::APPLIED });
		ops.push_back({ 3, 0, R::APPLIED });
		ops.push_back({ 4, 0, R::APPLIED });

		const std::pair<uint8_t, int> starts[] = { { 0, 0 }, { 3, 0 }, { 2, 1 }, { 0, 1 } };
		long n = 0, bad = 0;
		std::string first;
		std::vector<size_t> idx(4, 0);
		for (const auto& st : starts)
			for (idx[0] = 0; idx[0] < ops.size(); ++idx[0])
			for (idx[1] = 0; idx[1] < ops.size(); ++idx[1])
			for (idx[2] = 0; idx[2] < ops.size(); ++idx[2])
			for (idx[3] = 0; idx[3] < ops.size(); ++idx[3])
			{
				World w = Start(st.first, st.second);
				const bool startConsistent = Consistent(w);
				std::string why;
				for (size_t k = 0; k < 4 && why.empty(); ++k)
				{
					const Op& o = ops[idx[k]];
					const uint8_t dbBefore = w.dbEmpire, sessBefore = w.session;
					const auto posBefore = Positions(w);
					const size_t charsBefore = w.chars.size();
					const bool hadChar = w.HasCharacter();
					switch (o.kind)
					{
						case 0: case 1:
						{
							const es::ERequest q = Select(w, o.e, o.r, o.kind == 0);
							if (q == es::REQUEST_SEND && o.kind == 0 && w.sel.eState == es::STATE_NOT_COMMITTED)
							{
								if (Definite(o.r) && w.dbEmpire != dbBefore) why = "I1 definite failure changed the db empire";
								if (w.session != sessBefore) why = "I3 session moved without a commit";
								if (w.client != w.session) why = "I3 client not at the session empire";
							}
							if (q == es::REQUEST_SEND && o.kind == 0 && w.sel.eState == es::STATE_IDLE &&
								!(w.dbEmpire == w.session && w.client == w.session)) why = "I6 commit but db/game/client differ";
							if (hadChar && w.dbEmpire != dbBefore) why = "I4 empire of an account with a character changed";
							break;
						}
						case 2: DeliverPending(w); if (w.sel.eState == es::STATE_IDLE && w.client != w.session) why = "I6 client"; break;
						case 3: Create(w); break;
						case 4: Relog(w); break;
					}
					if (Positions(w).size() >= posBefore.size() &&
						!std::equal(posBefore.begin(), posBefore.end(), Positions(w).begin())) why = "I2 a character position changed";
					if (w.chars.size() > charsBefore && w.chars.back().createdEmpire != w.dbEmpire) why = "I7 character created at another empire than the database";
					if (startConsistent && !Consistent(w)) why = "I7 database inconsistent (RB-26)";
				}
				++n;
				if (!why.empty() && bad++ == 0)
					first = why;
			}
		check(bad == 0, "T7 " + std::to_string(n) + " sequences keep I1-I7" + (bad ? " (first: " + first + ")" : ""));
	}

	// T8 the same checks find RB-26 BEFORE in the old flow (the test can fail)
	void TestLegacyFails()
	{
		World w = Start(0, 0);
		LegacySelect(w, 2, R::PERMANENT);	// the RB-26 fault: 1644
		check(w.session == 2 && w.client == 2 && w.dbEmpire == 0, "T8 old flow: session and client 2, db 0");
		LegacyCreate(w);
		check(!Consistent(w), "T8 old flow: character created at empire 2, db empire 0 (RB-26 BEFORE)");
		Relog(w);
		check(w.session == 0 && w.HasCharacter(), "T8 old flow: relog loads empire 0 next to a character");
		const auto pos = Positions(w);
		LegacySelect(w, 1, R::APPLIED);	// the forced empire window, normal client
		check(w.dbEmpire == 1 && Positions(w) != pos, "T8 old flow: a new choice changes the empire and moves the character");
		World d = Start(0, 0);
		LegacySelect(d, 0, R::APPLIED);
		check(!d.closed && d.dbEmpire == 0 && d.statements == 1, "T8 old flow: empire 0 from the client is accepted and written");
	}
}

int main()
{
	TestDomain();
	TestNewAccount();
	TestReselectEmptyAccount();
	TestAccountWithCharacter();
	TestNoop();
	TestInFlight();
	TestExhaustive();
	TestLegacyFails();

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
