// TEST TOOL ONLY (no runtime code). A-17 d28/d24 guild war reservations at db start: the boot order of
// server-src/src/db/GuildWarBoot.h with the reads of server-src/src/db/StartupRead.h, run as is against scripted SQL
// outcomes and a model of the reservation rows, their bets and the refunds (item_award) a draw writes. The boots before
// these changes are modelled too (Legacy*) and must fail the same checks: they find the RB-28 BEFORE state (a failed bet
// SELECT taken as "no bet", the reservation closed without refund) and the RB-29 BEFORE state (a failed reservation SELECT
// taken as an empty table: its reservations neither drawn nor kept, the other list booted anyway).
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

	// ---- d24: the two reservation SELECTs (in progress, pending) ----
	struct ListMsg
	{
		ESQLResult eResult = ESQLResult::APPLIED;
		ESQLPolicy ePolicy = ESQLPolicy::NONE;
		unsigned uiErrno = 0;
		bool bResultSet = true;
		std::vector<Row> rows;
	};

	ListMsg ListFailed(const Msg& m)
	{
		ListMsg l;
		l.eResult = m.eResult; l.ePolicy = m.ePolicy; l.uiErrno = m.uiErrno; l.bResultSet = false;
		l.rows = { MakeRow(999, false, -1, { { "poison", 999999 } }) };	// must never be booted
		return l;
	}

	struct BootWorld : World
	{
		std::vector<Row> dbLists[gwb::LIST_COUNT];		// what each SELECT returns when applied
		std::vector<Msg> scripts[gwb::LIST_COUNT];		// failed outcomes before it is applied (empty = applied at once)
		bool repeatLast[gwb::LIST_COUNT] = { false, false };	// true: the last scripted failure comes back for ever
		unsigned uiListQueries[gwb::LIST_COUNT] = { 0, 0 };
		std::vector<std::string> ops;					// "Q0", "Q1", "bets N", "draw N", "keep N", in order
		std::vector<unsigned> closed, kept;

		bool ReadList(gwb::EReservationList e, std::vector<Row>& out)
		{
			const sr::EOutcome o = sr::Read(
				[this, e]() {
					const unsigned n = uiListQueries[e]++;
					ops.push_back(e == gwb::LIST_IN_PROGRESS ? "Q0" : "Q1");
					const std::vector<Msg>& sc = scripts[e];
					if (n < sc.size() || (repeatLast[e] && !sc.empty()))
						return ListFailed(sc[n < sc.size() ? n : sc.size() - 1]);
					ListMsg l;
					l.rows = dbLists[e];
					return l;
				},
				[](const ListMsg& m) { return sr::Classify(m.eResult, m.ePolicy, m.uiErrno, m.bResultSet); },
				[&out](ListMsg& m) { for (const Row& r : m.rows) out.push_back(r); },
				[this]() { return uiSlept >= uiStopAtSecond || uiSlept > 100000; },
				[this]() { ++uiSlept; },
				[](sr::EEvent, unsigned, unsigned, const ListMsg*) {});
			return o == sr::OUTCOME_LOADED;
		}

		bool BootList(gwb::EReservationList e, std::vector<Row>& rows)
		{
			return gwb::Boot(rows,
				[this](Row& r) { ops.push_back("bets " + std::to_string(r.id)); return LoadBets(r); },
				[e](const Row& r) { return gwb::ActionFor(e == gwb::LIST_IN_PROGRESS, r.llSecondsLeft); },
				[this](Row& r) { ops.push_back("draw " + std::to_string(r.id)); Draw(r); closed.push_back(r.id); },
				[this](Row& r) { ops.push_back("keep " + std::to_string(r.id)); kept.push_back(r.id); });
		}

		void Go()
		{
			bBooted = gwb::BootReservations<Row>(
				[this](gwb::EReservationList e, std::vector<Row>& out) { return ReadList(e, out); },
				[this](gwb::EReservationList e, std::vector<Row>& rows) { return BootList(e, rows); });
		}

		bool Has(const std::vector<unsigned>& v, unsigned id) const
		{
			for (unsigned x : v)
				if (x == id)
					return true;
			return false;
		}

		bool EveryDrawKeepAfterItsBets() const
		{
			for (size_t i = 0; i < ops.size(); ++i)
			{
				const bool bDecision = ops[i].compare(0, 5, "draw ") == 0 || ops[i].compare(0, 5, "keep ") == 0;
				if (bDecision && (i == 0 || ops[i - 1] != "bets " + ops[i].substr(5)))
					return false;
			}
			return true;
		}

		bool NoBetReadBefore(size_t n) const	// no bet read, draw or keep among the first n ops
		{
			for (size_t i = 0; i < n && i < ops.size(); ++i)
				if (ops[i][0] != 'Q')
					return false;
			return true;
		}
	};

	// The boot before d24: each SELECT once; a failed one (no result set, 0 rows) skipped as an empty table; each list
	// booted right after its own read (bet reads as d28 on main before this change)
	struct LegacyBootWorld : BootWorld
	{
		void Go()
		{
			bBooted = true;
			for (int i = 0; i < gwb::LIST_COUNT; ++i)
			{
				const gwb::EReservationList e = static_cast<gwb::EReservationList>(i);
				ops.push_back(i == 0 ? "Q0" : "Q1");
				++uiListQueries[e];
				if (!scripts[e].empty())
					continue;	// uiNumRows == 0
				std::vector<Row> rows = dbLists[e];
				if (!BootList(e, rows))
				{
					bBooted = false;
					return;
				}
			}
		}
	};

	const TBets kBet = { { "pr2b", 10000 } };

	// RB-29 fixture: R1 in progress (list 0); R2 overdue, R3 and R4 ahead (list 1); a 10000 bet of pr2b on each
	template <typename W>
	void Rb29(W& w)
	{
		w.dbLists[gwb::LIST_IN_PROGRESS] = { MakeRow(10, true, 10000, kBet) };
		w.dbLists[gwb::LIST_PENDING] = { MakeRow(11, false, -3600, kBet), MakeRow(12, false, 10000, kBet), MakeRow(13, false, 10000, kBet) };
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

	// ---- D: d24, the two reservation SELECTs ----
	typedef std::vector<std::string> TOps;
	const TOps kFullBoot = { "bets 10", "draw 10", "bets 11", "draw 11", "bets 12", "keep 12", "bets 13", "keep 13" };
	auto Ops = [&kFullBoot](TOps reads) { reads.insert(reads.end(), kFullBoot.begin(), kFullBoot.end()); return reads; };
	{
		BootWorld w; Rb29(w); w.Go();
		check(w.bBooted && w.uiListQueries[0] == 1 && w.uiListQueries[1] == 1 && w.uiSlept == 0, "D1 normal: both SELECTs read once, db starts, no wait");
		check(w.Has(w.closed, 10) && w.Has(w.closed, 11) && w.Has(w.kept, 12) && w.Has(w.kept, 13) && w.closed.size() == 2 && w.kept.size() == 2,
				"D2 normal: R1 (in progress) and R2 (overdue) drawn, R3/R4 kept (as before)");
		check(w.Refunded("pr2b") == 20000 && w.awards.size() == 2, "D3 normal: the two drawn reservations refunded once each");
		check(w.ops == Ops({ "Q0", "Q1" }), "D4 order: Q0, Q1, then per reservation its bets and draw/keep, in-progress list first");
	}
	{
		BootWorld w; Rb29(w); w.scripts[gwb::LIST_IN_PROGRESS] = { kKilled }; w.Go();
		check(w.bBooted && w.uiListQueries[0] == 2 && w.uiSlept == 1 && w.ops == Ops({ "Q0", "Q0", "Q1" }) && w.Refunded("pr2b") == 20000,
				"D5 Q0 killed once (1317, RB-29 boot3): read again after 1 s, R1 drawn and refunded in the same boot (BEFORE: not drawn)");
		BootWorld d; Rb29(d); d.scripts[gwb::LIST_IN_PROGRESS] = { kDown, kDown }; d.Go();
		check(d.bBooted && d.uiListQueries[0] == 3 && d.uiSlept == 3 && d.ops == Ops({ "Q0", "Q0", "Q0", "Q1" }), "D6 Q0 database away twice: waited (1 + 2 s), then complete");
	}
	{
		BootWorld w; Rb29(w); w.scripts[gwb::LIST_PENDING] = { kKilled }; w.Go();
		check(w.bBooted && w.uiListQueries[1] == 2 && w.uiSlept == 1, "D7 Q1 killed once (1317, RB-29 boot1): read again after 1 s, db starts");
		check(w.Has(w.closed, 11) && w.Has(w.kept, 12) && w.Has(w.kept, 13) && w.Has(w.closed, 10) && w.Refunded("pr2b") == 20000,
				"D8 R2 drawn and refunded, R3/R4 kept in the same boot (BEFORE: R2 not drawn, R3/R4 not sent to the game)");
		check(w.ops == Ops({ "Q0", "Q1", "Q1" }) && w.NoBetReadBefore(3),
				"D9 R1 (in progress) not drawn while Q1 is waited on: no bet read, draw or refund before both lists are read");
	}
	{
		BootWorld p; Rb29(p); p.scripts[gwb::LIST_PENDING] = { kMissing }; p.Go();
		check(!p.bBooted && p.uiListQueries[1] == 1 && p.closed.empty() && p.kept.empty() && p.awards.empty() && p.ops == TOps({ "Q0", "Q1" }),
				"D10 Q1 permanent (1146): db does not start; R1 NOT drawn early (no refund written), nothing kept, no bet read");
		BootWorld q; Rb29(q); q.scripts[gwb::LIST_IN_PROGRESS] = { kMissing }; q.Go();
		check(!q.bBooted && q.ops == TOps({ "Q0" }) && q.closed.empty() && q.kept.empty() && q.awards.empty(),
				"D11 Q0 permanent (1146): db does not start; Q1 not sent, nothing booted");
		BootWorld s; Rb29(s); s.scripts[gwb::LIST_PENDING] = { kSync }; s.repeatLast[gwb::LIST_PENDING] = true; s.Go();
		check(!s.bBooted && s.uiListQueries[1] == sr::BOUNDED_ATTEMPTS && s.closed.empty() && s.awards.empty(),
				"D12 Q1 client protocol state every time: 3 attempts, db does not start, nothing drawn");
		BootWorld t; Rb29(t); t.uiStopAtSecond = 5; t.scripts[gwb::LIST_PENDING] = { kDown }; t.repeatLast[gwb::LIST_PENDING] = true; t.Go();
		check(!t.bBooted && t.uiSlept < 100 && t.closed.empty() && t.kept.empty() && t.awards.empty(), "D13 stop requested while Q1 is waited on: db does not start, nothing drawn");
		BootWorld u; Rb29(u); u.scripts[gwb::LIST_PENDING] = { kKilled, kDown, kSync }; u.Go();
		check(u.bBooted && u.Refunded("poison") == 0 && !u.Has(u.closed, 999) && !u.Has(u.kept, 999) && u.closed.size() == 2 && u.kept.size() == 2,
				"D14 rows of failed attempts never reach a list");
	}
	{
		BootWorld e; e.Go();
		check(e.bBooted && e.ops == TOps({ "Q0", "Q1" }) && e.uiSlept == 0 && e.awards.empty(), "D15 both tables empty (applied, 0 rows): db starts at once, nothing booted");
		BootWorld o; Rb29(o); o.dbLists[gwb::LIST_IN_PROGRESS].clear(); o.Go();
		check(o.bBooted && o.closed.size() == 1 && o.Has(o.closed, 11) && o.kept.size() == 2, "D16 no war in progress (empty Q0): the pending list booted as usual");
		BootWorld f; f.scripts[gwb::LIST_PENDING] = { kMissing }; f.Go();
		check(!f.bBooted, "D17 empty Q0 and a failed Q1: not taken as two empty tables, db does not start");
	}
	{
		BootWorld w; Rb29(w); w.dbLists[gwb::LIST_PENDING][0].script = { kKilled, Applied(kBet) }; w.Go();
		check(w.bBooted && w.Has(w.closed, 11) && w.Refunded("pr2b") == 20000, "D18 bets of R2 killed once: read again, R2 drawn with its bet refunded (d28)");
		BootWorld m; Rb29(m); m.dbLists[gwb::LIST_PENDING][1].script = { kMissing }; m.Go();
		check(!m.bBooted && m.Has(m.closed, 10) && m.Has(m.closed, 11) && m.kept.empty() && m.Refunded("pr2b") == 20000,
				"D19 bets of R3 not readable: db does not start, R3/R4 untouched, R1/R2 before it handled (d28, unchanged)");
		check(w.EveryDrawKeepAfterItsBets() && m.EveryDrawKeepAfterItsBets(), "D20 every draw/keep comes right after the bet read of that reservation");
	}
	{
		LegacyBootWorld a; Rb29(a); a.scripts[gwb::LIST_PENDING] = { kKilled }; a.Go();
		check(a.bBooted && a.Has(a.closed, 10) && !a.Has(a.closed, 11) && a.kept.empty() && a.Refunded("pr2b") == 10000,
				"L1 legacy model, Q1 killed: db starts; R1 drawn, R2 not drawn, R3/R4 not kept (RB-29 boot1)");
		LegacyBootWorld b;
		b.dbLists[gwb::LIST_IN_PROGRESS] = { MakeRow(13, true, 10000, kBet) };
		b.dbLists[gwb::LIST_PENDING] = { MakeRow(12, false, 10000, kBet) };
		b.scripts[gwb::LIST_IN_PROGRESS] = { kKilled };
		b.Go();
		check(b.bBooted && b.closed.empty() && b.Has(b.kept, 12) && b.awards.empty(), "L2 legacy model, Q0 killed: db starts; R4 not drawn or refunded, R3 kept (RB-29 boot3)");
		LegacyBootWorld c; Rb29(c); c.scripts[gwb::LIST_PENDING] = { kMissing }; c.Go();
		check(c.bBooted && c.Has(c.closed, 10) && c.kept.empty(), "L3 legacy model, Q1 permanent: db starts anyway, R1 drawn, the pending list lost");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
