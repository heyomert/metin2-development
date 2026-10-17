#pragma once

// Character delete (A-17 d21, RB-25). The order of the steps db runs once the delete request passed its checks, with
// the decisions that gate them. No db or libsql types here, so tools/player-delete/test-player-delete-flow.cpp runs
// exactly this code against a model.
//
// The commit point is removing the character from its account slot (UPDATE player_index SET pidN=0 WHERE id=<account>
// AND pidN=<pid>). Only a statement that certainly removed that one slot lets anything irreversible happen. Before,
// db archived the character, dropped its player cache without writing it, deleted its cached items and dropped its
// pending quest writes first: when the slot UPDATE then failed, the client was told the delete failed and the
// character came back without its items and progress, and the archive row (player_deleted.id = pid) refused every later
// delete of it with a duplicate key (RB-25 BEFORE).
//
// After the commit the character is archived (REPLACE INTO player_deleted SELECT * FROM player) before any row or cache
// is dropped. If the archive is not proven, the slot is put back and the delete fails as before (a persistent archive
// failure, e.g. player and player_deleted columns that differ, keeps failing closed instead of emptying slots).
// REPLACE: an archive statement that ran although it reported a failure leaves a row a later delete overwrites, never a
// duplicate key.
//
// Residuals, kept on purpose (docs/worklog/2026-10-17-player-delete-commit-point.md):
// - Archive not proven and the slot not put back either: the character is out of its slot (the client is told it is
//   deleted), but its rows and caches are kept, never dropped without the archive copy. Nothing is lost (the caches
//   still write the latest state into the kept rows), but the cleanup is not complete: the player row keeps its name
//   taken and its items, quests, affects, guild membership and messenger rows stay until removed by hand.
// - The steps are separate statements on non-transactional tables (player, player_index, player_deleted are Aria,
//   item is InnoDB). A crash of db after the slot UPDATE leaves the character out of its slot with its rows (and no
//   archive row if the crash came before it). Deleting a character is not atomic; that is D-8.
// - The deletes of quest, affect, guild membership, price list and messenger rows are async and their results are not
//   read (A-47).

#include <cstdint>

namespace player_delete
{
	// One statement as seen by the flow: bApplied = ESQLResult::APPLIED; uiAffectedRows = changed rows
	struct SStep
	{
		bool		bApplied = false;
		uint32_t	uiAffectedRows = 0;
	};

	// The slot UPDATEs name one row (account id is the primary key of player_index). 0 rows = not this account's slot
	// (or not empty, when putting it back); AMBIGUOUS may have been applied but is not proven.
	inline bool ExactlyOneRow(const SStep& s)
	{
		return s.bApplied && s.uiAffectedRows == 1;
	}

	// REPLACE INTO player_deleted SELECT * FROM player WHERE id: 1 row inserted, or 2 when it replaced a row of the same
	// pid left by an earlier attempt. 0 = no player row.
	inline bool Archived(const SStep& s)
	{
		return s.bApplied && (s.uiAffectedRows == 1 || s.uiAffectedRows == 2);
	}

	enum EOutcome : int
	{
		OUTCOME_FAILED,			// DG::PLAYER_DELETE_FAILED; still in its slot, nothing dropped or deleted
		OUTCOME_DELETED,		// DG::PLAYER_DELETE_SUCCESS; archived, caches dropped, rows deleted (results reported)
		OUTCOME_DELETED_KEPT,	// DG::PLAYER_DELETE_SUCCESS; out of the slot but not archived: rows and caches kept
	};

	enum EReport : int
	{
		REPORT_SLOT_NOT_REMOVED,		// the delete failed, nothing was changed
		REPORT_ARCHIVE_FAILED_RESTORED,	// the delete failed, the slot was put back
		REPORT_ARCHIVE_FAILED_KEPT,		// out of the slot, rows and caches kept (see above)
		REPORT_PLAYER_ROW_NOT_DELETED,	// the player row is left without a slot (archived)
		REPORT_ITEM_ROWS_NOT_DELETED,	// item rows of uncached items are left (cached ones are retried by their cache)
	};

	// Ops (provided by db, by a model in the test):
	//   SStep RemoveSlot()             UPDATE player_index ... pidN=0 (synchronous)
	//   SStep Archive()                REPLACE INTO player_deleted SELECT * FROM player WHERE id (synchronous)
	//   SStep RestoreSlot()            UPDATE player_index ... pidN=<pid> WHERE pidN=0 (synchronous; only after an archive failure)
	//   void  LogDeleted()             the SUCCESS log line
	//   void  DropCaches()             player cache and item cache set (cached items become DELETE tombstones)
	//   void  DropQuestWrites()        unconfirmed quest flag writes (2b-2)
	//   SStep DeletePlayerRow()        DELETE FROM player (synchronous)
	//   SStep DeleteItemRows()         DELETE FROM item WHERE owner_id (synchronous; 0 rows is fine)
	//   void  QueueOwnedRowDeletes()   async deletes of quest, affect, guild_member, myshop_pricelist, messenger_list
	//   void  ClearSlot()              the account's LoginData slot (PR #31)
	//   void  Report(EReport, SStep)
	//   void  Reply(bool bDeleted)
	template <class TOps>
	EOutcome Run(TOps& ops)
	{
		const SStep slot = ops.RemoveSlot();
		if (!ExactlyOneRow(slot))
		{
			ops.Report(REPORT_SLOT_NOT_REMOVED, slot);
			ops.Reply(false);
			return OUTCOME_FAILED;
		}

		const SStep archive = ops.Archive();
		if (!Archived(archive))
		{
			const SStep restore = ops.RestoreSlot();
			if (ExactlyOneRow(restore))
			{
				ops.Report(REPORT_ARCHIVE_FAILED_RESTORED, archive);
				ops.Reply(false);
				return OUTCOME_FAILED;
			}

			ops.Report(REPORT_ARCHIVE_FAILED_KEPT, restore);
			ops.ClearSlot();
			ops.Reply(true);
			return OUTCOME_DELETED_KEPT;
		}

		ops.LogDeleted();
		ops.DropCaches();
		ops.DropQuestWrites();

		const SStep player = ops.DeletePlayerRow();
		if (!ExactlyOneRow(player))
			ops.Report(REPORT_PLAYER_ROW_NOT_DELETED, player);

		const SStep items = ops.DeleteItemRows();
		if (!items.bApplied)
			ops.Report(REPORT_ITEM_ROWS_NOT_DELETED, items);

		ops.QueueOwnedRowDeletes();
		ops.ClearSlot();
		ops.Reply(true);
		return OUTCOME_DELETED;
	}
}
