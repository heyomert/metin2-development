#include "stdafx.h"
#include "ItemIDRangeManager.h"
#include "Main.h"
#include "DBManager.h"
#include "ClientManager.h"
#include "Peer.h"
#include "StartupSelect.h"
#include "libsql/SQLRead.h"

#include <algorithm>
#include <cstring>

CItemIDRangeManager::CItemIDRangeManager()
{
}

bool CItemIDRangeManager::MakeOwner(const char * c_pszIP16, WORD wPort, item_id_ledger::Owner & out)
{
	const size_t len = strnlen(c_pszIP16, 16);
	if (len == 0 || len > 15 || wPort == 0)
		return false;

	for (size_t i = 0; i < len; ++i)
	{
		const char c = c_pszIP16[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == ':' || c == '-'))
			return false;
	}

	out.strIP.assign(c_pszIP16, len);
	out.wPort = wPort;
	return true;
}

bool CItemIDRangeManager::Load()
{
	char szQuery[256];
	snprintf(szQuery, sizeof(szQuery), "SELECT range_min, range_max, owner_ip, owner_port, role, owner_nonce FROM item_id_range%s",
			GetTablePostfix());

	std::vector<item_id_ledger::Block> vecRows;
	unsigned uiBad = 0;

	if (!startup_select::StartupSelect(szQuery, "ITEM_ID_LEDGER", "item_id_range table", [&vecRows, &uiBad](SQLResult * pRes)
	{
		MYSQL_ROW row;
		while ((row = mysql_fetch_row(pRes->pSQLResult)))
		{
			item_id_ledger::Block b;
			str_to_number(b.dwMin, row[0]);
			str_to_number(b.dwMax, row[1]);
			const unsigned long long ullPort = row[3] ? strtoull(row[3], nullptr, 10) : 0;
			const unsigned uiRole = row[4] ? (unsigned) strtoul(row[4], nullptr, 10) : 0;
			b.ullNonce = row[5] ? strtoull(row[5], nullptr, 10) : 0;

			if (!item_id_ledger::IsBlock(b.dwMin, b.dwMax) || !row[2] || ullPort > 65535 || !MakeOwner(row[2], (WORD) ullPort, b.owner) ||
				uiRole < item_id_ledger::ROLE_MAIN || uiRole > item_id_ledger::ROLE_USED)
			{
				sys_err("ITEM_ID_LEDGER: invalid row range_min %s range_max %s owner %s:%s role %s", row[0] ? row[0] : "NULL",
						row[1] ? row[1] : "NULL", row[2] ? row[2] : "NULL", row[3] ? row[3] : "NULL", row[4] ? row[4] : "NULL");
				++uiBad;
				continue;
			}

			b.eRole = (item_id_ledger::ERole) uiRole;
			vecRows.push_back(b);
		}
	}))
		return false;

	if (uiBad)
	{
		// A row db cannot read could be a block a running core uses: never taken as free
		sys_err("ITEM_ID_LEDGER: %u invalid row(s) in item_id_range; db does not start (fix the rows by hand)", uiBad);
		return false;
	}

	m_ledger.Load(vecRows);
	sys_log(0, "ITEM_ID_LEDGER: %zu block(s) held by game cores", vecRows.size());

	for (const item_id_ledger::Block & b : vecRows)
		sys_log(0, "ITEM_ID_LEDGER: block %u ~ %u owner %s:%u role %u nonce %llu", b.dwMin, b.dwMax, b.owner.strIP.c_str(),
				(unsigned) b.owner.wPort, (unsigned) b.eRole, (unsigned long long) b.ullNonce);

	return true;
}

// Highest ID of the block in MySQL and in the item cache (not yet flushed); a failed read is an error, never "empty"
item_id_ledger::Probe CItemIDRangeManager::ProbeBlock(DWORD dwMin, DWORD dwMax)
{
	char szQuery[256];
	snprintf(szQuery, sizeof(szQuery), "SELECT MAX(id) FROM item%s WHERE id >= %u AND id <= %u", GetTablePostfix(), dwMin, dwMax);

	auto pMsg = CDBManager::instance().DirectQuery(szQuery);
	long long llHighest = 0;

	if (!SQLReadFirstInt(pMsg.get(), llHighest) || llHighest < 0)
	{
		sys_err("ITEM_ID_LEDGER: block %u ~ %u not readable (result %s errno %u)", dwMin, dwMax,
				pMsg ? SQLResultName(pMsg->eResult) : "-", pMsg ? pMsg->uiSQLErrno : 0);
		return item_id_ledger::Probe();
	}

	const DWORD dwCached = CClientManager::instance().GetHighestCachedItemID(dwMin, dwMax);
	const DWORD dwHighest = std::max<DWORD>((DWORD) llHighest, dwCached);
	return item_id_ledger::ProbeFromMax(dwMin, dwMax, dwHighest);
}

