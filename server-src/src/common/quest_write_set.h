#pragma once

#include "common/cache_flush_state.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <tuple>
#include <vector>

// Quest flag writes not yet confirmed (step 2b-2, docs/engineering/db-step2-asyncsql-fix.md section 11). No db or libsql
// types here, so tools/db-cache/test-quest-write-set.cpp tests exactly this code.
//
// game sends only the quest flags that changed and then forgets them (quest::PC::Save); db wrote each with REPLACE (value
// != 0) or DELETE (value == 0) and never read the result. A refused final write lost the player's quest state: the next
// load read the old row (RB-24 BEFORE). Quest has no db cache, every load reads the database, so the write itself is kept
// until it is confirmed and every load of that character sees it.
//
// One entry per (pid, quest, state) while a write of it is unconfirmed; it holds the newest value game sent and the
// flush state of 2b-1 (common/cache_flush_state.h). A save updates the entry and is sent at once (as before: one write per
// changed flag). A result moves only the entry's state: a confirmed newest write drops the entry, anything else keeps it
// dirty, and the retry writes the entry's current value, never a stored statement. A load (RESULT_QUEST_LOAD) merges the
// entries of its character over the database rows: writes and loads share one FIFO connection, so every write sent
// before the load has its result first, and later writes are already in the entry.
//
// Limits (2b-2): only while the db process lives (a crash or restart loses what is not written; transactions: D-8);
// a save lost between game and db is not seen (A-44); pid 0 rows are global event flags written by db's own async path
// and are never tracked; other writers of the quest table (guild withdraw_time, character delete) are not covered.
namespace quest_write
{
	struct Key
	{
		uint32_t	pid;
		std::string	name;
		std::string	state;

		bool operator<(const Key& o) const { return std::tie(pid, name, state) < std::tie(o.pid, o.name, o.state); }
	};

	// One statement to send: REPLACE when value != 0, DELETE when value == 0 (the rule of QUERY_QUEST_SAVE)
	struct Write
	{
		Key			key;
		int32_t		value;
		cache_flush::Token	token;
	};

	class Set
	{
		public:
			// pid 0: global event flags, db's own path; never tracked
			static bool Tracks(uint32_t pid) { return pid != 0; }

			// A changed flag from game: the entry takes the newest value and its write is sent now
			Write Save(const Key& k, int32_t value, time_t now)
			{
				auto it = m_entries.find(k);
				if (it == m_entries.end())
					it = m_entries.emplace(k, Entry{ value, cache_flush::State(m_nextGen++, true), now }).first;
				else
				{
					it->second.value = value;
					it->second.st.MarkDirty();
				}
				return Issue(it->first, it->second, now);
			}

			// bApplied: ESQLResult::APPLIED. False for a result no current entry sent (dropped or replaced entry, unknown
			// flush number); nothing changes then. A confirmed newest write without a later change drops the entry.
			bool OnResult(const Key& k, const cache_flush::Token& t, bool bApplied)
			{
				auto it = m_entries.find(k);
				if (it == m_entries.end() || !it->second.st.OnResult(t, bApplied))
					return false;

				if (it->second.st.IsDurable())
					m_entries.erase(it);
				return true;
			}

			// Rewrites of entries whose write failed, each at most once per interval since its last send (the caller
			// passes db's player flush interval; called once a second)
			std::vector<Write> DueRetries(time_t now, time_t interval)
			{
				std::vector<Write> v;
				for (auto& kv : m_entries)
					if (kv.second.st.IsDirty() && now - kv.second.lastSend > interval)
						v.push_back(Issue(kv.first, kv.second, now));
				return v;
			}

			// The character's entries over its database rows: value 0 removes the row, any other value replaces or adds it.
			// Row: TQuestTable (dwPID, szName, szState, lValue).
			template <class Row>
			void MergeInto(uint32_t pid, std::vector<Row>& rows) const
			{
				for (auto it = m_entries.lower_bound(Key{ pid, std::string(), std::string() }); it != m_entries.end() && it->first.pid == pid; ++it)
				{
					const Key& k = it->first;
					auto r = std::find_if(rows.begin(), rows.end(), [&k](const Row& row) {
						return k.name == row.szName && k.state == row.szState;
					});

					if (it->second.value == 0)
					{
						if (r != rows.end())
							rows.erase(r);
					}
					else if (r != rows.end())
						r->lValue = it->second.value;
					else
					{
						Row n{};
						n.dwPID = pid;
						Copy(n.szName, sizeof(n.szName), k.name);
						Copy(n.szState, sizeof(n.szState), k.state);
						n.lValue = it->second.value;
						rows.push_back(n);
					}
				}
			}

			// The character is deleted: nothing of it is written again (its in-flight results become stale)
			void DropPid(uint32_t pid)
			{
				auto it = m_entries.lower_bound(Key{ pid, std::string(), std::string() });
				while (it != m_entries.end() && it->first.pid == pid)
					it = m_entries.erase(it);
			}

			size_t Size() const { return m_entries.size(); }

			size_t FailedCount() const
			{
				size_t n = 0;
				for (const auto& kv : m_entries)
					n += kv.second.st.LastWriteFailed() ? 1 : 0;
				return n;
			}

			// Shutdown report: every entry is a write not confirmed (confirmed ones are gone); fn(pid, count) per character
			template <class Fn>
			void ForEachUnconfirmedPid(Fn fn) const
			{
				for (auto it = m_entries.begin(); it != m_entries.end();)
				{
					const uint32_t pid = it->first.pid;
					size_t n = 0;
					for (; it != m_entries.end() && it->first.pid == pid; ++it)
						++n;
					fn(pid, n);
				}
			}

		private:
			struct Entry
			{
				int32_t				value;
				cache_flush::State	st;
				time_t				lastSend;
			};

			static Write Issue(const Key& k, Entry& e, time_t now)
			{
				e.lastSend = now;
				return Write{ k, e.value, e.st.Issue() };
			}

			static void Copy(char* dst, size_t size, const std::string& src)
			{
				const size_t n = std::min(size - 1, src.size());
				std::memcpy(dst, src.data(), n);
				dst[n] = '\0';
			}

			std::map<Key, Entry>	m_entries;
			uint64_t				m_nextGen = 1;
	};
}
