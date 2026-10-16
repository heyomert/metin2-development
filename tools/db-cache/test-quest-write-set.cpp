// TEST TOOL ONLY (no runtime code). Step 2b-2: server-src/src/common/quest_write_set.h tested as is (db uses the same
// header). A model of db's quest path runs on top of it: one FIFO connection (results in order), a server that executes or
// refuses each statement (AMBIGUOUS may have executed, applied before the next statement on the key), loads that merge the
// set over the database rows, retries on the player flush interval, character delete. The pre-2b-2 behaviour (result
// ignored) is modelled too, so the RB-24 BEFORE loss shows up next to the fix.
//
//   c++ -std=c++20 -I server-src/src -o test-quest-write-set tools/db-cache/test-quest-write-set.cpp && ./test-quest-write-set
#include "common/quest_write_set.h"

#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace qw = quest_write;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	// TQuestTable's field names and sizes (common/tables.h); the header only needs these
	struct Row
	{
		uint32_t dwPID;
		char szName[32 + 1];
		char szState[64 + 1];
		int32_t lValue;
	};

	enum class Sql { APPLIED, PERMANENT, NOT_DELIVERED, AMB_NO, AMB_YES };

	struct Db
	{
		std::map<qw::Key, int32_t> rows;	// value of each stored row (absent = no row)
		void Apply(const qw::Key& k, int32_t v) { if (v == 0) rows.erase(k); else rows[k] = v; }
		std::vector<Row> Select(uint32_t pid) const
		{
			std::vector<Row> v;
			for (const auto& kv : rows)
				if (kv.first.pid == pid)
				{
					Row r{};
					r.dwPID = pid;
					std::snprintf(r.szName, sizeof(r.szName), "%s", kv.first.name.c_str());
					std::snprintf(r.szState, sizeof(r.szState), "%s", kv.first.state.c_str());
					r.lValue = kv.second;
					v.push_back(r);
				}
			return v;
		}
	};

	struct World
	{
		bool legacy = false;		// pre-2b-2: write sent, result ignored, load reads the database only
		qw::Set set;
		Db db;
		std::deque<qw::Write> queue;
		std::deque<std::pair<qw::Write, Sql>> results;
		std::deque<Sql> outcomes;
		bool lateValid = false;
		qw::Write late{};
		long sent = 0;
		long stale = 0;
		time_t now = 1000;

		void Save(uint32_t pid, const std::string& name, const std::string& state, int32_t value)
		{
			qw::Key k{ pid, name, state };
			if (legacy || !qw::Set::Tracks(pid))
			{
				queue.push_back(qw::Write{ k, value, cache_flush::Token{ 0, 0 } });
				++sent;
				return;
			}
			queue.push_back(set.Save(k, value, now));
			++sent;
		}
		void ExecuteOne()
		{
			if (lateValid) { db.Apply(late.key, late.value); lateValid = false; }
			qw::Write w = queue.front();
			queue.pop_front();
			Sql o = Sql::APPLIED;
			if (!outcomes.empty()) { o = outcomes.front(); outcomes.pop_front(); }
			if (o == Sql::APPLIED)
				db.Apply(w.key, w.value);
			if (o == Sql::AMB_YES) { late = w; lateValid = true; }
			results.emplace_back(w, o);
		}
		void DeliverOne()
		{
			auto [w, o] = results.front();
			results.pop_front();
			if (legacy || w.token.seq == 0)
				return;
			if (!set.OnResult(w.key, w.token, o == Sql::APPLIED))
				++stale;
		}
		void Run() { while (!queue.empty()) ExecuteOne(); while (!results.empty()) DeliverOne(); if (lateValid) { db.Apply(late.key, late.value); lateValid = false; } }
		void Tick(time_t interval = 420)	// the per-second pass
		{
			if (legacy)
				return;
			for (const qw::Write& w : set.DueRetries(now, interval))
			{
				queue.push_back(w);
				++sent;
			}
		}
		// load: the SELECT runs after everything queued before it (FIFO), then the merge
		std::vector<Row> Load(uint32_t pid)
		{
			Run();
			std::vector<Row> rows = db.Select(pid);
			if (!legacy)
				set.MergeInto(pid, rows);
			return rows;
		}
	};

	int32_t ValueOf(const std::vector<Row>& rows, const std::string& name, const std::string& state)
	{
		for (const Row& r : rows)
			if (name == r.szName && state == r.szState)
				return r.lValue;
		return 0;
	}

	const int32_t V0 = -596781658;	// main_quest_lv1 gotoinfomation (RB-24 baseline)
	const int32_t V1 = -1147521841;
	const int32_t V2 = 668443392;

	World Fresh(bool legacy = false)
	{
		World w;
		w.legacy = legacy;
		w.db.rows[qw::Key{ 36, "main_quest_lv1", "__status" }] = V0;
		w.db.rows[qw::Key{ 36, "other", "__status" }] = 5;
		w.db.rows[qw::Key{ 37, "main_quest_lv1", "__status" }] = V0;
		return w;
	}

	void TestBasics()
	{
		{
			World w = Fresh(true);	// RB-24 BEFORE
			w.Save(36, "main_quest_lv1", "__status", V1);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			check(ValueOf(w.Load(36), "main_quest_lv1", "__status") == V0, "Q0 before the fix: refused quest save, the load returns the old step (RB-24 BEFORE)");
		}
		{
			World w = Fresh();
			for (int i = 0; i < 5; ++i)
			{
				w.Save(36, "main_quest_lv1", "__status", V1 + i);
				w.Run();
			}
			check(w.sent == 5 && w.set.Size() == 0 && w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V1 + 4,
				"Q1 success path: one write per changed flag (5 saves, 5 writes), nothing kept, database current");
		}
		{
			World w = Fresh();
			w.Save(36, "main_quest_lv1", "__status", V1);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			check(w.set.Size() == 1 && w.set.FailedCount() == 1, "Q2 refused save: kept, counted as failed");
			check(ValueOf(w.Load(36), "main_quest_lv1", "__status") == V1, "Q3 relog while refused: the load returns the newest value (merged over the old row)");
			check(w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V0, "Q4 the database still holds the old value");
			w.now += 420;
			w.Tick();
			check(w.queue.empty(), "Q5 no retry before the interval has passed (420 s since the send is not > 420)");
			w.now += 1;
			w.Tick();
			check(w.queue.size() == 1 && w.queue.front().value == V1, "Q6 after the interval: one retry with the current value");
			w.Run();
			check(w.set.Size() == 0 && w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V1 && w.set.FailedCount() == 0,
				"Q7 retry APPLIED: entry dropped, database current");
		}
	}

	void TestSuccessive()
	{
		{
			World w = Fresh();
			w.Save(36, "main_quest_lv1", "__status", V1);
			w.Save(36, "main_quest_lv1", "__status", V2);	// v2 sent before v1's result
			w.ExecuteOne();
			w.DeliverOne();	// v1 APPLIED
			check(w.set.Size() == 1, "S1 older APPLIED with the newer write in flight: entry kept");
			check(ValueOf(w.Load(36), "main_quest_lv1", "__status") == V2 && w.set.Size() == 0, "S2 newer APPLIED: database and load have the newest value, entry dropped");
		}
		for (Sql o : { Sql::PERMANENT, Sql::NOT_DELIVERED, Sql::AMB_NO, Sql::AMB_YES })
		{
			World w = Fresh();
			w.Save(36, "main_quest_lv1", "__status", V1);
			w.Save(36, "main_quest_lv1", "__status", V2);
			w.outcomes = { o, Sql::APPLIED };
			w.Run();
			const std::string name = o == Sql::PERMANENT ? "PERMANENT" : o == Sql::NOT_DELIVERED ? "NOT_DELIVERED" : o == Sql::AMB_NO ? "AMBIGUOUS (not executed)" : "AMBIGUOUS (applied late)";
			check(w.set.Size() == 1 && w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V2,
				"S3 older " + name + " then newer APPLIED: newest value in the database, entry kept for one confirming write");
			check(ValueOf(w.Load(36), "main_quest_lv1", "__status") == V2, "S4 " + name + ": the load returns the newest value");
			w.now += 421;
			w.Tick();
			check(w.queue.size() == 1 && w.queue.front().value == V2, "S5 " + name + ": the confirming write carries the newest value, never the old one");
			w.Run();
			check(w.set.Size() == 0 && w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V2, "S6 " + name + ": confirmed, dropped");
		}
		{
			World w = Fresh();
			w.Save(36, "main_quest_lv1", "__status", V1);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			w.Save(36, "main_quest_lv1", "__status", V2);	// the player changes it again while the first is refused
			w.Run();
			check(w.set.Size() == 0 && w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V2, "S7 a new change after a refusal is written at once and confirms the entry");
		}
	}

	void TestStale()
	{
		World w = Fresh();
		w.Save(36, "main_quest_lv1", "__status", V1);	// token of generation 1
		w.ExecuteOne();
		w.set.DropPid(36);
		w.Save(36, "main_quest_lv1", "__status", V2);	// re-created: generation 2, same flush number 1
		w.outcomes = { Sql::APPLIED };
		w.DeliverOne();	// the old generation's result arrives
		check(w.stale == 1 && w.set.Size() == 1, "G1 result of a dropped entry is stale; the re-created entry (same flush number) is untouched");
		w.Run();
		check(w.set.Size() == 0 && w.db.rows.at(qw::Key{ 36, "main_quest_lv1", "__status" }) == V2, "G2 the new entry is confirmed only by its own result");

		qw::Set s;
		qw::Write a = s.Save(qw::Key{ 36, "q", "s" }, 3, 0);
		check(!s.OnResult(qw::Key{ 36, "q", "s" }, cache_flush::Token{ a.token.gen, a.token.seq + 1 }, true) && s.Size() == 1,
			"G3 unknown flush number: refused, entry unchanged");
		check(!s.OnResult(qw::Key{ 36, "q", "other" }, a.token, true) && s.Size() == 1, "G4 result for another key: refused");
	}

	void TestMerge()
	{
		{
			World w = Fresh();
			w.Save(36, "main_quest_lv1", "__status", 0);	// DELETE refused
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			std::vector<Row> rows = w.Load(36);
			check(ValueOf(rows, "main_quest_lv1", "__status") == 0 && rows.size() == 1 && ValueOf(rows, "other", "__status") == 5,
				"M1 value 0 (DELETE) refused: the load drops that row, keeps the others");
			w.now += 421;
			w.Tick();
			check(w.queue.size() == 1 && w.queue.front().value == 0, "M2 the retry is the DELETE again");
			w.Run();
			check(!w.db.rows.count(qw::Key{ 36, "main_quest_lv1", "__status" }) && w.set.Size() == 0, "M3 DELETE applied: row gone, entry dropped");
		}
		{
			World w = Fresh();
			w.Save(36, "brand_new", "step", 7);	// a flag the database never had
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			std::vector<Row> rows = w.Load(36);
			check(ValueOf(rows, "brand_new", "step") == 7 && rows.size() == 3 && rows.back().dwPID == 36, "M4 refused new flag: the load adds the row for its character");
		}
		{
			World w;	// character with no quest row at all
			w.Save(40, "main_quest_lv1", "__status", V1);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			std::vector<Row> rows = w.Load(40);
			check(rows.size() == 1 && ValueOf(rows, "main_quest_lv1", "__status") == V1, "M5 empty database result: the pending value is still loaded");
		}
		{
			World w = Fresh();
			w.Save(36, "main_quest_lv1", "__status", V1);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			std::vector<Row> other = w.Load(37);
			check(other.size() == 1 && ValueOf(other, "main_quest_lv1", "__status") == V0, "M6 another character's load is not touched");
		}
		{
			qw::Set s;
			std::string longName(100, 'n'), longState(100, 's');
			qw::Write wr = s.Save(qw::Key{ 36, longName, longState }, 9, 0);
			s.OnResult(wr.key, wr.token, false);
			std::vector<Row> rows;
			s.MergeInto(36, rows);
			check(rows.size() == 1 && std::strlen(rows[0].szName) == 32 && std::strlen(rows[0].szState) == 64, "M7 over-long names are cut to the row's buffers (terminated)");
		}
	}

	void TestScope()
	{
		World w = Fresh();
		check(!qw::Set::Tracks(0) && qw::Set::Tracks(36), "P1 pid 0 (global event flags) is never tracked");
		w.Save(0, "event", "", 1);
		w.outcomes = { Sql::PERMANENT };
		w.Run();
		check(w.set.Size() == 0, "P2 a refused pid 0 write leaves nothing in the set (db's own path, out of scope)");

		World d = Fresh();
		d.Save(36, "main_quest_lv1", "__status", V1);
		d.outcomes = { Sql::PERMANENT };
		d.Run();
		d.set.DropPid(36);	// character delete
		d.db.rows.erase(qw::Key{ 36, "main_quest_lv1", "__status" });
		d.db.rows.erase(qw::Key{ 36, "other", "__status" });
		d.now += 10000;
		d.Tick();
		check(d.queue.empty() && d.set.Size() == 0 && d.Load(36).empty(), "D1 character delete: nothing of the pid is written again, no row comes back");
		check(d.set.Size() == 0 && d.Load(37).size() == 1, "D2 other characters keep their rows");
	}

	void TestPacing()
	{
		World w = Fresh();
		w.Save(36, "main_quest_lv1", "__status", V1);
		std::vector<time_t> sends{ w.now };
		for (int t = 1; t <= 1800; ++t)
		{
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			w.now += 1;
			const long before = w.sent;
			w.Tick();
			if (w.sent != before)
				sends.push_back(w.now);
		}
		bool spaced = true;
		for (size_t i = 1; i < sends.size(); ++i)
			spaced = spaced && sends[i] - sends[i - 1] > 420;
		check(spaced && sends.size() >= 4 && sends.size() <= 1800 / 420 + 1 && w.set.Size() == 1,
			"R1 always refused for 1800 s: " + std::to_string(sends.size()) + " writes, each > 420 s apart, entry kept (no tight loop, never discarded)");
	}

	void TestShutdown()
	{
		qw::Set s;
		qw::Write a = s.Save(qw::Key{ 36, "a", "x" }, 1, 0);
		s.Save(qw::Key{ 36, "b", "x" }, 2, 0);
		qw::Write c = s.Save(qw::Key{ 38, "a", "x" }, 3, 0);
		s.OnResult(a.key, a.token, true);	// confirmed
		s.OnResult(c.key, c.token, false);	// refused
		std::vector<std::pair<uint32_t, size_t>> rep;
		s.ForEachUnconfirmedPid([&rep](uint32_t pid, size_t n) { rep.emplace_back(pid, n); });
		check(rep.size() == 2 && rep[0] == std::make_pair(36u, (size_t) 1) && rep[1] == std::make_pair(38u, (size_t) 1),
			"X1 shutdown report: unconfirmed writes per character (the confirmed one is gone)");
	}

	// Every interleaving of 1..3 changes of one flag, every outcome per statement, the connection advancing 0..2 statements
	// between changes; loads after every resolved point; retries until done
	void TestExhaustive()
	{
		const Sql outs[] = { Sql::APPLIED, Sql::PERMANENT, Sql::AMB_NO, Sql::AMB_YES };
		long cases = 0, bad = 0;
		for (int k = 1; k <= 3; ++k)
		{
			const int nStmt = k + 2;
			int combos = 1;
			for (int i = 0; i < nStmt; ++i)
				combos *= 4;
			for (int c = 0; c < combos; ++c)
				for (int adv = 0; adv < 9; ++adv)
				{
					World w;
					int cc = c;
					for (int i = 0; i < nStmt; ++i) { w.outcomes.push_back(outs[cc % 4]); cc /= 4; }
					const int a[2] = { adv % 3, adv / 3 };
					int32_t newest = 0;
					int violations = 0;
					for (int i = 1; i <= k; ++i)
					{
						newest = 100 + i;
						w.Save(36, "q", "s", newest);
						if (i < k)
							for (int s = 0; s < a[i - 1] && !w.queue.empty(); ++s)
							{
								w.ExecuteOne();
								w.DeliverOne();
							}
					}
					if (ValueOf(w.Load(36), "q", "s") != newest) ++violations;	// load merged with the set
					for (int n = 0; n < 20 && w.set.Size(); ++n)
					{
						w.now += 421;
						w.Tick();
						if (ValueOf(w.Load(36), "q", "s") != newest) ++violations;
					}
					if (w.set.Size() || w.db.rows.at(qw::Key{ 36, "q", "s" }) != newest) ++violations;
					++cases;
					bad += violations ? 1 : 0;
				}
		}
		check(bad == 0, "E1 " + std::to_string(cases) + " interleavings: older results never lower the newest value, every load returns it, retries end with it in the database and the set empty");
	}
}

int main()
{
	TestBasics();
	TestSuccessive();
	TestStale();
	TestMerge();
	TestScope();
	TestPacing();
	TestShutdown();
	TestExhaustive();
	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