// db's own ITEM_ID_RANGE (item_award) is never a game core's block; a block that touches it is skipped
bool CItemIDRangeManager::IsExcluded(DWORD dwMin, DWORD dwMax) const
{
	const TItemIDRangeTable own = CClientManager::instance().GetItemRange();
	return own.dwMin != 0 && dwMin <= own.dwMax && dwMax >= own.dwMin;
}

// The plan's rows in one statement; given out only when it is applied. An ambiguous outcome is a failure too: the same
// core's retry plans the same blocks again, and a block the ledger does not hold yet is never handed out by this attempt.
bool CItemIDRangeManager::Write(const item_id_ledger::Plan & plan, const char * c_pszWhat, const item_id_ledger::Owner & owner)
{
	if (plan.vecWrite.empty())
		return true;

	std::string strQuery = "INSERT INTO item_id_range";
	strQuery += GetTablePostfix();
	strQuery += " (range_min, range_max, owner_ip, owner_port, role, owner_nonce, updated_at) VALUES ";

	char szRow[192];
	for (size_t i = 0; i < plan.vecWrite.size(); ++i)
	{
		const item_id_ledger::Block & b = plan.vecWrite[i];
		snprintf(szRow, sizeof(szRow), "%s(%u, %u, '%s', %u, %u, %llu, NOW())", i ? ", " : "", b.dwMin, b.dwMax,
				b.owner.strIP.c_str(), (unsigned) b.owner.wPort, (unsigned) b.eRole, (unsigned long long) b.ullNonce);
		strQuery += szRow;
	}

	strQuery += " ON DUPLICATE KEY UPDATE range_max = VALUES(range_max), owner_ip = VALUES(owner_ip), owner_port = VALUES(owner_port),"
		" role = VALUES(role), owner_nonce = VALUES(owner_nonce), updated_at = VALUES(updated_at)";

	auto pMsg = CDBManager::instance().DirectQuery(strQuery.c_str());

	if (!pMsg || pMsg->uiSQLErrno != 0 || pMsg->eResult != ESQLResult::APPLIED)
	{
		sys_err("ITEM_ID_LEDGER: %s of %s:%u not written (result %s policy %s errno %u); refused, nothing given", c_pszWhat,
				owner.strIP.c_str(), (unsigned) owner.wPort, pMsg ? SQLResultName(pMsg->eResult) : "-",
				pMsg ? SQLPolicyName(pMsg->ePolicy) : "-", pMsg ? pMsg->uiSQLErrno : 0);
		return false;
	}

	for (const item_id_ledger::Block & b : plan.vecWrite)
		sys_log(0, "ITEM_ID_LEDGER: %s %s:%u block %u ~ %u role %u nonce %llu", c_pszWhat, owner.strIP.c_str(),
				(unsigned) owner.wPort, b.dwMin, b.dwMax, (unsigned) b.eRole, (unsigned long long) b.ullNonce);

	// Blocks never move to another identity: an identity that no longer exists (channel removed, port changed) keeps its
	// rows until they are released by hand with the service stopped (docs). Warn while there is room to do that.
	size_t uFree = 0;
	for (uint32_t k = item_id_ledger::FIRST_BLOCK; k <= item_id_ledger::LAST_BLOCK; ++k)
	{
		const uint32_t dwMin = item_id_ledger::BlockMin(k);
		bool bPlanned = false;
		for (const item_id_ledger::Block & b : plan.vecWrite)
			bPlanned = bPlanned || b.dwMin == dwMin;
		if (!bPlanned && !m_ledger.Find(dwMin) && !IsExcluded(dwMin, item_id_ledger::BlockMax(k)))
			++uFree;
	}
	if (uFree < 40)
		sys_err("ITEM_ID_LEDGER: only %zu free block(s) left; release the rows of identities that no longer exist (service stopped)",
				uFree);

	return true;
}

