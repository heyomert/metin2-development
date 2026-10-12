// TEST TOOL ONLY (no runtime code). d27 guild master change: the decisions of
// server-src/src/common/guild_master_change.h, tested as is (db and game use the same header). A small model of the
// DB rows and of one core's memory runs the db compare-and-set + grade steps and the game refresh in the order the real
// code runs them; the model only stores values, every decision comes from the header.
//
//   c++ -std=c++20 -I server-src/src -o test-guild-master-change tools/guild/test-guild-master-change.cpp && ./test-guild-master-change
#include "common/guild_master_change.h"

#include <cstdio>
#include <map>
#include <string>

namespace gmc = guild_master_change;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	constexpr uint32_t A = 101, B = 102, C = 103, D = 104;

	enum class Sql { APPLIED, NOT_DELIVERED, AMBIGUOUS, PERMANENT };

	// guild row + guild_member rows of one guild (pid -> grade)
	struct Db
	{
		uint32_t master = A;
		std::map<uint32_t, uint8_t> grade{ { A, 1 }, { B, 5 }, { C, 5 } };
		Sql casResult = Sql::APPLIED;			// what the compare-and-set statement reports
		bool casExecuted = true;				// for AMBIGUOUS: whether the server executed it
		bool failGradeFor[2] = { false, false };	// grade UPDATE to (0) / from (1) reports an error, not executed
		int gradeStatements = 0;
	};

	// db CGuildManager::ChangeMaster after the guild lookup
	void DbChangeMaster(Db& db, uint32_t from, uint32_t to)
	{
		const bool matched = db.master == from;
		bool executed = db.casResult == Sql::APPLIED || (db.casResult == Sql::AMBIGUOUS && db.casExecuted);

		if (executed && matched)
			db.master = to;

		const uint32_t affected = (db.casResult == Sql::APPLIED && matched && from != to) ? 1 : 0;

		if (!gmc::MasterChanged(db.casResult == Sql::APPLIED, affected))
			return;

		const uint32_t pid[2] = { to, from };
		const uint8_t value[2] = { gmc::LEADER_GRADE, gmc::DEMOTED_GRADE };

		for (int i = 0; i < 2; ++i)
		{
			++db.gradeStatements;
			if (db.failGradeFor[i])
				continue;
			auto it = db.grade.find(pid[i]);	// WHERE pid=? AND guild_id=?
			if (it != db.grade.end())
				it->second = value[i];
		}
	}

	// one core: guild master + members it has loaded
	struct Mem
	{
		uint32_t master = A;
		std::map<uint32_t, uint8_t> grade{ { A, 1 }, { B, 5 }, { C, 5 } };
		uint32_t anomalies = 0;
		bool otherMaster = false;
	};

	// The refresh SELECT (pid filter in ON): one row per member found, or one row with NULL member columns
	gmc::SRefresh Select(const Db& db, uint32_t from, uint32_t to)
	{
		gmc::SRefresh r;
		bool any = false;
		for (uint32_t pid : { from, to })
		{
			auto it = db.grade.find(pid);
			if (it != db.grade.end() && !(pid == to && to == from && any))
			{
				gmc::AddRow(r, from, to, db.master, pid, it->second);
				any = true;
			}
		}
		if (!any)
			gmc::AddRow(r, from, to, db.master, 0, 0);
		return r;
	}

	// game CGuild::ApplyMasterChangeRefresh
	void Apply(Mem& m, const gmc::SRefresh& r, uint32_t from, uint32_t to)
	{
		m.master = r.dwMaster;
		if (gmc::KnowsMembers(from, to))
		{
			const bool inDb[2] = { r.bFrom, r.bTo };
			const uint8_t dbGrade[2] = { r.bFromGrade, r.bToGrade };
			const uint32_t pid[2] = { from, to };
			for (int i = 0; i < 2; ++i)
			{
				auto it = m.grade.find(pid[i]);
				uint8_t out = 0;
				if (gmc::RefreshedGrade(it != m.grade.end(), inDb[i], dbGrade[i], out))
					it->second = out;
			}
			m.anomalies = gmc::Anomalies(r, from, to);
			m.otherMaster = gmc::OtherMaster(r, from, to);
		}
	}

	// db request + ACK + refresh on one core
	void Transfer(Db& db, Mem& m, uint32_t from, uint32_t to)
	{
		DbChangeMaster(db, from, to);
		Apply(m, Select(db, from, to), from, to);
	}

	bool SameAsDb(const Mem& m, const Db& db)
	{
		if (m.master != db.master)
			return false;
		for (auto& [pid, g] : m.grade)
		{
			auto it = db.grade.find(pid);
			if (it == db.grade.end() || it->second != g)
				return false;
		}
		return true;
	}
}

