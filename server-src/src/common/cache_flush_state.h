#pragma once

#include <cstdint>

// db cache write confirmation (step 2b-1, docs/engineering/db-step2-asyncsql-fix.md section 11): when a player or item
// cache may be dropped. No db or libsql types here, so tools/db-cache/test-cache-flush-state.cpp tests exactly this code.
//
// A flush sends the cache's current state (player: full-row UPDATE, item: full-row REPLACE, deleted item: DELETE) and
// cleared the dirty flag at once; the result was never read. A failed final write after logout was followed by a drop
// that flushed nothing, and the next login loaded the old state from the database (RB-23 BEFORE). Now every flush
// carries a token, the result is matched to it, and a cache is dropped only once its last write is known to be applied.
//
// Results never carry data and never write the database: they only move these counters. A retry is the next ordinary
// flush of the then current state (no new interval). Results of one connection arrive in order; nothing here relies on
// it. Not covered (2b-1 limits): a db crash or restart loses what was not written; uncached writes (quest, safebox,
// affect, item destroy without a cache), the game -> db link and multi-row transactions are separate work.
//
// Behaviour:
//   local change (Put, Delete)            dirty = true
//   flush sent                            dirty = false, issued + 1, token {gen, issued}
//   result APPLIED, token current         applied = max(applied, seq)
//   result not APPLIED, token current     dirty = true (AMBIGUOUS may still be applied later: never "not applied")
//   result of another generation          ignored (the object was replaced; that write is superseded)
//   durable (may be dropped)              !dirty && applied == issued
//   retry pending                         dirty only because a write failed, no local change since: the caller
//                                         re-writes it on its flush interval only (CheckFlushTimeout), never on
//                                         a path that runs every pass (an idle cache would be re-written each second)
//   last write failed                     the newest result of this object was not APPLIED; a local change or a
//                                         send does not clear it, only a newer APPLIED result does (telemetry: the
//                                         cache's own state, whatever the logout bookkeeping says)
namespace cache_flush
{
	struct Token
	{
		uint64_t gen;	// the cache object that sent the write
		uint32_t seq;	// its flush number
	};

	class State
	{
		public:
			// gen: unique per cache object for the process lifetime (a new object for the same key gets a new one).
			// bDirty: the object holds a change the database does not have yet (false when it was loaded from it).
			State(uint64_t gen, bool bDirty)
				: m_gen(gen), m_issued(0), m_applied(0), m_lastResultSeq(0), m_bDirty(bDirty), m_bRetry(false), m_bLastFailed(false)
			{
			}

			void MarkDirty()
			{
				m_bDirty = true;
				m_bRetry = false;
			}

			// A write of the current state was queued
			Token Issue()
			{
				m_bDirty = false;
				m_bRetry = false;
				return Token{ m_gen, ++m_issued };
			}

			// bApplied: ESQLResult::APPLIED. Returns false for a result this object did not send (stale generation or
			// unknown flush number); the state is then unchanged.
			bool OnResult(const Token& t, bool bApplied)
			{
				if (t.gen != m_gen || t.seq == 0 || t.seq > m_issued)
					return false;

				if (!bApplied)
				{
					// A pending local change keeps its own pace; a failure alone (or after another failure) is a retry
					if (!m_bDirty)
						m_bRetry = true;
					m_bDirty = true;
				}
				else if (t.seq > m_applied)
					m_applied = t.seq;

				// Only the newest result says whether the last write failed (a late older one does not)
				if (t.seq >= m_lastResultSeq)
				{
					m_lastResultSeq = t.seq;
					m_bLastFailed = !bApplied;
				}

				return true;
			}

			bool IsDirty() const { return m_bDirty; }
			bool IsDurable() const { return !m_bDirty && m_applied == m_issued; }
			bool RetryPending() const { return m_bRetry; }
			bool LastWriteFailed() const { return m_bLastFailed; }
			uint64_t Gen() const { return m_gen; }
			uint32_t Issued() const { return m_issued; }
			uint32_t Applied() const { return m_applied; }

		private:
			uint64_t m_gen;
			uint32_t m_issued;
			uint32_t m_applied;
			uint32_t m_lastResultSeq;
			bool m_bDirty;
			bool m_bRetry;	// implies m_bDirty
			bool m_bLastFailed;
	};
}
