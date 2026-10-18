// TEST TOOL ONLY (no runtime code). A-17 d23 guild boot read: the decisions and the wait loop of
// server-src/src/db/StartupRead.h, run as is against scripted SQL outcomes, a model guild map built by the accept step,
// a fake clock and a stop flag. The boot read before this change is modelled too (Legacy*) and must fail the same checks:
// they find the RB-27 BEFORE state (a failed SELECT taken as "no guild").
//
//   c++ -std=c++20 -I server-src/src -o test-startup-read tools/guild/test-startup-read.cpp && ./test-startup-read
#include "db/StartupRead.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Same enumerators, in the same order, as server-src/src/libsql/AsyncSQL.h (the header is a template over them)
enum class ESQLResult : uint8_t { APPLIED, NOT_DELIVERED, ROLLED_BACK, AMBIGUOUS, PERMANENT, UNEXECUTED_AT_QUIT };
enum class ESQLPolicy : uint8_t
{
	NONE, TRANSIENT_CONNECTION, RETRYABLE_AFTER_PROVEN_ROLLBACK, QUERY_PERMANENT, CONNECTION_CONFIG_FATAL, RESOURCE_LIMIT,
	INTERNAL_PROTOCOL_STATE, AMBIGUOUS_NO_RETRY,
};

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

	const char* R(ESQLResult r)
	{
		static const char* n[] = { "APPLIED", "NOT_DELIVERED", "ROLLED_BACK", "AMBIGUOUS", "PERMANENT", "UNEXECUTED_AT_QUIT" };
		return n[(int) r];
	}

	const char* P(ESQLPolicy p)
	{
		static const char* n[] = { "NONE", "TRANSIENT_CONNECTION", "RETRYABLE_AFTER_PROVEN_ROLLBACK", "QUERY_PERMANENT",
			"CONNECTION_CONFIG_FATAL", "RESOURCE_LIMIT", "INTERNAL_PROTOCOL_STATE", "AMBIGUOUS_NO_RETRY" };
		return n[(int) p];
	}

	const char* V(sr::EVerdict v)
	{
		static const char* n[] = { "rows", "wait", "bounded", "fatal" };
		return n[(int) v];
	}

	struct Guild { unsigned id; int gold; };

	// What one DirectQuery returned. A failed one carries rows here only to prove they are never read.
	struct Msg
	{
		ESQLResult eResult = ESQLResult::APPLIED;
		ESQLPolicy ePolicy = ESQLPolicy::NONE;
		bool bResultSet = true;
		unsigned uiErrno = 0;
		std::vector<Guild> rows;
	};

	Msg Applied(std::vector<Guild> rows) { Msg m; m.rows = std::move(rows); return m; }
	Msg Failed(ESQLResult r, ESQLPolicy p, unsigned e)
	{
		Msg m;
		m.eResult = r; m.ePolicy = p; m.bResultSet = false; m.uiErrno = e;
		m.rows = { { 666, 999999 } };	// poison: must never reach the guild map
		return m;
	}

	sr::EVerdict VerdictOf(const Msg& m) { return sr::Classify(m.eResult, m.ePolicy, m.uiErrno, m.bResultSet); }

	struct Event { sr::EEvent e; unsigned attempts; unsigned waited; };

	constexpr unsigned kRunawayCap = 100000;

	struct Run
	{
		std::vector<Msg> script;		// returned in order; the last one repeats
		unsigned uiStopAtQuery = ~0u;	// stop() true from this query number on (0 = before the first)
		unsigned uiStopAtSecond = ~0u;	// stop() true once this many seconds were slept

		unsigned uiQueries = 0, uiSlept = 0, uiAccepts = 0;
		std::vector<unsigned> sleepsBetween;	// seconds slept before each query after the first
		std::map<unsigned, int> guildMap;		// the model of CGuildManager::m_map_kGuild
		std::vector<Event> events;
		sr::EOutcome eOutcome = sr::OUTCOME_FATAL;
		unsigned uiSleptAtLastQuery = 0;

		void Go()
		{
			eOutcome = sr::Read(
				[this]() {
					if (uiQueries > 0)
						sleepsBetween.push_back(uiSlept - uiSleptAtLastQuery);
					uiSleptAtLastQuery = uiSlept;
					const Msg& m = script[uiQueries < script.size() ? uiQueries : script.size() - 1];
					++uiQueries;
					return m;
				},
				[](const Msg& m) { return VerdictOf(m); },
				[this](Msg& m) { ++uiAccepts; for (const Guild& g : m.rows) guildMap[g.id] = g.gold; },
				// The cap only ends a runaway loop (a broken delay, limit or stop check) so that the checks report it
				[this]() { return uiQueries >= uiStopAtQuery || uiSlept >= uiStopAtSecond || uiQueries >= kRunawayCap; },
				[this]() { ++uiSlept; },
				[this](sr::EEvent e, unsigned a, unsigned w, const Msg*) { events.push_back({ e, a, w }); });
		}

		unsigned Count(sr::EEvent e) const
		{
			unsigned n = 0;
			for (const Event& ev : events)
				n += ev.e == e;
			return n;
		}
	};

	// The boot read before this change (db/GuildManager.cpp, CGuildManager::Initialize): one DirectQuery, rows parsed when
	// uiNumRows is not 0, and db always went on to the main loop
	struct LegacyRun
	{
		std::map<unsigned, int> guildMap;
		bool bMainLoop = false;

		void Go(const Msg& m)
		{
			const unsigned uiNumRows = m.bResultSet ? (unsigned) m.rows.size() : 0;	// a failed message has 0 rows
			if (uiNumRows)
				for (const Guild& g : m.rows)
					guildMap[g.id] = g.gold;
			bMainLoop = true;
		}
	};

	const std::vector<Guild> kGuilds = { { 1, 0 }, { 2, 0 }, { 15, 7654321 } };

	std::map<unsigned, int> MapOf(const std::vector<Guild>& v)
	{
		std::map<unsigned, int> m;
		for (const Guild& g : v)
			m[g.id] = g.gold;
		return m;
	}

	// Every outcome libsql's Classify produces for a direct statement (libsql/AsyncSQL.cpp), with the errno behind it
	struct Real { ESQLResult r; ESQLPolicy p; unsigned e; sr::EVerdict want; const char* what; };
	const Real kReal[] = {
		// sending (NOT_DELIVERED)
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002, sr::VERDICT_WAIT, "server unreachable" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2006, sr::VERDICT_WAIT, "gone after reconnect" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2013, sr::VERDICT_WAIT, "lost in reconnect handshake" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::RESOURCE_LIMIT, 1040, sr::VERDICT_WAIT, "too many connections" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::RESOURCE_LIMIT, 1203, sr::VERDICT_WAIT, "too many user connections" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::RESOURCE_LIMIT, 1226, sr::VERDICT_WAIT, "user limit reached" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2014, sr::VERDICT_BOUNDED, "commands out of sync (send)" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2027, sr::VERDICT_BOUNDED, "malformed packet (send)" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2008, sr::VERDICT_BOUNDED, "client out of memory (send)" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2000, sr::VERDICT_BOUNDED, "unknown client error (send)" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::QUERY_PERMANENT, 2020, sr::VERDICT_FATAL, "packet too large" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::CONNECTION_CONFIG_FATAL, 1045, sr::VERDICT_FATAL, "access denied" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::CONNECTION_CONFIG_FATAL, 1049, sr::VERDICT_FATAL, "unknown database" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::CONNECTION_CONFIG_FATAL, 1130, sr::VERDICT_FATAL, "host not allowed" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::CONNECTION_CONFIG_FATAL, 2005, sr::VERDICT_FATAL, "unknown host" },
		{ ESQLResult::NOT_DELIVERED, ESQLPolicy::CONNECTION_CONFIG_FATAL, 2059, sr::VERDICT_FATAL, "auth plugin" },
		// sent, then failed (AMBIGUOUS)
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2014, sr::VERDICT_BOUNDED, "commands out of sync (read)" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2027, sr::VERDICT_BOUNDED, "malformed packet (read)" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2008, sr::VERDICT_BOUNDED, "client out of memory (read)" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1317, sr::VERDICT_WAIT, "query killed (RB-27 BEFORE injection)" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1927, sr::VERDICT_WAIT, "connection killed" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1053, sr::VERDICT_WAIT, "server shutdown in progress" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1158, sr::VERDICT_WAIT, "net read error" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1159, sr::VERDICT_WAIT, "net read interrupted" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1160, sr::VERDICT_WAIT, "net error on write" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1161, sr::VERDICT_WAIT, "net write interrupted" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1205, sr::VERDICT_WAIT, "lock wait timeout (metadata lock)" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 2013, sr::VERDICT_WAIT, "connection lost while reading" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 2006, sr::VERDICT_WAIT, "server gone while reading" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1969, sr::VERDICT_BOUNDED, "statement timeout" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1213, sr::VERDICT_BOUNDED, "deadlock" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 2000, sr::VERDICT_BOUNDED, "read failed without an errno (2000)" },
		{ ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 2026, sr::VERDICT_BOUNDED, "other client error (SSL)" },
		// rejected by the server (PERMANENT)
		{ ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1146, sr::VERDICT_FATAL, "table does not exist" },
		{ ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1142, sr::VERDICT_FATAL, "SELECT denied" },
		{ ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1054, sr::VERDICT_FATAL, "unknown column" },
		{ ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1064, sr::VERDICT_FATAL, "syntax" },
	};

	// The errnos that end by themselves after a complete send, stated here independently of the header
	bool ComesBackSpec(unsigned e)
	{
		const unsigned a[] = { 2006, 2013, 1053, 1158, 1159, 1160, 1161, 1205, 1317, 1927 };
		for (unsigned x : a)
			if (x == e)
				return true;
		return false;
	}
}

