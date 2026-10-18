#pragma once

// Reads of authoritative tables while db starts (A-17 d23, RB-27). Pure decisions and the wait loop, tested as is by
// tools/guild/test-startup-read.cpp.
//
// A failed SELECT has no result set and 0 rows. The guild boot read took that as "no guild": db entered its main loop
// with an empty guild map while every game core had loaded the guilds itself; db then refused a guild's deposits
// ("No guild") and GuildAddMember built a zero record (TouchGuild) whose absolute gold write replaced the real treasury
// (RB-27 BEFORE: one killed boot SELECT, then 7654321 -> 300 instead of 7654921).
//
// Now a startup read is data only when the statement was applied and its result set came back (0 rows = a real empty
// table). Any other outcome is never taken as data. Sending a SELECT again is always safe (it changes nothing, even when
// the last outcome is ambiguous); whether to keep sending it is decided by what failed:
// - WAIT: the database or the network is away and comes back by itself (unreachable, connection lost or killed, server
//   shutting down, statement killed, connection limits, a lock held by someone else). The same SELECT is sent again
//   before the main loop, waiting longer each time (1, 2, 4, ... up to 30 s), for as long as it takes or until db is
//   asked to stop;
// - BOUNDED: the client side of the connection is in a bad state (commands out of sync, malformed packet, out of memory,
//   unknown client error) or the server stopped the statement for a reason a configuration can make permanent (statement
//   timeout, deadlock). libsql does not reset a direct connection, so this usually repeats: a few attempts, then db does
//   not start (a one-off clears, a persistent one is reported instead of waited on forever);
// - FATAL: the server rejected the statement (table, column, privilege), the connection settings are wrong, or the
//   outcome is one a direct statement never gets: db does not start at once.
// Only for read-only statements at startup; write paths keep their own result handling.

namespace startup_read
{
	enum EVerdict : int
	{
		VERDICT_ROWS,		// applied, with its result set: this is the data (0 rows = empty table)
		VERDICT_WAIT,		// not read; comes back by itself: send again, no limit
		VERDICT_BOUNDED,	// not read; may clear once: send again at most BOUNDED_ATTEMPTS times in all
		VERDICT_FATAL,		// not read; sending again cannot help
	};

	constexpr unsigned BOUNDED_ATTEMPTS = 3;

	// Error numbers (Connector/C errmsg.h, server mysqld_error.h); checked against the MySQL headers where db includes them
	constexpr unsigned ERRNO_SERVER_GONE = 2006;		// CR_SERVER_GONE_ERROR
	constexpr unsigned ERRNO_SERVER_LOST = 2013;		// CR_SERVER_LOST
	constexpr unsigned ERRNO_SERVER_SHUTDOWN = 1053;	// ER_SERVER_SHUTDOWN
	constexpr unsigned ERRNO_NET_READ_ERROR = 1158;		// ER_NET_READ_ERROR
	constexpr unsigned ERRNO_NET_READ_INTERRUPTED = 1159;	// ER_NET_READ_INTERRUPTED
	constexpr unsigned ERRNO_NET_ERROR_ON_WRITE = 1160;	// ER_NET_ERROR_ON_WRITE
	constexpr unsigned ERRNO_NET_WRITE_INTERRUPTED = 1161;	// ER_NET_WRITE_INTERRUPTED
	constexpr unsigned ERRNO_LOCK_WAIT_TIMEOUT = 1205;	// ER_LOCK_WAIT_TIMEOUT (also a metadata lock wait)
	constexpr unsigned ERRNO_QUERY_INTERRUPTED = 1317;	// ER_QUERY_INTERRUPTED (KILL QUERY; RB-27)
	constexpr unsigned ERRNO_CONNECTION_KILLED = 1927;	// ER_CONNECTION_KILLED

	// An outcome whose statement was completely sent (AMBIGUOUS with AMBIGUOUS_NO_RETRY) that ends when the database,
	// the network or another session's lock goes away
	inline bool AmbiguousComesBack(unsigned uiErrno)
	{
		switch (uiErrno)
		{
			case ERRNO_SERVER_GONE:
			case ERRNO_SERVER_LOST:
			case ERRNO_SERVER_SHUTDOWN:
			case ERRNO_NET_READ_ERROR:
			case ERRNO_NET_READ_INTERRUPTED:
			case ERRNO_NET_ERROR_ON_WRITE:
			case ERRNO_NET_WRITE_INTERRUPTED:
			case ERRNO_LOCK_WAIT_TIMEOUT:
			case ERRNO_QUERY_INTERRUPTED:
			case ERRNO_CONNECTION_KILLED:
				return true;

			default:	// statement timeout, deadlock, unknown or other client errors
				return false;
		}
	}

