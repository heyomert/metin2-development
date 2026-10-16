#ifndef __INC_METIN2_DB_DBMETRICS_H__
#define __INC_METIN2_DB_DBMETRICS_H__

#include "sql_metrics.h"

#include <cstdint>

// db process SQL telemetry: log/sql_YYYY-MM-DD.log (docs/monitoring.md -> "SQL (sql_*.log)").
// Own queue and worker (metrics_writer), so it never stalls the db loop and never shares the syslog/syserr pool.
// Everything except the writer's worker runs on the db main thread.
class CDBMetrics : public singleton<CDBMetrics>
{
	public:
		CDBMetrics();
		virtual ~CDBMetrics();

		void	Initialize();	// after every CDBManager::Connect; never throws, leaves the lines off on failure
		void	Window();		// every 10 s from CClientManager::Process
		void	Shutdown();		// after CDBManager::Quit (counts what was left unexecuted), before log_destroy

		// Every query result handed to CClientManager::AnalyzeQueryResult, before anything else looks at it
		void	NoteResult(int iType, unsigned int uiFinalErrno);

		// Player/item cache writes (step 2b-1)
		void	NoteCacheStale() { ++m_ullCacheStale; }	// result of a write whose cache object is gone or replaced
		// logged-out players past the logout timeout whose caches are not dropped yet (a write failed or is in flight)
		void	SetCacheHeld(int iHeld) { m_iCacheHeld = iHeld; }
		// player/item cache objects whose newest write failed: their own state, online or logged out
		void	SetCacheWriteFailed(int iCaches) { m_iCacheWriteFailed = iCaches; }
		void	NoteUnsavedAtQuit(unsigned int uCaches) { m_ullCacheUnsavedAtQuit += uCaches; }

		// Quest flag writes (step 2b-2)
		void	NoteQuestStale() { ++m_ullQuestStale; }	// result of a write whose entry is gone or replaced
		void	SetQuestWrites(int iPending, int iFailed) { m_iQuestPending = iPending; m_iQuestWriteFailed = iFailed; }
		void	NoteQuestUnsavedAtQuit(unsigned int uWrites) { m_ullQuestUnsavedAtQuit += uWrites; }

	private:
		enum ESave
		{
			SAVE_PLAYER,
			SAVE_ITEM,
			DESTROY_ITEM,
			SAVE_QUEST,
			SAVE_SAFEBOX,
			AWARD_TAKEN,
			SAVE_MAX,
		};

		void	Emit(bool bFinal);

		bool					m_bEnabled;
		metrics_writer			m_writer;
		sql_metrics_reporter	m_sql;

		uint64_t	m_aullOk[SAVE_MAX];
		uint64_t	m_aullErr[SAVE_MAX];
		uint64_t	m_ullCacheStale;			// Δ per window
		int			m_iCacheHeld;				// current value
		int			m_iCacheWriteFailed;		// current value
		uint64_t	m_ullCacheUnsavedAtQuit;	// Δ (only the final window can have it)
		int			m_iQuestPending;			// current value: quest writes not yet confirmed
		int			m_iQuestWriteFailed;		// current value: of those, the newest write failed
		uint64_t	m_ullQuestStale;			// Δ
		uint64_t	m_ullQuestUnsavedAtQuit;	// Δ (only the final window can have it)
};

#endif
