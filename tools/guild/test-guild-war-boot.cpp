// TEST TOOL ONLY (no runtime code). A-17 d28 guild war reservations at db start: the boot order of
// server-src/src/db/GuildWarBoot.h with the bet read of server-src/src/db/StartupRead.h, run as is against scripted SQL
// outcomes and a model of the reservation rows, their bets and the refunds (item_award) a draw writes. The boot before this
// change is modelled too (Legacy*) and must fail the same checks: it finds the RB-28 BEFORE state (a failed bet SELECT
// taken as "no bet", the reservation closed without refund).
//
//   c++ -std=c++20 -I server-src/src -o test-guild-war-boot tools/guild/test-guild-war-boot.cpp && ./test-guild-war-boot
#include "db/GuildWarBoot.h"
#include "db/StartupRead.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

// Same enumerators, in the same order, as server-src/src/libsql/AsyncSQL.h
enum class ESQLResult : uint8_t { APPLIED, NOT_DELIVERED, ROLLED_BACK, AMBIGUOUS, PERMANENT, UNEXECUTED_AT_QUIT };
enum class ESQLPolicy : uint8_t
{
	NONE, TRANSIENT_CONNECTION, RETRYABLE_AFTER_PROVEN_ROLLBACK, QUERY_PERMANENT, CONNECTION_CONFIG_FATAL, RESOURCE_LIMIT,
	INTERNAL_PROTOCOL_STATE, AMBIGUOUS_NO_RETRY,
};

namespace gwb = guild_war_boot;
namespace sr = startup_read;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		if (!ok || getenv("VERBOSE"))
			printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	typedef std::map<std::string, unsigned> TBets;	// login -> gold

	struct Msg
	{
		ESQLResult eResult = ESQLResult::APPLIED;
		ESQLPolicy ePolicy = ESQLPolicy::NONE;
		unsigned uiErrno = 0;
		bool bResultSet = true;
		TBets rows;
	};

	Msg Applied(const TBets& rows) { Msg m; m.rows = rows; return m; }
	Msg Failed(ESQLResult r, ESQLPolicy p, unsigned e)
	{
		Msg m;
		m.eResult = r; m.ePolicy = p; m.uiErrno = e; m.bResultSet = false;
		m.rows = { { "poison", 999999 } };	// must never reach a bet list
		return m;
	}
	const Msg kKilled = Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1317);	// RB-28 injection
	const Msg kDown = Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002);
	const Msg kMissing = Failed(ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1146);
	const Msg kSync = Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2014);

	struct Row
	{
		unsigned id;
		bool bInProgress;			// started=1, winner=-1
		long long llSecondsLeft;
		TBets dbBets;				// what guild_war_bet holds for it
		std::vector<Msg> script;	// outcomes of its bet SELECT, in order (empty = applied with dbBets); the last repeats
		// model state
		bool bClosed = false;		// started=1, winner=0 written
		bool bKept = false;
		TBets memBets;				// mapBet
		unsigned uiQueries = 0;
	};

	struct World
	{
		std::vector<Row> rows;
		std::vector<std::pair<std::string, unsigned>> awards;	// item_award rows a draw wrote
		unsigned uiSlept = 0;
		unsigned uiStopAtSecond = ~0u;
		bool bBooted = false;

		bool LoadBets(Row& r)
		{
			const sr::EOutcome o = sr::Read(
				[&r]() {
					Msg m = r.script.empty() ? Applied(r.dbBets) : r.script[r.uiQueries < r.script.size() ? r.uiQueries : r.script.size() - 1];
					++r.uiQueries;
					return m;
				},
				[](const Msg& m) { return sr::Classify(m.eResult, m.ePolicy, m.uiErrno, m.bResultSet); },
				[&r](Msg& m) { for (const auto& b : m.rows) r.memBets[b.first] = b.second; },
				[this]() { return uiSlept >= uiStopAtSecond || uiSlept > 100000; },
				[this]() { ++uiSlept; },
				[](sr::EEvent, unsigned, unsigned, const Msg*) {});
			return o == sr::OUTCOME_LOADED;
		}

		void Draw(Row& r)	// CGuildWarReserve::Draw: close, then refund every bet in memory
		{
			r.bClosed = true;
			for (const auto& b : r.memBets)
				awards.push_back(b);
		}

		void Go()
		{
			bBooted = gwb::Boot(rows,
				[this](Row& r) { return LoadBets(r); },
				[](const Row& r) { return gwb::ActionFor(r.bInProgress, r.llSecondsLeft); },
				[this](Row& r) { Draw(r); },
				[](Row& r) { r.bKept = true; });
		}

		unsigned Refunded(const std::string& login) const
		{
			unsigned n = 0;
			for (const auto& a : awards)
				if (a.first == login)
					n += a.second;
			return n;
		}
	};

	// The boot before this change: one SELECT per reservation, rows read only when uiNumRows is not 0, then draw or keep
	struct LegacyWorld : World
	{
		void Go()
		{
			for (Row& r : rows)
			{
				const Msg m = r.script.empty() ? Applied(r.dbBets) : r.script[0];
				if (m.bResultSet && !m.rows.empty())
					for (const auto& b : m.rows)
						r.memBets[b.first] = b.second;
				if (r.bInProgress || r.llSecondsLeft < 0)
					Draw(r);
				else
					r.bKept = true;
			}
			bBooted = true;
		}
	};

	Row MakeRow(unsigned id, bool bInProgress, long long llLeft, TBets bets, std::vector<Msg> script = {})
	{
		Row r;
		r.id = id; r.bInProgress = bInProgress; r.llSecondsLeft = llLeft; r.dbBets = bets; r.script = script;
		return r;
	}
}