static TItemIDRangeTable ToTable(const item_id_ledger::Range & r)
{
	TItemIDRangeTable t;
	t.dwMin = r.dwMin;
	t.dwMax = r.dwMax;
	t.dwUsableItemIDMin = r.dwUsable;
	return t;
}

static item_id_ledger::Range ToRange(const TItemIDRangeTable & t)
{
	return item_id_ledger::Range{ t.dwMin, t.dwMax, t.dwUsableItemIDMin };
}

bool CItemIDRangeManager::Boot(const item_id_ledger::Owner & owner, uint64_t ullNonce, TItemIDRangeTable & main,
		TItemIDRangeTable & spare)
{
	const item_id_ledger::Plan plan = m_ledger.PlanBoot(owner, ullNonce,
			[this](uint32_t dwMin, uint32_t dwMax) { return ProbeBlock(dwMin, dwMax); },
			[this](uint32_t dwMin, uint32_t dwMax) { return IsExcluded(dwMin, dwMax); });

	if (plan.eResult != item_id_ledger::RESULT_OK)
	{
		sys_err("ITEM_ID_LEDGER: BOOT of %s:%u nonce %llu refused (%s) %s", owner.strIP.c_str(), (unsigned) owner.wPort,
				(unsigned long long) ullNonce, item_id_ledger::ResultName(plan.eResult), plan.strDetail.c_str());
		return false;
	}

	if (!Write(plan, "BOOT", owner))
		return false;

	m_ledger.Apply(plan);
	main = ToTable(plan.main);
	spare = ToTable(plan.spare);

	if (!plan.strDetail.empty())
		sys_err("ITEM_ID_LEDGER: BOOT of %s:%u: %s", owner.strIP.c_str(), (unsigned) owner.wPort, plan.strDetail.c_str());

	sys_log(0, "ITEM_ID_LEDGER: BOOT %s:%u nonce %llu main %u ~ %u start %u spare %u ~ %u start %u", owner.strIP.c_str(),
			(unsigned) owner.wPort, (unsigned long long) ullNonce, main.dwMin, main.dwMax, main.dwUsableItemIDMin, spare.dwMin,
			spare.dwMax, spare.dwUsableItemIDMin);
	return true;
}

bool CItemIDRangeManager::Setup(CPeer * peer, const item_id_ledger::Owner & owner, uint64_t ullNonce,
		const TItemIDRangeTable & claimMain, const TItemIDRangeTable & claimSpare)
{
	const item_id_ledger::Plan plan = m_ledger.PlanSetup(owner, ullNonce, ToRange(claimMain), ToRange(claimSpare),
			[this](uint32_t dwMin, uint32_t dwMax) { return ProbeBlock(dwMin, dwMax); },
			[this](uint32_t dwMin, uint32_t dwMax) { return IsExcluded(dwMin, dwMax); });

	if (plan.eResult != item_id_ledger::RESULT_OK)
	{
		sys_err("ITEM_ID_LEDGER: SETUP of %s:%u nonce %llu (main %u ~ %u, spare %u ~ %u) refused (%s) %s", owner.strIP.c_str(),
				(unsigned) owner.wPort, (unsigned long long) ullNonce, claimMain.dwMin, claimMain.dwMax, claimSpare.dwMin,
				claimSpare.dwMax, item_id_ledger::ResultName(plan.eResult), plan.strDetail.c_str());
		return false;
	}

	if (!Write(plan, "SETUP", owner))
		return false;

	m_ledger.Apply(plan);

	if (!plan.strDetail.empty())
		sys_err("ITEM_ID_LEDGER: SETUP of %s:%u: %s", owner.strIP.c_str(), (unsigned) owner.wPort, plan.strDetail.c_str());

	peer->SetItemIDRange(ToTable(plan.main));
	if (plan.spare.IsSet())
		peer->SetSpareItemIDRange(ToTable(plan.spare));

	if (plan.bSendSpare)
	{
		const TItemIDRangeTable t = ToTable(plan.spare);
		peer->EncodeHeader(DG::ACK_SPARE_ITEM_ID_RANGE, 0, sizeof(TItemIDRangeTable));
		peer->Encode(&t, sizeof(TItemIDRangeTable));
		sys_log(0, "ITEM_ID_LEDGER: SETUP %s:%u had no spare; sent %u ~ %u start %u", owner.strIP.c_str(), (unsigned) owner.wPort,
				t.dwMin, t.dwMax, t.dwUsableItemIDMin);
	}

	return true;
}

