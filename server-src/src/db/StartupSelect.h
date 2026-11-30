#pragma once

// One read-only SELECT at db start (db/StartupRead.h): waited on while the database can come back, a few attempts for a
// client/protocol state, db does not start otherwise. Moved from GuildManager.cpp unchanged (A-51 uses it for the item ID
// ledger). Includers that compare startup_read's error numbers with the MySQL headers do so where they include them.

#include "DBManager.h"
#include "StartupRead.h"

#include <memory>

namespace startup_select
{
	typedef std::unique_ptr<SQLMsg> TStartupMsg;

	// One read-only SELECT at db start (db/StartupRead.h): accept(res) gets the applied result only. pszTag and pszWhat name
	// it in syserr ("GUILD_BOOT", "guild table"). Returns false when db must not start (not readable, or asked to stop).
	template <typename Accept>
	inline bool StartupSelect(const char* pszQuery, const char* pszTag, const char* pszWhat, Accept accept)
	{
		const startup_read::EOutcome eOutcome = startup_read::Read(
			[pszQuery]() { return CDBManager::instance().DirectQuery(pszQuery); },
			[](const TStartupMsg& msg) {
				return startup_read::Classify(msg->eResult, msg->ePolicy, msg->uiSQLErrno, msg->Get() && msg->Get()->pSQLResult);
			},
			[&accept](TStartupMsg& msg) { accept(msg->Get()); },
			[]() { return thecore_is_shutdowned() != 0; },
			// The wait is alive: tick like the main loop does, so the CPU-time checkpoint (libthecore signal.cpp) never
			// takes a long wait for a hang
			[]() { sleep(1); thecore_tick(); },
			[pszTag, pszWhat](startup_read::EEvent eEvent, unsigned uiAttempts, unsigned uiWaited, const TStartupMsg* pMsg)
			{
				const char* pszResult = pMsg ? SQLResultName((*pMsg)->eResult) : "-";
				const char* pszPolicy = pMsg ? SQLPolicyName((*pMsg)->ePolicy) : "-";
				const unsigned uiErrno = pMsg ? (*pMsg)->uiSQLErrno : 0;

				switch (eEvent)
				{
					case startup_read::EVENT_WAITING:
						sys_err("%s: %s not read (result=%s policy=%s errno=%u); waiting for the database, the main loop does not start until it is read",
								pszTag, pszWhat, pszResult, pszPolicy, uiErrno);
						break;

					case startup_read::EVENT_STILL_WAITING:
						sys_err("%s: still waiting for the %s: %u attempts, %u s (result=%s policy=%s errno=%u)",
								pszTag, pszWhat, uiAttempts, uiWaited, pszResult, pszPolicy, uiErrno);
						break;

					case startup_read::EVENT_RECOVERED:
						sys_err("%s: %s read after %u attempts, %u s of waiting", pszTag, pszWhat, uiAttempts, uiWaited);
						break;

					case startup_read::EVENT_FATAL:
						sys_err("%s: %s cannot be read (result=%s policy=%s errno=%u, attempt %u); db does not start",
								pszTag, pszWhat, pszResult, pszPolicy, uiErrno, uiAttempts);
						break;

					case startup_read::EVENT_GAVE_UP:
						sys_err("%s: %s still not read after %u client/protocol failures (result=%s policy=%s errno=%u, attempt %u); db does not start",
								pszTag, pszWhat, startup_read::BOUNDED_ATTEMPTS, pszResult, pszPolicy, uiErrno, uiAttempts);
						break;

					case startup_read::EVENT_STOPPED:
						sys_err("%s: stop requested while waiting for the %s (%u attempts, %u s); db does not start",
								pszTag, pszWhat, uiAttempts, uiWaited);
						break;
				}
			});

		return eOutcome == startup_read::OUTCOME_LOADED;
	}
}