int main()
{
	// ---- K: the draw/keep rule (unchanged) ----
	check(gwb::ActionFor(true, 3600) == gwb::ACTION_DRAW, "K1 in progress, time ahead -> draw");
	check(gwb::ActionFor(true, -10) == gwb::ACTION_DRAW, "K2 in progress, time passed -> draw");
	check(gwb::ActionFor(false, -1) == gwb::ACTION_DRAW, "K3 pending, time passed -> draw");
	check(gwb::ActionFor(false, 0) == gwb::ACTION_KEEP, "K4 pending, starts now -> keep (as before: < 0 only)");
	check(gwb::ActionFor(false, 3600) == gwb::ACTION_KEEP, "K5 pending, ahead -> keep");

	const TBets kB1 = { { "pr2b", 10000 } };
	const TBets kB2 = { { "pr2b", 10000 }, { "other", 30000 } };

	// ---- N: normal boot ----
	{
		World w;
		w.rows = { MakeRow(1, true, 100, kB1), MakeRow(4, false, -3600, kB1), MakeRow(5, false, 7200, kB2) };
		w.Go();
		check(w.bBooted, "N1 all bets read: db starts");
		check(w.rows[0].bClosed && w.rows[1].bClosed && !w.rows[2].bClosed && w.rows[2].bKept, "N2 in progress and overdue drawn, future kept");
		check(w.awards.size() == 2 && w.Refunded("pr2b") == 20000, "N3 every bet of the drawn reservations refunded");
		check(w.rows[2].memBets == kB2, "N4 the kept reservation holds all its bets (later paid or refunded from the full list)");
		World z; z.rows = { MakeRow(4, false, -3600, {}) }; z.Go();
		check(z.bBooted && z.rows[0].bClosed && z.awards.empty(), "N5 a reservation with 0 bets (applied, no row) is drawn with no refund");
	}

	// ---- R: RB-28 (bets of R1 killed once at boot, R2 normal) ----
	{
		World w;
		w.rows = { MakeRow(4, false, -3600, kB1, { kKilled, Applied(kB1) }), MakeRow(5, false, -3600, kB1) };
		w.Go();
		check(w.bBooted && w.rows[0].uiQueries == 2, "R1 the killed bet SELECT is read again (1 s later) and db starts");
		check(w.rows[0].bClosed && w.rows[1].bClosed && w.Refunded("pr2b") == 20000 && w.awards.size() == 2,
				"R2 both reservations drawn and both 10000 bets refunded (BEFORE: R1 not refunded)");
		check(w.uiSlept == 1, "R3 one second of waiting");
		LegacyWorld l;
		l.rows = { MakeRow(4, false, -3600, kB1, { kKilled }), MakeRow(5, false, -3600, kB1) };
		l.Go();
		check(l.rows[0].bClosed && l.Refunded("pr2b") == 10000 && l.awards.size() == 1,
				"R4 legacy model: R1 closed with no refund, only R2 refunded (RB-28 BEFORE)");
	}
	{
		// Killed four times in a row (more than the bounded limit): 1317 comes back, so the read keeps waiting
		World w; w.rows = { MakeRow(4, true, 0, kB2, { kKilled, kKilled, kKilled, kKilled, Applied(kB2) }) }; w.Go();
		check(w.bBooted && w.rows[0].uiQueries == 5 && w.rows[0].bClosed && w.Refunded("pr2b") == 10000 && w.Refunded("other") == 30000,
				"R5 four killed reads, then applied: drawn with every bet refunded");
	}
	{
		// A future reservation: kept only with its full list (BEFORE: kept empty, later paid/refunded from nothing)
		World w; w.rows = { MakeRow(6, false, 7200, kB2, { kDown, kDown, Applied(kB2) }) }; w.Go();
		check(w.bBooted && w.rows[0].bKept && w.rows[0].memBets == kB2, "R6 database away twice, then applied: kept with all its bets");
		LegacyWorld l; l.rows = { MakeRow(6, false, 7200, kB2, { kDown }) }; l.Go();
		check(l.rows[0].bKept && l.rows[0].memBets.empty(), "R7 legacy model: kept with an empty bet list");
	}

	// ---- F: not readable: db does not start, nothing is done for that reservation or the ones after it ----
	{
		World w;
		w.rows = { MakeRow(1, true, 0, kB1), MakeRow(4, false, -3600, kB1, { kMissing }), MakeRow(5, false, -3600, kB1) };
		w.Go();
		check(!w.bBooted, "F1 bet table missing (1146): db does not start");
		check(w.rows[0].bClosed && w.Refunded("pr2b") == 10000, "F2 the reservation before it was handled with its full list");
		check(!w.rows[1].bClosed && !w.rows[1].bKept && w.rows[1].memBets.empty() && w.rows[1].uiQueries == 1,
				"F3 the unreadable one is neither drawn nor kept (stays as it is in the database), read once");
		check(!w.rows[2].bClosed && !w.rows[2].bKept && w.rows[2].uiQueries == 0, "F4 the ones after it are not touched");
		check(w.awards.size() == 1, "F5 no refund written for an unread list");
	}
	{
		World w; w.rows = { MakeRow(4, false, -3600, kB1, { kSync }) }; w.Go();
		check(!w.bBooted && w.rows[0].uiQueries == sr::BOUNDED_ATTEMPTS && !w.rows[0].bClosed && w.awards.empty(),
				"F6 client protocol state every time: 3 attempts, db does not start, nothing drawn");
		World o; o.rows = { MakeRow(4, false, -3600, kB1, { kSync, Applied(kB1) }) }; o.Go();
		check(o.bBooted && o.rows[0].bClosed && o.Refunded("pr2b") == 10000, "F7 one protocol failure, then applied: drawn and refunded");
	}
	{
		World w; w.uiStopAtSecond = 5; w.rows = { MakeRow(4, false, -3600, kB1, { kDown }), MakeRow(5, false, -3600, kB1) }; w.Go();
		check(!w.bBooted && !w.rows[0].bClosed && !w.rows[1].bClosed && w.awards.empty(), "F8 stop requested while waiting: db does not start, nothing drawn");
	}
	{
		// A failed attempt's rows never reach the list
		World w; w.rows = { MakeRow(4, true, 0, kB1, { kKilled, kDown, Applied(kB1) }) }; w.Go();
		check(w.rows[0].memBets == kB1 && w.Refunded("poison") == 0, "F9 rows of failed attempts never enter the bet list");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