int main()
{
	// ---- C: classification ----
	{
		// C1 every result x policy x errno x result set against an independent statement of the rule
		const ESQLResult aR[] = { ESQLResult::APPLIED, ESQLResult::NOT_DELIVERED, ESQLResult::ROLLED_BACK, ESQLResult::AMBIGUOUS,
			ESQLResult::PERMANENT, ESQLResult::UNEXECUTED_AT_QUIT };
		const ESQLPolicy aP[] = { ESQLPolicy::NONE, ESQLPolicy::TRANSIENT_CONNECTION, ESQLPolicy::RETRYABLE_AFTER_PROVEN_ROLLBACK,
			ESQLPolicy::QUERY_PERMANENT, ESQLPolicy::CONNECTION_CONFIG_FATAL, ESQLPolicy::RESOURCE_LIMIT,
			ESQLPolicy::INTERNAL_PROTOCOL_STATE, ESQLPolicy::AMBIGUOUS_NO_RETRY };
		const unsigned aE[] = { 0, 1040, 1045, 1053, 1146, 1158, 1159, 1160, 1161, 1205, 1213, 1317, 1927, 1969, 2000, 2002, 2006,
			2008, 2013, 2014, 2020, 2026, 2027 };
		unsigned n = 0, wrong = 0, rows = 0, wait = 0, bounded = 0;
		for (ESQLResult r : aR)
			for (ESQLPolicy p : aP)
				for (unsigned e : aE)
					for (int rs = 0; rs < 2; ++rs)
					{
						sr::EVerdict want = sr::VERDICT_FATAL;
						if (r == ESQLResult::APPLIED)
							want = rs ? sr::VERDICT_ROWS : sr::VERDICT_FATAL;
						else if (r == ESQLResult::NOT_DELIVERED)
						{
							if (p == ESQLPolicy::TRANSIENT_CONNECTION || p == ESQLPolicy::RESOURCE_LIMIT)
								want = sr::VERDICT_WAIT;
							else if (p == ESQLPolicy::INTERNAL_PROTOCOL_STATE)
								want = sr::VERDICT_BOUNDED;
						}
						else if (r == ESQLResult::AMBIGUOUS)
						{
							if (p == ESQLPolicy::AMBIGUOUS_NO_RETRY)
								want = ComesBackSpec(e) ? sr::VERDICT_WAIT : sr::VERDICT_BOUNDED;
							else if (p == ESQLPolicy::INTERNAL_PROTOCOL_STATE)
								want = sr::VERDICT_BOUNDED;
						}
						const sr::EVerdict got = sr::Classify(r, p, e, rs != 0);
						++n;
						rows += got == sr::VERDICT_ROWS;
						wait += got == sr::VERDICT_WAIT;
						bounded += got == sr::VERDICT_BOUNDED;
						if (got != want)
						{
							++wrong;
							printf("  mismatch %s/%s/%u/rs=%d got %s want %s\n", R(r), P(p), e, rs, V(got), V(want));
						}
					}
		check(n == 6 * 8 * 23 * 2 && wrong == 0, "C1 all " + std::to_string(n) + " result x policy x errno x result-set cases follow the rule");
		check(rows == 8 * 23, "C2 only APPLIED with a result set is data");
		check(wait == (2 * 23 + 10) * 2, "C3 wait: NOT_DELIVERED connection/limit (any errno) + AMBIGUOUS_NO_RETRY with the 10 errnos");
		check(bounded == (23 + 23 + 13) * 2, "C4 bounded: protocol state (sent or not) + AMBIGUOUS_NO_RETRY with any other errno");

		// C5 every outcome libsql really gives a direct SELECT
		for (const Real& x : kReal)
			check(sr::Classify(x.r, x.p, x.e, false) == x.want,
					std::string("C5 ") + R(x.r) + "/" + P(x.p) + " errno " + std::to_string(x.e) + " (" + x.what + ") -> " + V(x.want));

		// C6 a failure is never data, whatever the result-set flag says
		bool bAny = false;
		for (const Real& x : kReal)
			bAny |= sr::Classify(x.r, x.p, x.e, true) == sr::VERDICT_ROWS;
		check(!bAny, "C6 no failed outcome is data even with a result-set flag");
		check(sr::Classify(ESQLResult::APPLIED, ESQLPolicy::NONE, 0, false) == sr::VERDICT_FATAL,
				"C7 APPLIED without a result set is not data, not retried");
		check(sr::Classify(ESQLResult::APPLIED, ESQLPolicy::NONE, 0, true) == sr::VERDICT_ROWS,
				"C8 APPLIED with a result set is data (0 rows included: rows are not looked at)");
	}

	// ---- D: delays ----
	{
		const unsigned want[] = { 1, 2, 4, 8, 16, 30, 30, 30 };
		bool ok = true;
		for (unsigned i = 0; i < 8; ++i)
			ok &= sr::RetryDelaySeconds(i + 1) == want[i];
		check(ok, "D1 delays 1 2 4 8 16 30 30 30");
		check(sr::RetryDelaySeconds(1000000) == sr::MAX_DELAY_SECONDS, "D2 delay stays at 30 s for very long waits");
		bool bPositive = true;
		for (unsigned i = 1; i < 100000; ++i)
			bPositive &= sr::RetryDelaySeconds(i) >= 1;
		check(bPositive, "D3 every retry waits at least 1 s (no tight loop)");
	}

	// ---- S: successful reads ----
	{
		Run r; r.script = { Applied(kGuilds) }; r.Go();
		check(r.eOutcome == sr::OUTCOME_LOADED && r.guildMap == MapOf(kGuilds) && r.uiAccepts == 1 && r.uiQueries == 1,
				"S1 APPLIED + 3 rows: loaded, the map is the 3 rows, one query, one accept");
		check(r.events.empty() && r.uiSlept == 0, "S2 no log event and no wait on the normal path");
	}
	{
		Run r; r.script = { Applied({}) }; r.Go();
		check(r.eOutcome == sr::OUTCOME_LOADED && r.guildMap.empty() && r.uiAccepts == 1 && r.events.empty(),
				"S3 APPLIED + 0 rows with a result set: a real empty guild table, loaded, no wait");
	}

	// ---- W: outcomes that come back by themselves: no limit ----
	for (const Real& x : kReal)
	{
		if (x.want != sr::VERDICT_WAIT)
			continue;
		Run r; r.script = std::vector<Msg>(12, Failed(x.r, x.p, x.e)); r.script.push_back(Applied(kGuilds)); r.Go();
		check(r.eOutcome == sr::OUTCOME_LOADED && r.uiQueries == 13 && r.uiAccepts == 1 && r.guildMap == MapOf(kGuilds),
				std::string("W1 12 x ") + x.what + ", then applied: kept waiting, map = applied rows only");
	}
	{
		// The RB-27 BEFORE case: the boot SELECT killed once (1317)
		Run r; r.script = { Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1317), Applied(kGuilds) }; r.Go();
		check(r.guildMap.count(15) && r.guildMap[15] == 7654321 && !r.guildMap.count(666),
				"W2 RB-27: guild 15 with its real gold is in the map after one killed SELECT; no poison row");
		check(r.Count(sr::EVENT_WAITING) == 1 && r.Count(sr::EVENT_RECOVERED) == 1 && r.events.size() == 2,
				"W3 events: WAITING once, RECOVERED once");
		check(r.sleepsBetween.size() == 1 && r.sleepsBetween[0] == 1, "W4 1 s between the failed and the next attempt");
	}
	{
		Run r;
		r.script = { Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002),
			Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 2013),
			Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::RESOURCE_LIMIT, 1040),
			Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1205),
			Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002), Applied(kGuilds) };
		r.Go();
		check(r.eOutcome == sr::OUTCOME_LOADED && r.uiQueries == 6 && r.uiAccepts == 1, "W5 five waits of different kinds, then applied");
		check(r.guildMap == MapOf(kGuilds), "W6 the map holds exactly the applied rows (no poison from failed attempts)");
		const std::vector<unsigned> want = { 1, 2, 4, 8, 16 };
		check(r.sleepsBetween == want && r.uiSlept == 31, "W7 waits 1 2 4 8 16 s between attempts (31 s)");
		check(r.Count(sr::EVENT_WAITING) == 1 && r.Count(sr::EVENT_RECOVERED) == 1 && r.Count(sr::EVENT_STILL_WAITING) == 0,
				"W8 one WAITING, one RECOVERED, no STILL_WAITING before 300 s");
		check(!r.events.empty() && r.events.back().attempts == 6 && r.events.back().waited == 31, "W9 RECOVERED reports 6 attempts, 31 s");
	}
	{
		// A long outage: one hour unreachable, then the database answers
		std::vector<Msg> s(1, Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002));
		unsigned n = 0, waited = 0;
		while (waited < 3600 && n < kRunawayCap) { waited += sr::RetryDelaySeconds(++n); }
		s.assign(n, s[0]);
		s.push_back(Applied(kGuilds));
		Run r; r.script = s; r.Go();
		check(r.eOutcome == sr::OUTCOME_LOADED && r.guildMap == MapOf(kGuilds) && r.uiAccepts == 1, "W10 after ~1 h of outage: loaded, map correct");
		check(r.uiQueries == n + 1 && r.uiSlept >= 3600 && r.uiSlept < 3600 + sr::MAX_DELAY_SECONDS,
				"W11 ~1 h: about one attempt per 30 s (" + std::to_string(r.uiQueries) + " queries, " + std::to_string(r.uiSlept) + " s)");
		check(r.Count(sr::EVENT_STILL_WAITING) >= 10 && r.Count(sr::EVENT_STILL_WAITING) <= 12,
				"W12 STILL_WAITING about every 300 s (" + std::to_string(r.Count(sr::EVENT_STILL_WAITING)) + " in 1 h)");
		bool bSpaced = true;
		unsigned last = 0;
		for (const Event& e : r.events)
			if (e.e == sr::EVENT_STILL_WAITING) { bSpaced &= e.waited >= last + sr::STILL_WAITING_LOG_SECONDS; last = e.waited; }
		check(bSpaced, "W13 STILL_WAITING lines are at least 300 s apart");
		check(r.events.size() == 2 + r.Count(sr::EVENT_STILL_WAITING), "W14 nothing else is logged while waiting");
	}

	// ---- B: client/protocol states: a few attempts, then db does not start ----
	for (const Real& x : kReal)
	{
		if (x.want != sr::VERDICT_BOUNDED)
			continue;
		Run ok; ok.script = std::vector<Msg>(sr::BOUNDED_ATTEMPTS - 1, Failed(x.r, x.p, x.e)); ok.script.push_back(Applied(kGuilds)); ok.Go();
		check(ok.eOutcome == sr::OUTCOME_LOADED && ok.guildMap == MapOf(kGuilds) && ok.uiAccepts == 1,
				std::string("B1 ") + x.what + " " + std::to_string(sr::BOUNDED_ATTEMPTS - 1) + " times, then applied: loaded (a one-off clears)");
		Run bad; bad.script = { Failed(x.r, x.p, x.e) }; bad.Go();
		check(bad.eOutcome == sr::OUTCOME_FATAL && bad.uiQueries == sr::BOUNDED_ATTEMPTS && bad.uiAccepts == 0 && bad.guildMap.empty(),
				std::string("B2 ") + x.what + " every time: db does not start after " + std::to_string(sr::BOUNDED_ATTEMPTS) + " attempts, empty map");
		check(bad.Count(sr::EVENT_GAVE_UP) == 1 && bad.events.back().e == sr::EVENT_GAVE_UP && bad.uiSlept == 3,
				std::string("B3 ") + x.what + ": GAVE_UP last, 3 s of waiting in all");
	}
	{
		// The limit counts every bounded outcome of the read, whatever comes in between
		const Msg b = Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2027);
		const Msg w = Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002);
		Run r; r.script = { b, w, b, w, b, Applied(kGuilds) }; r.Go();
		check(r.eOutcome == sr::OUTCOME_FATAL && r.uiQueries == 5 && r.uiAccepts == 0 && r.guildMap.empty(),
				"B4 bounded, wait, bounded, wait, bounded: gives up at the 3rd bounded outcome (attempt 5)");
		Run r2; r2.script = { w, w, w, w, w, b, b, Applied(kGuilds) }; r2.Go();
		check(r2.eOutcome == sr::OUTCOME_LOADED && r2.guildMap == MapOf(kGuilds), "B5 waits do not count toward the limit");
	}

	// ---- F: fatal ----
	for (const Real& x : kReal)
	{
		if (x.want != sr::VERDICT_FATAL)
			continue;
		Run r; r.script = { Failed(x.r, x.p, x.e), Applied(kGuilds) }; r.Go();
		check(r.eOutcome == sr::OUTCOME_FATAL && r.uiQueries == 1 && r.uiAccepts == 0 && r.guildMap.empty() && r.uiSlept == 0,
				std::string("F1 ") + x.what + ": db does not start, no wait, no second query, empty map");
		check(r.events.size() == 1 && r.events[0].e == sr::EVENT_FATAL, std::string("F2 ") + x.what + ": one FATAL event");
	}
	{
		Run r;
		r.script = { Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002),
			Failed(ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1146), Applied(kGuilds) };
		r.Go();
		check(r.eOutcome == sr::OUTCOME_FATAL && r.uiQueries == 2 && r.uiAccepts == 0 && r.guildMap.empty(),
				"F3 unreachable then table missing: fatal at the second attempt, nothing loaded");
		Run a; Msg m = Applied({}); m.bResultSet = false; a.script = { m }; a.Go();
		check(a.eOutcome == sr::OUTCOME_FATAL && a.uiAccepts == 0 && a.uiQueries == 1, "F4 APPLIED without a result set: fatal at once, nothing accepted");
		Run u; u.script = { Failed(ESQLResult::UNEXECUTED_AT_QUIT, ESQLPolicy::NONE, 0) }; u.Go();
		check(u.eOutcome == sr::OUTCOME_FATAL && u.uiQueries == 1, "F5 a result a direct statement never gets: fatal at once");
	}

	// ---- X: stop requests ----
	{
		Run r; r.script = { Applied(kGuilds) }; r.uiStopAtQuery = 0; r.Go();
		check(r.eOutcome == sr::OUTCOME_STOPPED && r.uiQueries == 0 && r.uiAccepts == 0 && r.guildMap.empty(),
				"X1 stop already requested: no query, nothing loaded");
	}
	{
		Run r; r.script = { Failed(ESQLResult::NOT_DELIVERED, ESQLPolicy::TRANSIENT_CONNECTION, 2002) }; r.uiStopAtSecond = 40; r.Go();
		check(r.eOutcome == sr::OUTCOME_STOPPED && r.uiAccepts == 0 && r.guildMap.empty(), "X2 stop while waiting: stopped, nothing loaded");
		check(r.uiSlept == 40, "X3 the wait ends within a second of the stop request (" + std::to_string(r.uiSlept) + " s)");
		check(r.Count(sr::EVENT_STOPPED) == 1 && r.events.back().e == sr::EVENT_STOPPED, "X4 one STOPPED event, last");
	}
	{
		Run r; r.script = { Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1317) }; r.uiStopAtSecond = 75; r.Go();
		check(r.eOutcome == sr::OUTCOME_STOPPED && r.uiSlept == 75 && r.uiQueries == 7, "X5 stop in the middle of a 30 s wait: out at once");
	}
	{
		Run r; r.script = { Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::INTERNAL_PROTOCOL_STATE, 2014) }; r.uiStopAtSecond = 1; r.Go();
		check(r.eOutcome == sr::OUTCOME_STOPPED && r.uiQueries == 1 && r.uiAccepts == 0 && r.guildMap.empty(),
				"X6 stop during the wait after a bounded outcome: stopped before the next attempt");
	}

	// ---- L: the boot read before this change (RB-27 BEFORE) ----
	{
		LegacyRun l; l.Go(Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1317));
		check(l.bMainLoop && l.guildMap.empty(), "L1 legacy model: killed SELECT -> main loop with an empty guild map (RB-27 BEFORE)");
		Run r; r.script = { Failed(ESQLResult::AMBIGUOUS, ESQLPolicy::AMBIGUOUS_NO_RETRY, 1317), Applied(kGuilds) }; r.Go();
		check(!(l.guildMap == MapOf(kGuilds)) && r.guildMap == MapOf(kGuilds), "L2 the same input: legacy map wrong, new map right");
		LegacyRun l2; l2.Go(Failed(ESQLResult::PERMANENT, ESQLPolicy::QUERY_PERMANENT, 1146));
		check(l2.bMainLoop, "L3 legacy model: missing table -> main loop anyway (new: db does not start, F1)");
		LegacyRun l3; l3.Go(Applied(kGuilds));
		check(l3.guildMap == MapOf(kGuilds), "L4 legacy and new agree on a normal read");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
