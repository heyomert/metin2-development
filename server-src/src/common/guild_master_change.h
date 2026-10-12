#pragma once

// d27 guild master change (docs/worklog/2026-10-12-guild-master-change.md). Pure decisions shared by db and game and
// tested as is by tools/guild/test-guild-master-change.cpp:
// - db changes the master only from the master the request was made by (compare-and-set) and moves the two grades only
//   when that statement changed the row; every outcome still sends the ACK, which only means "refresh from the DB";
// - game refreshes the master and the two members' grades from one SELECT and applies what the DB holds, never the
//   grades the request wanted. It does not reload the guild (Load zeroed the data until the reload answered).
//
// Not solved here (deferred, docs/roadmap.md A-17 d27): the ring is consumed whatever the DB result is, the quest flags
// are written before the result, the three statements are not one transaction (d27-b), and after an AMBIGUOUS
// compare-and-set the refresh may read the old committed master while the statement is still running (R5).

#include <cstdint>

namespace guild_master_change
{
	constexpr uint8_t LEADER_GRADE = 1;		// game GUILD_LEADER_GRADE; db writes it for the new master
	constexpr uint8_t DEMOTED_GRADE = 15;	// db writes it for the old master

	// db, after UPDATE guild SET master=to WHERE id=g AND master=from. guild.id is the primary key and from != to, so
	// a matched row is always a changed row: affected rows (changed rows, no CLIENT_FOUND_ROWS) is exact here. 0 rows =
	// master is no longer from (stale or repeated request); not APPLIED = not changed or unknown (AMBIGUOUS). In every
	// case but this one the grades are left alone: moving them without the master change would be a new partial state.
	inline bool MasterChanged(bool bApplied, uint32_t uiAffectedRows)
	{
		return bApplied && uiAffectedRows == 1;
	}

	// game: the refresh SELECT
	//   SELECT g.master, m.pid, m.grade FROM guild g
	//   LEFT JOIN guild_member m ON m.guild_id = g.id AND m.pid IN (from, to) WHERE g.id = <guild>
	// The pid filter is in ON, so the guild row comes back with NULL member columns when neither member has a row.
	// guild.id is the primary key and guild_member.pid is unique: 0 rows = no guild, otherwise 1 or 2 rows.
	struct SRefresh
	{
		bool		bGuild = false;
		uint32_t	dwMaster = 0;
		bool		bFrom = false;
		uint8_t		bFromGrade = 0;
		bool		bTo = false;
		uint8_t		bToGrade = 0;
	};

	// One row; dwPID 0 = the member columns were NULL
	inline void AddRow(SRefresh& r, uint32_t dwFrom, uint32_t dwTo, uint32_t dwMaster, uint32_t dwPID, uint8_t bGrade)
	{
		r.bGuild = true;
		r.dwMaster = dwMaster;

		if (dwPID == 0)
			return;

		if (dwPID == dwFrom)
		{
			r.bFrom = true;
			r.bFromGrade = bGrade;
		}
		else if (dwPID == dwTo)
		{
			r.bTo = true;
			r.bToGrade = bGrade;
		}
	}

	// The ACK names both members; a db without this change sends 0 and only the master is refreshed
	inline bool KnowsMembers(uint32_t dwFrom, uint32_t dwTo)
	{
		return dwFrom != 0 && dwTo != 0;
	}

	enum EAnomaly : uint32_t
	{
		ANOMALY_NONE				= 0,
		ANOMALY_MASTER_NOT_MEMBER	= 1u << 0,	// the master is from or to but has no member row in this guild
		ANOMALY_MASTER_NOT_LEADER	= 1u << 1,	// the master's member row is not the leader grade
		ANOMALY_OTHER_LEADER		= 1u << 2,	// from or to holds the leader grade without being the master
	};

	// What the refreshed DB state says about the two members. Detection only: nothing is repaired from it. A master
	// that is neither from nor to (another change came later) is not an anomaly; it is reported by OtherMaster.
	inline uint32_t Anomalies(const SRefresh& r, uint32_t dwFrom, uint32_t dwTo)
	{
		if (!r.bGuild || !KnowsMembers(dwFrom, dwTo))
			return ANOMALY_NONE;

		uint32_t a = ANOMALY_NONE;

		auto check = [&](uint32_t pid, bool bFound, uint8_t bGrade)
		{
			if (!bFound)
			{
				if (pid == r.dwMaster)
					a |= ANOMALY_MASTER_NOT_MEMBER;
				return;
			}

			if (pid == r.dwMaster)
			{
				if (bGrade != LEADER_GRADE)
					a |= ANOMALY_MASTER_NOT_LEADER;
			}
			else if (bGrade == LEADER_GRADE)
				a |= ANOMALY_OTHER_LEADER;
		};

		check(dwFrom, r.bFrom, r.bFromGrade);
		check(dwTo, r.bTo, r.bToGrade);
		return a;
	}

	inline bool OtherMaster(const SRefresh& r, uint32_t dwFrom, uint32_t dwTo)
	{
		return r.bGuild && KnowsMembers(dwFrom, dwTo) && r.dwMaster != dwFrom && r.dwMaster != dwTo;
	}

	// The grade a member gets in game memory after the refresh: the DB grade when both memory and the DB have the
	// member; otherwise memory is left as it is (membership belongs to the add/remove flows, a missing member is never
	// synthesized). Returns false = leave the member as it is.
	inline bool RefreshedGrade(bool bInMemory, bool bInDB, uint8_t bDBGrade, uint8_t& bOut)
	{
		if (!bInMemory || !bInDB)
			return false;

		bOut = bDBGrade;
		return true;
	}
}
