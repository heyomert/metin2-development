// vim:ts=4 sw=4
#ifndef __INC_METIN_II_ITEM_ID_RANGE_MANAGER_H__
#define __INC_METIN_II_ITEM_ID_RANGE_MANAGER_H__

#include "ItemIDLedger.h"

class CPeer;

// Item ID blocks of the game cores, kept in player.item_id_range (A-51; decisions in ItemIDLedger.h). A block is written
// before it is given and is never given to another identity; nothing is returned when a connection closes.
class CItemIDRangeManager : public singleton<CItemIDRangeManager>
{
	private :
		const static DWORD cs_dwMinimumRemainCount = 10000UL;

		item_id_ledger::Ledger m_ledger;

	public :
		CItemIDRangeManager();

		// The rows, before the main loop; false: db must not start (not readable, or an invalid row)
		bool Load();

		// The identity of a game core from its packet: public IP (at most 15 characters of [0-9A-Za-z.:-]) and listen port
		static bool MakeOwner(const char * c_pszIP16, WORD wPort, item_id_ledger::Owner & out);

		// BOOT: the core's main and spare, written before they are returned; false: refused, nothing given
		bool Boot(const item_id_ledger::Owner & owner, uint64_t ullNonce, TItemIDRangeTable & main, TItemIDRangeTable & spare);
		// SETUP: checks the process's ranges against the rows, binds them to the peer and sends a missing spare; false: refused
		bool Setup(CPeer * peer, const item_id_ledger::Owner & owner, uint64_t ullNonce, const TItemIDRangeTable & claimMain,
				const TItemIDRangeTable & claimSpare);
		// REQ_SPARE_ITEM_ID_RANGE: answers a new spare (a zero range when refused, as before)
		void SendSpare(CPeer * peer);

		item_id_ledger::Ledger::ECreate CheckCreate(const item_id_ledger::Owner & owner, DWORD dwID, bool bHeld) const
		{
			return m_ledger.CheckCreate(owner, dwID, bHeld);
		}

		// db's own range (conf ITEM_ID_RANGE, item_award): unchanged
		bool BuildRange(DWORD dwMin, DWORD dwMax, TItemIDRangeTable & range);

	private:
		item_id_ledger::Probe ProbeBlock(DWORD dwMin, DWORD dwMax);
		bool IsExcluded(DWORD dwMin, DWORD dwMax) const;
		bool Write(const item_id_ledger::Plan & plan, const char * c_pszWhat, const item_id_ledger::Owner & owner);
};

#endif
