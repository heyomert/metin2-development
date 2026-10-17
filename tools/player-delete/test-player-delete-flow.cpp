// TEST TOOL ONLY (no runtime code). A-17 d21 character delete: the step order and decisions of
// server-src/src/common/player_delete_flow.h, run as is (db uses the same header) against a model of the rows and of
// db's memory. The player cache, the item caches and the quest writes use the real 2b-1/2b-2 state classes
// (common/cache_flush_state.h, common/quest_write_set.h); the model only stores values and queues statements.
// The flow db ran before this change is modelled too (LegacyRun) and must fail the same checks: the checks find the
// RB-25 BEFORE loss.
//
//   c++ -std=c++20 -I server-src/src -o test-player-delete-flow tools/player-delete/test-player-delete-flow.cpp && ./test-player-delete-flow
#include "common/player_delete_flow.h"
#include "common/cache_flush_state.h"
#include "common/quest_write_set.h"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace pd = player_delete;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		if (!ok || getenv("VERBOSE"))
			printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	constexpr uint32_t PID = 38;
	constexpr int32_t POS_DB = 100;		// what the player row holds
	constexpr int32_t POS_CACHE = 200;	// the dirty player cache (walked since the last write)
	const std::set<uint32_t> kItems{ 1001, 1002, 1003 };	// 1003 is not cached (never loaded into the set)

	// What a statement reports and whether the server executed it. libsql reports 0 rows for any failed statement
	// (SQLMsg::StoreFailed); AMBIGUOUS may still have been executed.
	enum class R { APPLIED_1, APPLIED_0, APPLIED_2, NOT_DELIVERED, AMBIGUOUS_NOT_RUN, AMBIGUOUS_RAN, PERMANENT, UNEXECUTED };
	const R kAll[] = { R::APPLIED_1, R::APPLIED_0, R::APPLIED_2, R::NOT_DELIVERED, R::AMBIGUOUS_NOT_RUN, R::AMBIGUOUS_RAN,
		R::PERMANENT, R::UNEXECUTED };

	const char* Name(R r)
	{
		switch (r)
		{
			case R::APPLIED_1: return "APPLIED+1";
			case R::APPLIED_0: return "APPLIED+0";
			case R::APPLIED_2: return "APPLIED+2";
			case R::NOT_DELIVERED: return "NOT_DELIVERED";
			case R::AMBIGUOUS_NOT_RUN: return "AMBIGUOUS(not run)";
			case R::AMBIGUOUS_RAN: return "AMBIGUOUS(ran)";
			case R::PERMANENT: return "PERMANENT";
			case R::UNEXECUTED: return "UNEXECUTED_AT_QUIT";
		}
		return "?";
	}

	bool Ran(R r) { return r == R::APPLIED_1 || r == R::APPLIED_2 || r == R::AMBIGUOUS_RAN; }

	pd::SStep Reported(R r)
	{
		switch (r)
		{
			case R::APPLIED_1: return { true, 1 };
			case R::APPLIED_0: return { true, 0 };
			case R::APPLIED_2: return { true, 2 };
			default: return { false, 0 };
		}
	}

	// Results per statement. When a statement runs and is APPLIED, the model reports the rows it really changed
	// (WHERE id=<account> AND pidN=..., REPLACE 1 or 2, DELETE of one player row); APPLIED+0 never runs.
	struct Script
	{
		R slot = R::APPLIED_1, archive = R::APPLIED_1, restore = R::APPLIED_1, player = R::APPLIED_1, items = R::APPLIED_1;
	};

	struct CacheObj
	{
		cache_flush::State st;
		int32_t value;
		bool tombstone = false;
	};

	struct Queued	// a ReturnQuery/AsyncQuery statement; applied in order when the model drains
	{
		enum Kind { ITEM_DELETE, OWNED_DELETES } kind;
		uint32_t id;
		cache_flush::Token token;
	};

	struct World
	{
		// rows
		bool slotHeld = true;					// player_index slot of the account holds PID
		int archiveRows = 0;					// player_deleted rows with id = PID (primary key)
		std::optional<int32_t> playerRow = POS_DB;
		std::set<uint32_t> itemRows = kItems;
		bool ownedRows = true;					// quest/affect/guild_member/pricelist/messenger rows
		// db memory
		bool loginSlot = true;
		std::optional<CacheObj> playerCache;
		std::map<uint32_t, CacheObj> itemCache;	// m_map_itemCache (tombstones stay here)
		bool itemSetHeld = true;				// m_map_pkItemCacheSetPtr[PID]
		std::set<uint32_t> itemSet{ 1001, 1002 };
		quest_write::Set quests;
		std::vector<Queued> queue;
		uint64_t nextGen = 10;

		World()
		{
			playerCache = CacheObj{ cache_flush::State(nextGen++, true), POS_CACHE };
			for (uint32_t id : itemSet)
				itemCache.emplace(id, CacheObj{ cache_flush::State(nextGen++, false), int32_t(id) });
		}

		// Statements queued before are applied first (FIFO on the main connection)
		void Drain()
		{
			for (const Queued& q : queue)
			{
				if (q.kind == Queued::OWNED_DELETES)
				{
					ownedRows = false;
					continue;
				}
				itemRows.erase(q.id);
				auto it = itemCache.find(q.id);
				if (it != itemCache.end())
					it->second.st.OnResult(q.token, true);
			}
			queue.clear();
		}

		// The logout timeout flush (UpdateLogoutPlayer -> FlushPlayerCaches): writes what the caches hold, applied
		void FlushCaches()
		{
			if (playerCache && playerCache->st.IsDirty())
			{
				const cache_flush::Token t = playerCache->st.Issue();
				playerRow = playerCache->value;		// REPLACE INTO player: recreates the row if it was deleted
				playerCache->st.OnResult(t, true);
			}
			if (itemSetHeld)
				for (uint32_t id : itemSet)
				{
					CacheObj& c = itemCache.at(id);
					if (!c.st.IsDirty())
						continue;
					const cache_flush::Token t = c.st.Issue();
					if (c.tombstone)
						itemRows.erase(id);
					else
						itemRows.insert(id);
					c.st.OnResult(t, true);
				}
		}
	};

	struct Crash {};

	// The db side of player_delete::Run, on the model
	struct ModelOps
	{
		World& w;
		Script s;
		bool legacyInsert = false;	// the old archive statement: INSERT (a second row of the pid is a duplicate key)
		std::vector<std::string> calls;
		int sync = 0, async = 0, returnQueries = 0;
		std::vector<pd::EReport> reports;
		int replies = 0;
		bool reply = false;
		int crashAfter = -1;	// throw Crash once this many calls were made
		pd::SStep slotReported;	// what the slot UPDATE reported in this run

		ModelOps(World& world, Script script, bool legacy = false) : w(world), s(script), legacyInsert(legacy) {}

		void Call(const std::string& c)
		{
			calls.push_back(c);
			if (crashAfter >= 0 && int(calls.size()) >= crashAfter)
				throw Crash{};
		}

		pd::SStep RemoveSlot()
		{
			++sync;
			pd::SStep rep = Reported(s.slot);
			if (Ran(s.slot))
			{
				if (rep.bApplied)
					rep.uiAffectedRows = w.slotHeld ? 1 : 0;	// WHERE id=<account> AND pidN=<pid>: at most that row
				w.slotHeld = false;
			}
			slotReported = rep;
			Call("RemoveSlot");
			return rep;
		}
		pd::SStep Archive()
		{
			++sync;
			pd::SStep rep = Reported(s.archive);
			if (Ran(s.archive))
			{
				if (legacyInsert && w.archiveRows > 0)
					rep = { false, 0 };						// INSERT: duplicate key, nothing written
				else
				{
					if (rep.bApplied)
						rep.uiAffectedRows = w.archiveRows > 0 ? 2 : 1;	// REPLACE: deleted the old row + inserted
					w.archiveRows = 1;
				}
			}
			Call("Archive");
			return rep;
		}
		pd::SStep RestoreSlot()
		{
			++sync;
			pd::SStep rep = Reported(s.restore);
			if (Ran(s.restore))
			{
				if (rep.bApplied)
					rep.uiAffectedRows = w.slotHeld ? 0 : 1;	// WHERE id=<account> AND pidN=0
				w.slotHeld = true;
			}
			Call("RestoreSlot");
			return rep;
		}
		void LogDeleted() { Call("LogDeleted"); }
		void DropCaches()
		{
			w.playerCache.reset();
			if (w.itemSetHeld)
			{
				for (uint32_t id : w.itemSet)
				{
					CacheObj& c = w.itemCache.at(id);
					c.tombstone = true;
					c.st.MarkDirty();
					w.queue.push_back({ Queued::ITEM_DELETE, id, c.st.Issue() });
					++returnQueries;
				}
				w.itemSet.clear();
				w.itemSetHeld = false;
			}
			Call("DropCaches");
		}
		void DropQuestWrites()
		{
			w.quests.DropPid(PID);
			Call("DropQuestWrites");
		}
		pd::SStep DeletePlayerRow()
		{
			++sync;
			pd::SStep rep = Reported(s.player);
			if (Ran(s.player))
			{
				if (rep.bApplied)
					rep.uiAffectedRows = w.playerRow ? 1 : 0;
				w.playerRow.reset();
			}
			Call("DeletePlayerRow");
			return rep;
		}
		pd::SStep DeleteItemRows()
		{
			++sync;
			if (Ran(s.items))
				w.itemRows.clear();
			Call("DeleteItemRows");
			return Reported(s.items);
		}
		void QueueOwnedRowDeletes()
		{
			async += 5;
			w.queue.push_back({ Queued::OWNED_DELETES, 0, {} });
			Call("QueueOwnedRowDeletes");
		}
		void ClearSlot()
		{
			w.loginSlot = false;
			Call("ClearSlot");
		}
		void Report(pd::EReport e, const pd::SStep&)
		{
			reports.push_back(e);
			Call("Report" + std::to_string(int(e)));
		}
		void Reply(bool bDeleted)
		{
			++replies;
			reply = bDeleted;
			Call(bDeleted ? "Reply(SUCCESS)" : "Reply(FAILED)");
		}
	};

	// The flow of __RESULT_PLAYER_DELETE before this change (main 6011274a0), on the same model
	pd::EOutcome LegacyRun(ModelOps& ops)
	{
		pd::SStep a = ops.Archive();
		if (a.uiAffectedRows == 0)
		{
			ops.Reply(false);
			return pd::OUTCOME_FAILED;
		}
		ops.LogDeleted();
		ops.DropCaches();
		ops.DropQuestWrites();
		pd::SStep slot = ops.RemoveSlot();
		if (slot.uiAffectedRows == 0)
		{
			ops.Reply(false);
			return pd::OUTCOME_FAILED;
		}
		ops.DeletePlayerRow();
		ops.DeleteItemRows();
		ops.QueueOwnedRowDeletes();
		ops.ClearSlot();
		ops.Reply(true);
		return pd::OUTCOME_DELETED;
	}

	// A quest flag write of the character that failed and waits for its retry (2b-2), and one still in flight
	struct QuestSetup
	{
		cache_flush::Token inflight;
		quest_write::Key failedKey{ PID, "main_quest_lv1", "__status" };
		quest_write::Key inflightKey{ PID, "other_quest", "__status" };
	};

	QuestSetup AddQuestWrites(World& w)
	{
		QuestSetup q;
		const quest_write::Write f = w.quests.Save(q.failedKey, 7, 1000);
		w.quests.OnResult(q.failedKey, f.token, false);
		q.inflight = w.quests.Save(q.inflightKey, 9, 1000).token;
		return q;
	}

	// The memory and rows of the character, compared before/after a failed delete
	struct Snapshot
	{
		bool slotHeld; int archiveRows; std::optional<int32_t> playerRow; std::set<uint32_t> itemRows; bool ownedRows;
		bool loginSlot; bool playerCache; int32_t playerValue; bool playerDirty; uint32_t playerIssued;
		bool itemSetHeld; std::set<uint32_t> itemSet; int tombstones; size_t queued;
		size_t quests; size_t questsFailed;

		bool operator==(const Snapshot&) const = default;
	};

	Snapshot Take(const World& w)
	{
		Snapshot s{ w.slotHeld, w.archiveRows, w.playerRow, w.itemRows, w.ownedRows, w.loginSlot, bool(w.playerCache),
			w.playerCache ? w.playerCache->value : 0, w.playerCache && w.playerCache->st.IsDirty(),
			w.playerCache ? w.playerCache->st.Issued() : 0, w.itemSetHeld, w.itemSet, 0, w.queue.size(), w.quests.Size(),
			w.quests.FailedCount() };
		for (const auto& [id, c] : w.itemCache)
			s.tombstones += c.tombstone ? 1 : 0;
		return s;
	}

	size_t IndexOf(const std::vector<std::string>& v, const std::string& c)
	{
		for (size_t i = 0; i < v.size(); ++i)
			if (v[i] == c)
				return i;
		return v.size();
	}

	bool Has(const std::vector<std::string>& v, const std::string& c) { return IndexOf(v, c) != v.size(); }

	// Irreversible effects on the character (a failed delete must never do one). The archive and putting the slot
	// back are writes too, allowed only after the commit (checked separately).
	const char* const kIrreversible[] = { "DropCaches", "DropQuestWrites", "DeletePlayerRow", "DeleteItemRows",
		"QueueOwnedRowDeletes", "ClearSlot" };

	bool Irreversible(const ModelOps& o)
	{
		for (const char* c : kIrreversible)
			if (Has(o.calls, c))
				return true;
		return false;
	}

	struct RunResult
	{
		std::shared_ptr<World> world;	// ops.w refers to it
		pd::EOutcome outcome;
		ModelOps ops;
		Snapshot before, after;
	};

	RunResult RunOnce(const Script& s, bool legacy = false)
	{
		auto w = std::make_shared<World>();
		AddQuestWrites(*w);
		ModelOps ops(*w, s, legacy);
		const Snapshot before = Take(*w);
		const pd::EOutcome o = legacy ? LegacyRun(ops) : pd::Run(ops);
		return { w, o, ops, before, Take(*w) };
	}

	// ---- the invariants every scenario must keep ----
	// I1 FAILED => no irreversible effect; rows, caches and quest writes unchanged (the slot as the statements left it)
	// I2 archive, putting the slot back and every irreversible effect only after a slot UPDATE of APPLIED + 1 row;
	//    irreversible effects only after the archive; putting the slot back only after the archive
	// I3 FAILED => no player_deleted row that blocks the next delete (only an unproven archive that ran leaves one,
	//    and the next normal delete overwrites it)
	// I4 DELETED => archived, caches dropped, the character's quest writes dropped, login slot cleared
	// I5 the SUCCESS line only after a committed slot UPDATE and a proven archive; never on FAILED
	// I6 exactly one reply; SUCCESS <=> outcome != FAILED
	// I7 DELETED_KEPT => nothing dropped or deleted (only the login slot cleared)
	std::string CheckInvariants(const RunResult& r, const Script&)
	{
		const ModelOps& o = r.ops;
		const size_t removeAt = IndexOf(o.calls, "RemoveSlot");
		const bool committed = removeAt == 0 && pd::ExactlyOneRow(o.slotReported);
		const size_t archiveAt = IndexOf(o.calls, "Archive");

		if (o.replies != 1) return "I6 reply count";
		if (o.reply != (r.outcome != pd::OUTCOME_FAILED)) return "I6 reply value";
		if (!committed && (Irreversible(o) || Has(o.calls, "Archive") || Has(o.calls, "RestoreSlot")))
			return "I2 write without a commit";
		for (const char* c : kIrreversible)
			if (Has(o.calls, c) && (IndexOf(o.calls, c) < removeAt || IndexOf(o.calls, c) < archiveAt))
				return std::string("I2 ") + c + " before the commit or the archive";
		if (Has(o.calls, "RestoreSlot") && IndexOf(o.calls, "RestoreSlot") < archiveAt) return "I2 slot put back before the archive";
		if (r.outcome == pd::OUTCOME_FAILED)
		{
			if (Irreversible(o)) return "I1 irreversible effect on FAILED";
			Snapshot expect = r.before;
			expect.slotHeld = r.after.slotHeld;
			expect.archiveRows = r.after.archiveRows;
			if (!(r.after == expect)) return "I1 state changed on FAILED";
			if (r.after.archiveRows > 1) return "I3 more than one player_deleted row";
			if (Has(o.calls, "LogDeleted")) return "I5 SUCCESS line on FAILED";
		}
		if (Has(o.calls, "LogDeleted") && (!committed || IndexOf(o.calls, "LogDeleted") < archiveAt || Has(o.calls, "RestoreSlot")))
			return "I5 SUCCESS before commit and archive";
		if (r.outcome == pd::OUTCOME_DELETED)
		{
			if (r.after.archiveRows != 1) return "I4 not archived on DELETED";
			if (r.after.playerCache || r.after.itemSetHeld) return "I4 caches kept on DELETED";
			if (r.after.quests != 0) return "I4 quest writes kept on DELETED";
			if (r.after.loginSlot) return "I4 login slot kept on DELETED";
		}
		if (r.outcome == pd::OUTCOME_DELETED_KEPT)
		{
			for (const char* c : kIrreversible)
				if (std::string(c) != "ClearSlot" && Has(o.calls, c))
					return std::string("I7 ") + c + " without the archive";
			if (!r.after.playerCache || !r.after.itemSetHeld || r.after.quests != r.before.quests) return "I7 caches dropped";
			if (r.after.itemRows != kItems || !r.after.playerRow || !r.after.ownedRows) return "I7 rows deleted";
			if (r.after.loginSlot) return "I7 login slot kept";
		}
		return "";
	}

	// After a FAILED attempt that left the character in its slot, a normal delete must succeed (no blocking residue)
	std::string CheckNextDelete(RunResult& r)
	{
		if (r.outcome != pd::OUTCOME_FAILED || !r.world->slotHeld)
			return "";
		World& w = *r.world;
		ModelOps next(w, Script{});
		if (pd::Run(next) != pd::OUTCOME_DELETED) return "I3 next normal delete not DELETED";
		if (w.archiveRows != 1) return "I3 next normal delete archive rows";
		return "";
	}

	std::string Desc(const Script& s)
	{
		return std::string("slot=") + Name(s.slot) + " archive=" + Name(s.archive) + " restore=" + Name(s.restore) +
			" player=" + Name(s.player) + " items=" + Name(s.items);
	}

	// T1 only APPLIED + 1 commits
	void TestSlotResults()
	{
		for (R r : kAll)
		{
			Script s; s.slot = r;
			RunResult res = RunOnce(s);
			const bool expectDeleted = r == R::APPLIED_1 || r == R::APPLIED_2;	// APPLIED+2: the model reports the 1 row it changed
			const std::string n = std::string("T1 slot ") + Name(r);
			check((res.outcome == pd::OUTCOME_DELETED) == expectDeleted, n + " commits only when APPLIED+1");
			if (!expectDeleted)
			{
				check(res.ops.calls == std::vector<std::string>{ "RemoveSlot", "Report0", "Reply(FAILED)" },
					n + ": calls are RemoveSlot, report, FAILED only");
				check(res.ops.sync == 1 && res.ops.async == 0 && res.ops.returnQueries == 0, n + ": one statement, nothing queued");
				check(res.after.archiveRows == 0, n + ": no player_deleted row");
			}
			check(CheckInvariants(res, s).empty(), n + " invariants " + CheckInvariants(res, s));
			check(CheckNextDelete(res).empty(), n + " next delete " + CheckNextDelete(res));
		}
		// The decision itself, on the raw reported values
		check(pd::ExactlyOneRow({ true, 1 }) && !pd::ExactlyOneRow({ true, 0 }) && !pd::ExactlyOneRow({ true, 2 }) &&
			!pd::ExactlyOneRow({ false, 1 }) && !pd::ExactlyOneRow({ false, 0 }), "T1 ExactlyOneRow: only APPLIED + 1");
		check(pd::Archived({ true, 1 }) && pd::Archived({ true, 2 }) && !pd::Archived({ true, 0 }) && !pd::Archived({ true, 3 }) &&
			!pd::Archived({ false, 1 }), "T1 Archived: APPLIED + 1 or 2 (REPLACE)");
	}

	// T2 the normal delete keeps its statements; only INSERT -> REPLACE and the archive moved after the slot UPDATE
	void TestSuccessOrder()
	{
		RunResult r = RunOnce(Script{});
		check(r.outcome == pd::OUTCOME_DELETED, "T2 normal delete is DELETED");
		check(r.ops.calls == std::vector<std::string>{ "RemoveSlot", "Archive", "LogDeleted", "DropCaches", "DropQuestWrites",
			"DeletePlayerRow", "DeleteItemRows", "QueueOwnedRowDeletes", "ClearSlot", "Reply(SUCCESS)" }, "T2 exact order");
		check(r.ops.reports.empty(), "T2 no report");
		// The old flow: INSERT, UPDATE, DELETE player, DELETE item (synchronous), one tombstone DELETE per cached item
		// (ReturnQuery), five async deletes.
		check(r.ops.sync == 4, "T2 four synchronous statements (as before)");
		check(r.ops.returnQueries == 2, "T2 one tombstone DELETE per cached item (as before)");
		check(r.ops.async == 5, "T2 five async deletes (as before)");
		World& w = *r.world;
		w.Drain();
		check(!w.slotHeld && w.archiveRows == 1 && !w.playerRow && w.itemRows.empty() && !w.ownedRows,
			"T2 rows: out of the slot, archived once, player/item/owned rows gone");
		w.FlushCaches();
		check(!w.playerRow && w.itemRows.empty(), "T2 a later logout flush writes nothing back (caches dropped)");

		RunResult legacy = RunOnce(Script{}, true);
		check(legacy.ops.sync == r.ops.sync && legacy.ops.async == r.ops.async && legacy.ops.returnQueries == r.ops.returnQueries,
			"T2 statement counts equal to the old flow");
	}

	// T3 slot removed, archive not proven: put the slot back and fail; if that fails too, keep everything
	void TestArchiveFailure()
	{
		for (R a : kAll)
		{
			if (a == R::APPLIED_1 || a == R::APPLIED_2)	// archived (the model reports 1 row)
				continue;
			const std::string n = std::string("T3 archive ") + Name(a);
			{
				Script s; s.archive = a;
				RunResult res = RunOnce(s);
				check(res.outcome == pd::OUTCOME_FAILED, n + ", slot put back -> FAILED");
				check(res.ops.calls == std::vector<std::string>{ "RemoveSlot", "Archive", "RestoreSlot", "Report1", "Reply(FAILED)" },
					n + ": put back, no drop, no delete, no SUCCESS line");
				check(res.ops.sync == 3, n + ": one extra statement on this path only");
				check(res.after.slotHeld && res.after.itemRows == kItems && res.after.playerRow == POS_DB && res.after.playerCache,
					n + ": still in its slot, rows and caches as before");
				check(res.after.archiveRows == (Ran(a) ? 1 : 0), n + ": a row only if the unproven archive ran");
				check(CheckInvariants(res, s).empty(), n + " invariants " + CheckInvariants(res, s));
				check(CheckNextDelete(res).empty(), n + ": the next normal delete succeeds " + CheckNextDelete(res));
			}
			for (R rs : kAll)
			{
				if (rs == R::APPLIED_1 || rs == R::APPLIED_2)	// put back (the model reports 1 row)
					continue;
				Script s; s.archive = a; s.restore = rs;
				RunResult res = RunOnce(s);
				const std::string m = n + ", put back " + Name(rs);
				check(res.outcome == pd::OUTCOME_DELETED_KEPT, m + " -> DELETED_KEPT");
				check(res.ops.calls == std::vector<std::string>{ "RemoveSlot", "Archive", "RestoreSlot", "Report2", "ClearSlot",
					"Reply(SUCCESS)" }, m + ": no drop, no row delete");
				check(CheckInvariants(res, s).empty(), m + " invariants " + CheckInvariants(res, s));
				World& w = *res.world;
				w.Drain();
				check(w.itemRows == kItems && w.playerRow && w.ownedRows, m + ": every row kept (no loss)");
				w.FlushCaches();
				check(w.playerRow == POS_CACHE, m + ": the logout flush writes the latest progress into the kept row");
				check(w.playerRow && !w.loginSlot, m + ": not a full cleanup (player row kept: name taken until removed by hand)");
			}
		}
	}

	// T4 post-commit statements: results reported, the reply stays SUCCESS
	void TestWindow2Visibility()
	{
		for (R r : kAll)
		{
			Script s; s.player = r;
			RunResult res = RunOnce(s);
			const bool bad = !(r == R::APPLIED_1 || r == R::APPLIED_2);	// a run DELETE reports the 1 row it removed
			check(res.outcome == pd::OUTCOME_DELETED && res.ops.reply, std::string("T4 player DELETE ") + Name(r) + ": still SUCCESS");
			check(Has(res.ops.calls, "Report3") == bad, std::string("T4 player DELETE ") + Name(r) + (bad ? " reported" : " not reported"));
		}
		for (R r : kAll)
		{
			Script s; s.items = r;
			RunResult res = RunOnce(s);
			const bool bad = !Reported(r).bApplied;	// 0 rows is fine: every item may have been cached
			check(res.outcome == pd::OUTCOME_DELETED && res.ops.reply, std::string("T4 item DELETE ") + Name(r) + ": still SUCCESS");
			check(Has(res.ops.calls, "Report4") == bad, std::string("T4 item DELETE ") + Name(r) + (bad ? " reported" : " not reported"));
		}
	}

	// T5 2b-1/2b-2 state across a failed delete: kept as is, in-flight results still match, retries still due
	void TestFailedDeleteKeepsCacheState()
	{
		World w;
		const QuestSetup q = AddQuestWrites(w);
		// a player write and an item write still in flight when the delete arrives
		const cache_flush::Token pTok = w.playerCache->st.Issue();
		w.playerCache->st.MarkDirty();	// changed again after that write was sent
		CacheObj& item = w.itemCache.at(1001);
		item.st.MarkDirty();
		const cache_flush::Token iTok = item.st.Issue();
		const Snapshot before = Take(w);

		Script s; s.slot = R::PERMANENT;	// the RB-25 fault: 1644 from the trigger
		ModelOps ops(w, s);
		check(pd::Run(ops) == pd::OUTCOME_FAILED, "T5 1644 on the slot -> FAILED");
		check(Take(w) == before, "T5 rows, player cache, item set and quest set unchanged");
		if (!w.playerCache)
		{
			check(false, "T5 the failed delete dropped the player cache");
			return;
		}
		check(w.playerCache->st.OnResult(pTok, true), "T5 the in-flight player result still matches its cache");
		check(item.st.OnResult(iTok, true) && item.st.IsDurable(), "T5 the in-flight item result matches, item durable");
		check(w.quests.OnResult(q.inflightKey, q.inflight, true), "T5 the in-flight quest result still matches");
		const auto due = w.quests.DueRetries(1000 + 421, 420);
		check(due.size() == 1 && due[0].key.name == "main_quest_lv1", "T5 the failed quest write is still retried");
		w.FlushCaches();
		check(w.playerRow == POS_CACHE && w.itemRows.count(1001) == 1, "T5 the logout flush writes the latest progress");
		check(w.slotHeld && w.archiveRows == 0, "T5 still in its slot, no player_deleted row");
	}

	// T6 the delete itself: in-flight results become stale, tombstones only after the commit and the archive
	void TestSuccessfulDeleteStaleResults()
	{
		World w;
		const QuestSetup q = AddQuestWrites(w);
		CacheObj& item = w.itemCache.at(1002);
		item.st.MarkDirty();
		const cache_flush::Token older = item.st.Issue();	// an item REPLACE in flight
		ModelOps ops(w, Script{});
		check(pd::Run(ops) == pd::OUTCOME_DELETED, "T6 normal delete");
		check(IndexOf(ops.calls, "DropCaches") > IndexOf(ops.calls, "Archive"), "T6 tombstones issued after the commit and the archive");
		check(!w.quests.OnResult(q.inflightKey, q.inflight, true), "T6 the in-flight quest result is stale (dropped)");
		check(w.quests.DueRetries(5000, 420).empty(), "T6 no quest write of the deleted character is retried");
		item.st.OnResult(older, true);
		check(!item.st.IsDurable(), "T6 the older REPLACE result does not make the tombstone durable");
		w.Drain();
		check(item.st.IsDurable() && w.itemRows.empty(), "T6 the tombstone DELETE applies after it (FIFO): items gone");
	}

	// T7 repeated failed attempts (slot and archive failures), then a normal delete: no residue blocks it
	void TestRepeatedFailures()
	{
		World w;
		AddQuestWrites(w);
		for (int i = 0; i < 3; ++i)
		{
			Script s; s.slot = R::PERMANENT;
			ModelOps ops(w, s);
			pd::Run(ops);
		}
		check(w.archiveRows == 0, "T7 three failed slot UPDATEs leave no player_deleted row");
		Script s; s.archive = R::AMBIGUOUS_RAN;		// archive ran but is not proven: slot put back, a row is left
		ModelOps amb(w, s);
		check(pd::Run(amb) == pd::OUTCOME_FAILED && w.archiveRows == 1 && w.slotHeld, "T7 unproven archive that ran: FAILED, one row left");
		ModelOps ops(w, Script{});
		check(pd::Run(ops) == pd::OUTCOME_DELETED && w.archiveRows == 1, "T7 the next normal delete replaces that row (2 rows) and succeeds");
	}

	// T8 every combination of statement results keeps the invariants
	void TestExhaustive()
	{
		int n = 0, bad = 0;
		std::string first;
		for (R a : kAll) for (R b : kAll) for (R c : kAll) for (R d : kAll) for (R e : kAll)
		{
			Script s{ a, b, c, d, e };
			RunResult res = RunOnce(s);
			std::string inv = CheckInvariants(res, s);
			if (inv.empty())
				inv = CheckNextDelete(res);
			++n;
			if (!inv.empty() && bad++ == 0)
				first = Desc(s) + ": " + inv;
		}
		check(bad == 0, "T8 " + std::to_string(n) + " combinations keep I1-I7" + (bad ? " (first: " + first + ")" : ""));
	}

	// T9 a crash of db after any step (D-8 residual): never "still in the slot but something archived, dropped or
	// deleted"; "out of the slot, rows kept, no archive" is reachable: the delete is not atomic
	void TestCrashPrefixes()
	{
		bool forbidden = false, nonAtomicReached = false;
		for (int k = 1; k <= 10; ++k)
		{
			World w;
			AddQuestWrites(w);
			ModelOps ops(w, Script{});
			ops.crashAfter = k;
			try { pd::Run(ops); } catch (const Crash&) {}
			w.Drain();	// statements already queued may still have been executed by the server
			const bool somethingDeleted = !w.playerRow || w.itemRows != kItems || !w.ownedRows;
			if (w.slotHeld && (somethingDeleted || w.archiveRows > 0))
				forbidden = true;
			if (!w.slotHeld && w.playerRow && w.archiveRows == 0)
				nonAtomicReached = true;
		}
		check(!forbidden, "T9 no crash point leaves the character in its slot with something archived or deleted");
		check(nonAtomicReached, "T9 a crash after the commit leaves it out of its slot, rows kept, no archive (D-8, documented)");
	}

	// T10 the checks find the RB-25 BEFORE loss in the old flow (the test can fail)
	void TestLegacyFails()
	{
		Script s; s.slot = R::PERMANENT;
		RunResult r = RunOnce(s, true);
		check(r.outcome == pd::OUTCOME_FAILED, "T10 old flow: 1644 on the slot -> FAILED");
		check(!CheckInvariants(r, s).empty(), "T10 old flow breaks the invariants (" + CheckInvariants(r, s) + ")");
		World& w = *r.world;
		w.Drain();
		check(w.itemRows == std::set<uint32_t>{ 1003 } && w.archiveRows == 1 && !w.playerCache,
			"T10 old flow: cached items deleted, archive row left, dirty cache dropped (RB-25 BEFORE)");
		ModelOps again(w, Script{}, true);
		check(LegacyRun(again) == pd::OUTCOME_FAILED, "T10 old flow: the next normal delete fails on the duplicate archive row");
	}
}

int main()
{
	TestSlotResults();
	TestSuccessOrder();
	TestArchiveFailure();
	TestWindow2Visibility();
	TestFailedDeleteKeepsCacheState();
	TestSuccessfulDeleteStaleResults();
	TestRepeatedFailures();
	TestExhaustive();
	TestCrashPrefixes();
	TestLegacyFails();

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