void CItemIDRangeManager::SendSpare(CPeer * peer)
{
	const item_id_ledger::Owner & owner = peer->GetItemOwner();
	const item_id_ledger::Plan plan = m_ledger.PlanSpare(owner, peer->GetBootNonce(),
			[this](uint32_t dwMin, uint32_t dwMax) { return ProbeBlock(dwMin, dwMax); },
			[this](uint32_t dwMin, uint32_t dwMax) { return IsExcluded(dwMin, dwMax); });

	TItemIDRangeTable spare = { 0, 0, 0 };

	if (plan.eResult != item_id_ledger::RESULT_OK)
		sys_err("ITEM_ID_LEDGER: spare request of %s:%u refused (%s) %s; zero range sent", owner.strIP.c_str(),
				(unsigned) owner.wPort, item_id_ledger::ResultName(plan.eResult), plan.strDetail.c_str());
	else if (Write(plan, "SPARE", owner))
	{
		m_ledger.Apply(plan);
		if (plan.main.IsSet())
			peer->SetItemIDRange(ToTable(plan.main));
		spare = ToTable(plan.spare);
		peer->SetSpareItemIDRange(spare);
	}

	peer->EncodeHeader(DG::ACK_SPARE_ITEM_ID_RANGE, 0, sizeof(TItemIDRangeTable));
	peer->Encode(&spare, sizeof(TItemIDRangeTable));
}

bool CItemIDRangeManager::BuildRange(DWORD dwMin, DWORD dwMax, TItemIDRangeTable& range)
{
	char szQuery[1024];
	DWORD dwItemMaxID = 0;
	MYSQL_ROW row;

	snprintf(szQuery, sizeof(szQuery), "SELECT MAX(id) FROM item%s WHERE id >= %u and id <= %u", GetTablePostfix(), dwMin, dwMax);

	auto pMsg = CDBManager::instance().DirectQuery(szQuery);

	if (pMsg != NULL)
	{
		if (pMsg->Get()->uiNumRows > 0)
		{
			row = mysql_fetch_row(pMsg->Get()->pSQLResult);
			str_to_number(dwItemMaxID, row[0]);
		}
	}

	if (dwItemMaxID == 0)
		dwItemMaxID = dwMin;
	else
		dwItemMaxID++;
	
	if ((dwMax < dwItemMaxID) || (dwMax - dwItemMaxID < cs_dwMinimumRemainCount))
	{
		sys_log(0, "ItemIDRange: Build %u ~ %u start: %u\tNOT USE remain count is below %u",
			   	dwMin, dwMax, dwItemMaxID, cs_dwMinimumRemainCount);
	}
	else
	{
		range.dwMin = dwMin;
		range.dwMax = dwMax;
		range.dwUsableItemIDMin = dwItemMaxID;

		snprintf(szQuery, sizeof(szQuery), "SELECT COUNT(*) FROM item%s WHERE id >= %u AND id <= %u", 
				GetTablePostfix(), range.dwUsableItemIDMin, range.dwMax);

		auto pMsg2 = CDBManager::instance().DirectQuery(szQuery);

		if (pMsg2 != NULL)
		{
			if (pMsg2->Get()->uiNumRows > 0)
			{
				DWORD count = 0;
				row = mysql_fetch_row(pMsg2->Get()->pSQLResult);
				str_to_number(count, row[0]);

				if (count > 0)
				{
					sys_err("ItemIDRange: Build: %u ~ %u\thave a item", range.dwUsableItemIDMin, range.dwMax);
					return false;
				}
				else
				{
					sys_log(0, "ItemIDRange: Build: %u ~ %u start:%u", range.dwMin, range.dwMax, range.dwUsableItemIDMin);
					return true;
				}
			}
		}
	}

	return false;
}