int main()
{
	// MasterChanged: the only case the grades move in
	check(gmc::MasterChanged(true, 1), "CAS APPLIED + 1 row -> master changed");
	check(!gmc::MasterChanged(true, 0), "CAS APPLIED + 0 rows (master is no longer from) -> not changed");
	check(!gmc::MasterChanged(false, 0), "CAS not APPLIED (NOT_DELIVERED/PERMANENT/AMBIGUOUS) -> not changed");
	check(!gmc::MasterChanged(false, 1), "CAS not APPLIED even with a stale count -> not changed");

	{
		Db db; Mem m;
		Transfer(db, m, A, B);
		check(db.master == B && db.grade[B] == 1 && db.grade[A] == 15, "applied: DB master B, B grade 1, A grade 15");
		check(SameAsDb(m, db) && m.anomalies == 0 && !m.otherMaster, "applied: memory converges to the DB, no anomaly");
	}
	{
		Db db; Mem m;
		Transfer(db, m, A, B);
		const int statements = db.gradeStatements;
		Transfer(db, m, A, C);	// a second request that still names A
		check(db.master == B && db.grade[C] == 5 && db.grade[B] == 1 && db.gradeStatements == statements,
				"stale second request A->C: CAS 0 rows, no grade statement, B stays master");
		check(SameAsDb(m, db) && m.master == B && m.anomalies == 0, "stale second request: memory still B, consistent");
	}
	for (Sql s : { Sql::NOT_DELIVERED, Sql::PERMANENT })
	{
		Db db; Mem m;
		db.casResult = s;
		Transfer(db, m, A, B);
		check(db.master == A && db.grade[A] == 1 && db.grade[B] == 5 && db.gradeStatements == 0,
				"CAS failed before/at the server: nothing written, no grade statement");
		check(SameAsDb(m, db) && m.master == A && m.anomalies == 0, "CAS failed: memory keeps A, consistent");
	}
	{
		Db db; Mem m;
		db.casResult = Sql::AMBIGUOUS;
		db.casExecuted = false;
		Transfer(db, m, A, B);
		check(db.master == A && db.gradeStatements == 0 && SameAsDb(m, db) && m.anomalies == 0,
				"AMBIGUOUS, not executed: grades skipped, memory A = DB");
	}
	{
		Db db; Mem m;
		db.casResult = Sql::AMBIGUOUS;
		db.casExecuted = true;	// executed before the refresh read (R5: if it commits after the read, memory keeps A)
		Transfer(db, m, A, B);
		check(db.master == B && db.grade[B] == 5 && db.grade[A] == 1 && db.gradeStatements == 0,
				"AMBIGUOUS, executed: master B, grades not moved (d27-b class, not a new path)");
		check(SameAsDb(m, db) && m.master == B && m.grade[B] == 5 && m.grade[A] == 1,
				"AMBIGUOUS, executed: memory takes the DB values, not the wanted grades");
		check(m.anomalies == (gmc::ANOMALY_MASTER_NOT_LEADER | gmc::ANOMALY_OTHER_LEADER),
				"AMBIGUOUS, executed: master not leader + old master still leader reported");
	}
	{
		Db db; Mem m;
		db.failGradeFor[0] = true;	// to's grade statement fails
		Transfer(db, m, A, B);
		check(db.master == B && db.grade[B] == 5 && db.grade[A] == 15, "partial grade: master B, B grade not written");
		check(SameAsDb(m, db) && m.grade[B] == 5 && m.anomalies == gmc::ANOMALY_MASTER_NOT_LEADER,
				"partial grade: memory B grade 5 (DB), not the wanted 1; anomaly reported");
	}
	{
		Db db; Mem m;
		db.failGradeFor[1] = true;	// from's grade statement fails
		Transfer(db, m, A, B);
		check(SameAsDb(m, db) && m.grade[A] == 1 && m.anomalies == gmc::ANOMALY_OTHER_LEADER,
				"partial grade (from): memory A grade 1 as in the DB; old master still leader reported");
	}
	{
		// Third master: another core's request B->D was applied before this core's refresh for A->B read the DB
		Db db; Mem m;
		db.grade[D] = 5; m.grade[D] = 5;
		DbChangeMaster(db, A, B);
		DbChangeMaster(db, B, D);
		Apply(m, Select(db, A, B), A, B);
		check(m.master == D && m.grade[A] == db.grade[A] && m.grade[B] == db.grade[B],
				"third master: memory takes D from the DB (the master Load gave), A and B grades from the DB");
		check(m.anomalies == 0 && m.otherMaster, "third master: not an anomaly, reported as a later change");
		Apply(m, Select(db, B, D), B, D);
		check(m.master == D && SameAsDb(m, db) && m.anomalies == 0, "third master: the later ACK keeps D");
	}
	{
		// ABA: A->B, B->A, then a request from A to C made before B->A: A is master again, so it applies
		Db db; Mem m;
		Transfer(db, m, A, B);
		Transfer(db, m, B, A);
		Transfer(db, m, A, C);
		check(db.master == C && SameAsDb(m, db) && m.anomalies == 0,
				"ABA: the request runs on A's current authority (freshness needs an op id, deferred)");
	}
	{
		// to has no member row in the DB (removed, the removal not yet seen by this core)
		Db db; Mem m;
		db.grade.erase(B);
		Transfer(db, m, A, B);
		check(db.master == B && db.grade[A] == 15, "to removed: CAS applies, to's grade statement changes 0 rows");
		check(m.master == B && m.grade.count(B) && m.grade[B] == 5, "to removed: memory keeps the member (not removed here)");
		check(m.anomalies == gmc::ANOMALY_MASTER_NOT_MEMBER, "to removed: master not member reported");
	}
	{
		// to in the DB but not in this core's memory: not added
		Db db; Mem m;
		m.grade.erase(B);
		Transfer(db, m, A, B);
		check(m.master == B && !m.grade.count(B), "member missing from memory: never synthesized");
	}
	{
		// A db without this change sends from=to=0 in the ACK
		Db db; Mem m;
		DbChangeMaster(db, A, B);
		Apply(m, Select(db, 0, 0), 0, 0);
		check(m.master == B && m.grade[B] == 5 && m.anomalies == 0, "old db ACK (0,0): master refreshed, grades left");
	}
	{
		// from == to (S4 refuses it in game; db still changes nothing)
		Db db; Mem m;
		Transfer(db, m, A, A);
		check(db.master == A && db.grade[A] == 1 && db.gradeStatements == 0 && SameAsDb(m, db),
				"from == to: CAS 0 changed rows, no grade statement, A keeps grade 1");
	}

	// Refresh SELECT shapes
	{
		gmc::SRefresh r;
		check(!r.bGuild, "0 rows: no guild");
		gmc::AddRow(r, A, B, A, 0, 0);
		check(r.bGuild && r.dwMaster == A && !r.bFrom && !r.bTo, "1 row, NULL member: guild only");
		check(gmc::Anomalies(r, A, B) == gmc::ANOMALY_MASTER_NOT_MEMBER, "master A without a member row reported");
	}
	{
		gmc::SRefresh r;
		gmc::AddRow(r, A, B, B, B, 1);
		check(r.bTo && r.bToGrade == 1 && !r.bFrom, "1 row, member to");
		check(gmc::Anomalies(r, A, B) == 0, "new master leader, old master row missing: no anomaly");
		gmc::AddRow(r, A, B, B, A, 15);
		check(r.bFrom && r.bFromGrade == 15 && gmc::Anomalies(r, A, B) == 0, "2 rows: consistent transfer");
		gmc::AddRow(r, A, B, B, C, 1);
		check(r.bFromGrade == 15 && r.bToGrade == 1, "a pid that is neither member is ignored");
	}
	{
		uint8_t out = 7;
		check(!gmc::RefreshedGrade(false, true, 1, out) && out == 7, "not in memory -> left alone");
		check(!gmc::RefreshedGrade(true, false, 1, out) && out == 7, "not in DB -> left alone");
		check(gmc::RefreshedGrade(true, true, 3, out) && out == 3, "in both -> DB grade");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