	// R and P are libsql's ESQLResult and ESQLPolicy (template parameters, so the test needs no MySQL headers).
	// bHasResultSet: the statement answered with a result set (an applied SELECT always does; without one there is no
	// data to trust, and nothing would change by sending it again).
	template <typename R, typename P>
	EVerdict Classify(R eResult, P ePolicy, unsigned uiErrno, bool bHasResultSet)
	{
		if (eResult == R::APPLIED)
			return bHasResultSet ? VERDICT_ROWS : VERDICT_FATAL;

		if (eResult == R::NOT_DELIVERED)
		{
			switch (ePolicy)
			{
				case P::TRANSIENT_CONNECTION:		// 2002/2006/2013 while sending: unreachable
				case P::RESOURCE_LIMIT:				// 1040/1203/1226: connection limits
					return VERDICT_WAIT;

				case P::INTERNAL_PROTOCOL_STATE:	// 2014/2027/2008/2000 while sending
					return VERDICT_BOUNDED;

				default:							// CONNECTION_CONFIG_FATAL, QUERY_PERMANENT
					return VERDICT_FATAL;
			}
		}

		if (eResult == R::AMBIGUOUS)
		{
			switch (ePolicy)
			{
				case P::AMBIGUOUS_NO_RETRY:
					return AmbiguousComesBack(uiErrno) ? VERDICT_WAIT : VERDICT_BOUNDED;

				case P::INTERNAL_PROTOCOL_STATE:	// 2014/2027/2008 while reading
					return VERDICT_BOUNDED;

				default:
					return VERDICT_FATAL;
			}
		}

		// PERMANENT: the server rejected the statement. ROLLED_BACK and UNEXECUTED_AT_QUIT: not results of a direct statement
		return VERDICT_FATAL;
	}

	constexpr unsigned MAX_DELAY_SECONDS = 30;
	constexpr unsigned STILL_WAITING_LOG_SECONDS = 300;

	// Seconds to wait after the given number of failed attempts (>= 1): 1, 2, 4, 8, 16, then 30
	inline unsigned RetryDelaySeconds(unsigned uiFailures)
	{
		unsigned uiDelay = 1;
		for (unsigned i = 1; i < uiFailures && uiDelay < MAX_DELAY_SECONDS; ++i)
			uiDelay *= 2;

		return uiDelay < MAX_DELAY_SECONDS ? uiDelay : MAX_DELAY_SECONDS;
	}

	enum EOutcome : int
	{
		OUTCOME_LOADED,		// accept() got the applied result
		OUTCOME_FATAL,		// not read; db must not start
		OUTCOME_STOPPED,	// db was asked to stop while waiting
	};

	enum EEvent : int
	{
		EVENT_WAITING,			// first failed attempt: from now on db waits for the database
		EVENT_STILL_WAITING,	// at most every STILL_WAITING_LOG_SECONDS of waiting
		EVENT_RECOVERED,		// an attempt after failed ones gave the data
		EVENT_FATAL,			// a FATAL outcome
		EVENT_GAVE_UP,			// the BOUNDED_ATTEMPTS-th BOUNDED outcome
		EVENT_STOPPED,
	};

	// query(): sends the statement once and returns its message. verdict(msg): Classify for it. accept(msg): takes the
	// rows; called once, only with a VERDICT_ROWS message. stop(): db was asked to stop. sleepSecond(): waits about one
	// second (a signal may end it early). report(event, attempts, waited seconds, msg or nullptr): the log.
	template <typename Query, typename Verdict, typename Accept, typename Stop, typename SleepSecond, typename Report>
	EOutcome Read(Query query, Verdict verdict, Accept accept, Stop stop, SleepSecond sleepSecond, Report report)
	{
		unsigned uiAttempts = 0;
		unsigned uiBounded = 0;
		unsigned uiWaited = 0;
		unsigned uiNextStillWaiting = STILL_WAITING_LOG_SECONDS;

		for (;;)
		{
			if (stop())
			{
				report(EVENT_STOPPED, uiAttempts, uiWaited, nullptr);
				return OUTCOME_STOPPED;
			}

			auto msg = query();
			++uiAttempts;

			const EVerdict eVerdict = verdict(msg);

			if (eVerdict == VERDICT_ROWS)
			{
				if (uiAttempts > 1)
					report(EVENT_RECOVERED, uiAttempts, uiWaited, &msg);

				accept(msg);
				return OUTCOME_LOADED;
			}

			if (eVerdict == VERDICT_BOUNDED && ++uiBounded >= BOUNDED_ATTEMPTS)
			{
				report(EVENT_GAVE_UP, uiAttempts, uiWaited, &msg);
				return OUTCOME_FATAL;
			}

			if (eVerdict != VERDICT_WAIT && eVerdict != VERDICT_BOUNDED)
			{
				report(EVENT_FATAL, uiAttempts, uiWaited, &msg);
				return OUTCOME_FATAL;
			}

			if (uiAttempts == 1)
				report(EVENT_WAITING, uiAttempts, uiWaited, &msg);
			else if (uiWaited >= uiNextStillWaiting)
			{
				report(EVENT_STILL_WAITING, uiAttempts, uiWaited, &msg);
				uiNextStillWaiting = uiWaited + STILL_WAITING_LOG_SECONDS;
			}

			for (unsigned s = RetryDelaySeconds(uiAttempts); s > 0; --s)
			{
				if (stop())
				{
					report(EVENT_STOPPED, uiAttempts, uiWaited, nullptr);
					return OUTCOME_STOPPED;
				}

				sleepSecond();
				++uiWaited;
			}
		}
	}
}
