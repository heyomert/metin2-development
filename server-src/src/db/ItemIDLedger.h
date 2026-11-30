#pragma once

// Item ID blocks held by game cores (A-51). Pure decisions, no SQL; tested as is by tools/db/test-item-id-ledger.cpp.
//
// A game core makes item IDs locally, from 10M blocks db gives it at BOOT (main + spare). db kept who held which block
// only in memory: a restarted db rebuilt its free list from MAX(id) and took the blocks of the running cores as free, a
// closing peer gave its block back while the game process kept using it, the collision check was dead (inverted result,
// functor taken by value), and a second ITEM_SAVE with an ID already cached moved that item to the new owner silently.
//
// Now every block that ever left db is a row of player.item_id_range and is never given to anyone else:
// - Owner = the core's identity: public IP + client listen port. The game binds that port before it contacts db
//   (game/main.cpp), so at most one live process has an identity; its process is told apart by a random boot nonce.
// - Blocks are bound to the identity, not to the process. A core that boots again (crash or restart) continues its own
//   blocks; the next ID starts above every ID of the block that is in MySQL or in db's item cache (the probe). IDs a dead
//   process made but never saved exist nowhere, so starting above the saved ones never collides.
// - A block leaves db only after its row is written (Plan → write → Apply); a write that fails gives nothing.
// - A closing peer releases nothing. A full block becomes USED and is never given again.
// - SETUP (also after a db restart, when the core does not BOOT again) carries the process's nonce and ranges: they are
//   checked against the rows; ranges db does not know are adopted only when no other identity holds them.
// - The first save of an item made with a new ID is ITEM_CREATE: accepted only when the ID lies in a block of the sender
//   and db does not already hold an item with that ID; a transfer (trade, warp) stays ITEM_SAVE.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace item_id_ledger
{
	constexpr uint32_t BLOCK_SIZE = 10000000;		// as before (db/ItemIDRangeManager.h cs_dwMinimumRange)
	constexpr uint32_t FIRST_BLOCK = 1;				// block k = [k * BLOCK_SIZE + 1, (k + 1) * BLOCK_SIZE]
	constexpr uint32_t LAST_BLOCK = 427;			// (k + 1) * BLOCK_SIZE < 4290000000, as the old Build() loop
	constexpr uint32_t MINIMUM_REMAIN = 10000;		// a block with fewer free IDs is not handed out

	enum ERole : uint8_t
	{
		ROLE_MAIN = 1,
		ROLE_SPARE = 2,
		ROLE_USED = 3,	// full or retired: never handed out again
	};

	struct Owner
	{
		std::string strIP;
		uint16_t wPort = 0;

		bool operator==(const Owner& o) const { return wPort == o.wPort && strIP == o.strIP; }
		bool operator!=(const Owner& o) const { return !(*this == o); }
		bool IsSet() const { return wPort != 0 && !strIP.empty(); }
	};

	struct Block
	{
		uint32_t dwMin = 0;
		uint32_t dwMax = 0;
		Owner owner;
		ERole eRole = ROLE_USED;
		uint64_t ullNonce = 0;
	};

	struct Range
	{
		uint32_t dwMin = 0;
		uint32_t dwMax = 0;
		uint32_t dwUsable = 0;	// next ID to give

		bool IsSet() const { return dwMin != 0 && dwMax != 0; }
	};

	inline uint32_t BlockMin(uint32_t k) { return k * BLOCK_SIZE + 1; }
	inline uint32_t BlockMax(uint32_t k) { return (k + 1) * BLOCK_SIZE; }

	// A range that is exactly one block of the geometry
	inline bool IsBlock(uint32_t dwMin, uint32_t dwMax)
	{
		if (dwMin == 0 || (dwMin - 1) % BLOCK_SIZE != 0)
			return false;
		const uint32_t k = (dwMin - 1) / BLOCK_SIZE;
		return k >= FIRST_BLOCK && k <= LAST_BLOCK && dwMax == BlockMax(k);
	}

	// Another connection already holds the identity a BOOT/SETUP names. The game binds its listen port before it contacts
	// db, so on one host a second live process of an identity cannot exist; two live connections with one identity are a
	// misconfiguration (same PUBLIC_IP on two hosts) or a stale connection db has not seen closing yet.
	constexpr int64_t IDENTITY_SILENCE_SECONDS = 15;	// a running core sends PLAYER_COUNT every second

	enum EClash : uint8_t
	{
		CLASH_NONE,			// nobody else holds it
		CLASH_FENCE_OTHER,	// the other connection is stale (same process reconnected, or silent): it may write nothing more
		CLASH_REFUSE,		// another live process holds it: this connection is refused
	};

	inline EClash IdentityClash(bool bOther, uint64_t ullOtherNonce, int64_t llOtherLastRecv, uint64_t ullNonce, int64_t llNow)
	{
		if (!bOther)
			return CLASH_NONE;
		if (ullOtherNonce == ullNonce)
			return CLASH_FENCE_OTHER;
		if (llNow - llOtherLastRecv >= IDENTITY_SILENCE_SECONDS)
			return CLASH_FENCE_OTHER;
		return CLASH_REFUSE;
	}

	// What db found in a block: the highest ID in MySQL and in its item cache
	enum EProbe : uint8_t
	{
		PROBE_USABLE,	// dwUsable = highest ID + 1 (or the block's first ID), at least MINIMUM_REMAIN left
		PROBE_FULL,		// fewer than MINIMUM_REMAIN left
		PROBE_ERROR,	// could not be read: nothing may be decided from it
	};

	struct Probe
	{
		EProbe eProbe = PROBE_ERROR;
		uint32_t dwUsable = 0;
	};

	// Turns the highest ID found (0 = none) into a probe result
	inline Probe ProbeFromMax(uint32_t dwMin, uint32_t dwMax, uint32_t dwHighest)
	{
		Probe p;
		const uint32_t dwUsable = (dwHighest < dwMin) ? dwMin : dwHighest + 1;
		if (dwHighest > dwMax || dwUsable > dwMax || dwMax - dwUsable < MINIMUM_REMAIN)
		{
			p.eProbe = PROBE_FULL;
			return p;
		}
		p.eProbe = PROBE_USABLE;
		p.dwUsable = dwUsable;
		return p;
	}

	enum EResult : uint8_t
	{
		RESULT_OK,
		RESULT_PROBE_ERROR,		// a block could not be read: refused, nothing changes
		RESULT_NO_FREE_BLOCK,	// no free block left: refused
		RESULT_CONFLICT,		// the process claims a block another identity holds, or a range that is not a block
		RESULT_NOT_BOUND,		// a spare request from a connection without an identity
	};

	inline const char* ResultName(EResult e)
	{
		switch (e)
		{
			case RESULT_OK: return "ok";
			case RESULT_PROBE_ERROR: return "probe error";
			case RESULT_NO_FREE_BLOCK: return "no free block";
			case RESULT_CONFLICT: return "conflict";
			case RESULT_NOT_BOUND: return "not bound";
		}
		return "?";
	}

	// The rows to write and what the process gets once they are written
	struct Plan
	{
		EResult eResult = RESULT_OK;
		std::vector<Block> vecWrite;	// full new state of each changed row
		Range main;
		Range spare;
		bool bSendSpare = false;		// SETUP: the process has no spare (its request was lost): send this one
		std::string strDetail;			// for the log
	};

	class Ledger
	{
	public:
		void Clear() { m_blocks.clear(); }

		// Rows read at db start
		void Load(const std::vector<Block>& vec)
		{
			m_blocks.clear();
			for (const Block& b : vec)
				m_blocks[b.dwMin] = b;
		}

		// Once the plan's rows are written
		void Apply(const Plan& plan)
		{
			for (const Block& b : plan.vecWrite)
				m_blocks[b.dwMin] = b;
		}

		const Block* Find(uint32_t dwMin) const
		{
			auto it = m_blocks.find(dwMin);
			return it == m_blocks.end() ? nullptr : &it->second;
		}

		// The block an ID lies in, if any block holds it
		const Block* BlockOf(uint32_t dwID) const
		{
			auto it = m_blocks.upper_bound(dwID);
			if (it == m_blocks.begin())
				return nullptr;
			--it;
			return (dwID >= it->second.dwMin && dwID <= it->second.dwMax) ? &it->second : nullptr;
		}

		std::vector<Block> BlocksOf(const Owner& o) const
		{
			std::vector<Block> v;
			for (const auto& kv : m_blocks)
				if (kv.second.owner == o)
					v.push_back(kv.second);
			return v;
		}

		size_t Size() const { return m_blocks.size(); }

		// BOOT of a process (a new one, or the same nonce again when its answer was lost): its identity's main and spare
		// continue above what is saved; missing or full ones are replaced by free blocks. probe(min, max) -> Probe;
		// excluded(min, max) -> true for blocks db keeps for itself (its own ITEM_ID_RANGE).
		template <typename ProbeFn, typename ExcludedFn>
		Plan PlanBoot(const Owner& owner, uint64_t ullNonce, ProbeFn probe, ExcludedFn excluded) const
		{
			Plan plan;
			std::vector<Block> mine = BlocksOf(owner);
			Block* pMain = nullptr;
			Block* pSpare = nullptr;
			Normalize(mine, pMain, pSpare, plan);

			for (Block& b : mine)
				b.ullNonce = ullNonce;

			// Main first: a full main is retired and the spare takes its place
			if (pMain)
			{
				const Probe p = probe(pMain->dwMin, pMain->dwMax);
				if (p.eProbe == PROBE_ERROR)
					return Refuse(plan, RESULT_PROBE_ERROR, pMain->dwMin);
				if (p.eProbe == PROBE_USABLE)
					plan.main = Range{ pMain->dwMin, pMain->dwMax, p.dwUsable };
				else
				{
					pMain->eRole = ROLE_USED;
					pMain = nullptr;
				}
			}

			if (pSpare)
			{
				const Probe p = probe(pSpare->dwMin, pSpare->dwMax);
				if (p.eProbe == PROBE_ERROR)
					return Refuse(plan, RESULT_PROBE_ERROR, pSpare->dwMin);
				if (p.eProbe == PROBE_FULL)
				{
					pSpare->eRole = ROLE_USED;
					pSpare = nullptr;
				}
				else if (!pMain)
				{
					pSpare->eRole = ROLE_MAIN;
					plan.main = Range{ pSpare->dwMin, pSpare->dwMax, p.dwUsable };
					pMain = pSpare;
					pSpare = nullptr;
				}
				else
					plan.spare = Range{ pSpare->dwMin, pSpare->dwMax, p.dwUsable };
			}

			plan.vecWrite = mine;

			if (!pMain)
			{
				Block b;
				if (!TakeFree(owner, ullNonce, ROLE_MAIN, plan, probe, excluded, b))
					return plan;
				plan.main = Range{ b.dwMin, b.dwMax, plan.main.dwUsable };
			}

			if (!plan.spare.IsSet())
			{
				Block b;
				if (!TakeFree(owner, ullNonce, ROLE_SPARE, plan, probe, excluded, b))
					return plan;
			}

			return plan;
		}

		// SETUP of a process (after its BOOT on this connection, or after a reconnect without BOOT). claimMain/claimSpare
		// are the ranges the process holds (zero before its BOOT was answered).
		template <typename ProbeFn, typename ExcludedFn>
		Plan PlanSetup(const Owner& owner, uint64_t ullNonce, const Range& claimMain, const Range& claimSpare, ProbeFn probe,
				ExcludedFn excluded) const
		{
			Plan plan;

			if ((claimMain.IsSet() && !IsBlock(claimMain.dwMin, claimMain.dwMax)) ||
				(claimSpare.IsSet() && !IsBlock(claimSpare.dwMin, claimSpare.dwMax)) ||
				(claimSpare.IsSet() && !claimMain.IsSet()) ||
				(claimSpare.IsSet() && claimSpare.dwMin == claimMain.dwMin))
			{
				plan.eResult = RESULT_CONFLICT;
				plan.strDetail = "claimed range is not a block";
				return plan;
			}

			for (const Range* r : { &claimMain, &claimSpare })
			{
				if (!r->IsSet())
					continue;
				const Block* b = Find(r->dwMin);
				if (b && b->owner != owner)
				{
					plan.eResult = RESULT_CONFLICT;
					plan.strDetail = "claimed block " + std::to_string(r->dwMin) + " is held by " + b->owner.strIP + ":" +
						std::to_string(b->owner.wPort);
					return plan;
				}
			}

			std::vector<Block> mine = BlocksOf(owner);
			Block* pMain = nullptr;
			Block* pSpare = nullptr;
			Normalize(mine, pMain, pSpare, plan);

			const bool bSameProcess = !mine.empty() && pMain && pMain->ullNonce == ullNonce;

			if (!claimMain.IsSet())
			{
				// Before the BOOT answer: the rows written by this connection's BOOT are the truth
				if (!bSameProcess)
				{
					plan.eResult = RESULT_CONFLICT;
					plan.strDetail = "no range claimed and no BOOT of this process";
					return plan;
				}
				plan.main = Range{ pMain->dwMin, pMain->dwMax, pMain->dwMin };
				if (pSpare)
					plan.spare = Range{ pSpare->dwMin, pSpare->dwMax, pSpare->dwMin };
				return plan;
			}

			// The process's claim is the truth for what it uses; rows follow it (a block of this identity it still uses is active
			// again even if a row retired it: nobody else can hold it, refusing would only cut the core off). A row spare it does not claim is kept to be
			// sent when it claims no spare (its spare request reached db, the answer was lost); any other active row it
			// does not claim is retired (e.g. the main it left while its spare request was lost)
			uint32_t dwKeptSpare = 0;
			for (Block& b : mine)
			{
				b.ullNonce = ullNonce;
				if (b.eRole == ROLE_USED)
					continue;
				if (b.dwMin == claimMain.dwMin || (claimSpare.IsSet() && b.dwMin == claimSpare.dwMin))
					continue;
				if (!claimSpare.IsSet() && b.eRole == ROLE_SPARE && !dwKeptSpare)
				{
					dwKeptSpare = b.dwMin;
					continue;
				}
				b.eRole = ROLE_USED;
			}

			SetRole(mine, owner, ullNonce, claimMain, ROLE_MAIN);
			plan.main = claimMain;

			if (claimSpare.IsSet())
			{
				SetRole(mine, owner, ullNonce, claimSpare, ROLE_SPARE);
				plan.spare = claimSpare;
				plan.vecWrite = Changed(mine);
				return plan;
			}

			// No spare in the process: the kept row spare if it is still usable, else a new one; sent either way
			if (dwKeptSpare)
			{
				Block* pKept = nullptr;
				for (Block& b : mine)
					if (b.dwMin == dwKeptSpare)
						pKept = &b;
				const Probe p = probe(pKept->dwMin, pKept->dwMax);
				if (p.eProbe == PROBE_ERROR)
					return Refuse(plan, RESULT_PROBE_ERROR, pKept->dwMin);
				if (p.eProbe == PROBE_USABLE)
				{
					plan.spare = Range{ pKept->dwMin, pKept->dwMax, p.dwUsable };
					plan.bSendSpare = true;
					plan.vecWrite = Changed(mine);
					return plan;
				}
				pKept->eRole = ROLE_USED;
			}

			plan.vecWrite = Changed(mine);
			Block nb;
			if (!TakeFree(owner, ullNonce, ROLE_SPARE, plan, probe, excluded, nb))
				return plan;
			plan.bSendSpare = true;
			return plan;
		}

		// The process went from its main to its spare and asks for a new spare
		template <typename ProbeFn, typename ExcludedFn>
		Plan PlanSpare(const Owner& owner, uint64_t ullNonce, ProbeFn probe, ExcludedFn excluded) const
		{
			Plan plan;
			if (!owner.IsSet())
			{
				plan.eResult = RESULT_NOT_BOUND;
				return plan;
			}

			std::vector<Block> mine = BlocksOf(owner);
			Block* pMain = nullptr;
			Block* pSpare = nullptr;
			Normalize(mine, pMain, pSpare, plan);

			for (Block& b : mine)
				b.ullNonce = ullNonce;

			if (pSpare)
			{
				if (pMain)
					pMain->eRole = ROLE_USED;
				pSpare->eRole = ROLE_MAIN;
				plan.main = Range{ pSpare->dwMin, pSpare->dwMax, pSpare->dwMin };
			}
			else if (pMain)
				plan.main = Range{ pMain->dwMin, pMain->dwMax, pMain->dwMin };

			plan.vecWrite = mine;
			Block nb;
			TakeFree(owner, ullNonce, ROLE_SPARE, plan, probe, excluded, nb);
			return plan;
		}

		// First save of an item made with a new ID
		enum ECreate : uint8_t
		{
			CREATE_OK,
			CREATE_FOREIGN_BLOCK,	// the ID is not in a block of the sender
			CREATE_DUPLICATE,		// db already holds an item with this ID
		};

		ECreate CheckCreate(const Owner& owner, uint32_t dwID, bool bAlreadyHeld) const
		{
			const Block* b = BlockOf(dwID);
			if (!b || b->owner != owner)
				return CREATE_FOREIGN_BLOCK;
			if (bAlreadyHeld)
				return CREATE_DUPLICATE;
			return CREATE_OK;
		}

	private:
		std::map<uint32_t, Block> m_blocks;

		// Only rows whose state differs from the ledger (a SETUP that confirms the rows writes nothing)
		std::vector<Block> Changed(const std::vector<Block>& rows) const
		{
			std::vector<Block> v;
			for (const Block& b : rows)
			{
				const Block* cur = Find(b.dwMin);
				if (!cur || cur->dwMax != b.dwMax || cur->owner != b.owner || cur->eRole != b.eRole || cur->ullNonce != b.ullNonce)
					v.push_back(b);
			}
			return v;
		}

		// One main and one spare per identity; any other active row is retired (rows edited by hand, a bug)
		static void Normalize(std::vector<Block>& mine, Block*& pMain, Block*& pSpare, Plan& plan)
		{
			pMain = nullptr;
			pSpare = nullptr;
			for (Block& b : mine)
			{
				if (b.eRole == ROLE_MAIN && !pMain)
					pMain = &b;
				else if (b.eRole == ROLE_SPARE && !pSpare)
					pSpare = &b;
				else if (b.eRole != ROLE_USED)
				{
					plan.strDetail += "extra active block " + std::to_string(b.dwMin) + " retired; ";
					b.eRole = ROLE_USED;
				}
			}
		}

		static void SetRole(std::vector<Block>& mine, const Owner& owner, uint64_t ullNonce, const Range& r, ERole eRole)
		{
			for (Block& b : mine)
				if (b.dwMin == r.dwMin)
				{
					b.eRole = eRole;
					return;
				}
			Block nb;	// adopted: db did not know it, nobody else holds it
			nb.dwMin = r.dwMin;
			nb.dwMax = r.dwMax;
			nb.owner = owner;
			nb.eRole = eRole;
			nb.ullNonce = ullNonce;
			mine.push_back(nb);
		}

		static Plan& Refuse(Plan& plan, EResult e, uint32_t dwBlock)
		{
			plan.eResult = e;
			plan.vecWrite.clear();
			plan.main = Range();
			plan.spare = Range();
			plan.bSendSpare = false;
			plan.strDetail += "block " + std::to_string(dwBlock) + " not readable; ";
			return plan;
		}

		// The lowest free block (in no row, not excluded, not already in this plan) whose probe allows it
		template <typename ProbeFn, typename ExcludedFn>
		bool TakeFree(const Owner& owner, uint64_t ullNonce, ERole eRole, Plan& plan, ProbeFn probe, ExcludedFn excluded,
				Block& out) const
		{
			for (uint32_t k = FIRST_BLOCK; k <= LAST_BLOCK; ++k)
			{
				const uint32_t dwMin = BlockMin(k);
				const uint32_t dwMax = BlockMax(k);
				if (m_blocks.count(dwMin) || excluded(dwMin, dwMax))
					continue;
				bool bInPlan = false;
				for (const Block& w : plan.vecWrite)
					bInPlan = bInPlan || w.dwMin == dwMin;
				if (bInPlan)
					continue;

				const Probe p = probe(dwMin, dwMax);
				if (p.eProbe == PROBE_ERROR)
				{
					Refuse(plan, RESULT_PROBE_ERROR, dwMin);
					return false;
				}
				if (p.eProbe == PROBE_FULL)
					continue;

				out.dwMin = dwMin;
				out.dwMax = dwMax;
				out.owner = owner;
				out.eRole = eRole;
				out.ullNonce = ullNonce;
				plan.vecWrite.push_back(out);
				const Range r{ dwMin, dwMax, p.dwUsable };
				if (eRole == ROLE_MAIN)
					plan.main = r;
				else
					plan.spare = r;
				return true;
			}

			plan.eResult = RESULT_NO_FREE_BLOCK;
			plan.vecWrite.clear();
			plan.main = Range();
			plan.spare = Range();
			plan.bSendSpare = false;
			return false;
		}
	};
}
