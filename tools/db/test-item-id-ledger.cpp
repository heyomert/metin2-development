// Tests of db/ItemIDLedger.h (A-51): the item ID block decisions, without SQL. From the repo root:
//   c++ -std=c++20 -I server-src/src -o test-item-id-ledger tools/db/test-item-id-ledger.cpp && ./test-item-id-ledger
#include "db/ItemIDLedger.h"

#include <cstdio>
#include <functional>
#include <map>
#include <set>

namespace L = item_id_ledger;

static int g_fail = 0;
static int g_pass = 0;

static void check(bool ok, const char* what)
{
	if (ok)
		++g_pass;
	else
	{
		++g_fail;
		std::printf("FAIL: %s\n", what);
	}
}

// A database: the highest saved ID per block (MySQL + db item cache); a block can be made unreadable
struct FakeDB
{
	std::map<uint32_t, uint32_t> highest;	// block min -> highest ID saved in it
	std::set<uint32_t> unreadable;
	int probes = 0;

	L::Probe operator()(uint32_t dwMin, uint32_t dwMax)
	{
		++probes;
		if (unreadable.count(dwMin))
			return L::Probe{};
		auto it = highest.find(dwMin);
		return L::ProbeFromMax(dwMin, dwMax, it == highest.end() ? 0 : it->second);
	}

	void Save(uint32_t dwID)
	{
		const uint32_t dwMin = ((dwID - 1) / L::BLOCK_SIZE) * L::BLOCK_SIZE + 1;
		uint32_t& h = highest[dwMin];
		if (dwID > h)
			h = dwID;
	}
};

// db's own ITEM_ID_RANGE (server/share/conf/db.txt: 2000000000 2100000000)
static bool Excluded(uint32_t dwMin, uint32_t dwMax)
{
	return dwMin <= 2100000000u && dwMax >= 2000000000u;
}

static L::Owner Core(uint16_t port) { return L::Owner{ "192.0.2.10", port }; }

// Plan + write (always succeeds here) + apply
static L::Plan Boot(L::Ledger& led, FakeDB& db, const L::Owner& o, uint64_t nonce)
{
	L::Plan p = led.PlanBoot(o, nonce, std::ref(db), Excluded);
	if (p.eResult == L::RESULT_OK)
		led.Apply(p);
	return p;
}

static L::Plan Setup(L::Ledger& led, FakeDB& db, const L::Owner& o, uint64_t nonce, L::Range m, L::Range s)
{
	L::Plan p = led.PlanSetup(o, nonce, m, s, std::ref(db), Excluded);
	if (p.eResult == L::RESULT_OK)
		led.Apply(p);
	return p;
}

static L::Plan Spare(L::Ledger& led, FakeDB& db, const L::Owner& o, uint64_t nonce)
{
	L::Plan p = led.PlanSpare(o, nonce, std::ref(db), Excluded);
	if (p.eResult == L::RESULT_OK)
		led.Apply(p);
	return p;
}

static bool Disjoint(const L::Ledger& led)
{
	// every row is one block of the geometry, keys are unique by construction; check no two owners share a block and
	// every active row of an identity is unique per role
	std::map<std::string, int> mains, spares;
	for (uint32_t k = L::FIRST_BLOCK; k <= L::LAST_BLOCK; ++k)
	{
		const L::Block* b = led.Find(L::BlockMin(k));
		if (!b)
			continue;
		if (!L::IsBlock(b->dwMin, b->dwMax))
			return false;
		const std::string key = b->owner.strIP + ":" + std::to_string(b->owner.wPort);
		if (b->eRole == L::ROLE_MAIN && ++mains[key] > 1)
			return false;
		if (b->eRole == L::ROLE_SPARE && ++spares[key] > 1)
			return false;
	}
	return true;
}

int main()
{
	// --- geometry ---
	check(L::BlockMin(1) == 10000001u && L::BlockMax(1) == 20000000u, "G1 block 1 = 10000001..20000000");
	check(L::IsBlock(10000001u, 20000000u) && !L::IsBlock(10000000u, 20000000u) && !L::IsBlock(10000001u, 20000001u),
			"G2 IsBlock accepts exact blocks only");
	check(!L::IsBlock(L::BlockMin(0), L::BlockMax(0)) && !L::IsBlock(L::BlockMin(428), L::BlockMax(428)),
			"G3 block 0 and blocks past 427 are not handed out (as the old Build loop)");
	check(L::ProbeFromMax(10000001u, 20000000u, 0).dwUsable == 10000001u, "G4 empty block starts at its first ID");
	check(L::ProbeFromMax(10000001u, 20000000u, 10000173u).dwUsable == 10000174u, "G5 start = highest saved + 1");
	check(L::ProbeFromMax(10000001u, 20000000u, 19995000u).eProbe == L::PROBE_FULL, "G6 fewer than 10000 left = full");

	// --- first boots: disjoint blocks, db's own range skipped ---
	{
		L::Ledger led;
		FakeDB db;
		db.Save(20000173u);	// a block with saved items from an earlier run
		L::Plan a = Boot(led, db, Core(11011), 1);
		check(a.eResult == L::RESULT_OK && a.main.dwMin == 10000001u && a.spare.dwMin == 20000001u,
				"B1 first boot gets the two lowest free blocks");
		check(a.spare.dwUsable == 20000174u, "B2 a block with saved items starts above them");
		check(a.vecWrite.size() == 2, "B3 both blocks are written before they are given");
		L::Plan b = Boot(led, db, Core(11012), 7);
		check(b.eResult == L::RESULT_OK && b.main.dwMin == 30000001u && b.spare.dwMin == 40000001u,
				"B4 another core gets other blocks");
		check(Disjoint(led), "B5 ledger stays one main and one spare per identity");

		// fill everything up to db's own range: blocks 200..209 are never given
		for (uint16_t port = 20000; port < 20200 && led.Size() < 2 * 200; ++port)	// bounded: a broken ledger must fail, not hang
		{
			L::Plan p = Boot(led, db, Core(port), port);
			if (p.eResult != L::RESULT_OK)
				break;
			check(!Excluded(p.main.dwMin, p.main.dwMax) && !Excluded(p.spare.dwMin, p.spare.dwMax),
					"B6 db's own ITEM_ID_RANGE blocks are never given");
		}
	}

	// --- the same identity boots again (crash / restart): continues its blocks above what is saved ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 1);
		db.Save(10000500u);	// items the first process saved
		L::Plan again = Boot(led, db, Core(11011), 2);
		check(again.eResult == L::RESULT_OK && again.main.dwMin == 10000001u && again.main.dwUsable == 10000501u,
				"R1 restarted core continues its main above its saved items");
		check(again.spare.dwMin == 20000001u, "R2 and keeps its spare");
		check(led.Find(10000001u)->ullNonce == 2 && led.Find(20000001u)->ullNonce == 2, "R3 rows carry the new nonce");
		check(led.Size() == 2, "R4 no new block is burnt by a restart");

		// same nonce again (its answer was lost): the same blocks
		L::Plan dup = Boot(led, db, Core(11011), 2);
		check(dup.main.dwMin == 10000001u && dup.spare.dwMin == 20000001u && led.Size() == 2,
				"R5 a repeated BOOT of the same process gets the same blocks");

		// main full: retired, spare becomes main, a new spare is taken
		db.Save(19999999u);
		L::Plan full = Boot(led, db, Core(11011), 3);
		check(full.main.dwMin == 20000001u && full.spare.dwMin == 30000001u && led.Find(10000001u)->eRole == L::ROLE_USED,
				"R6 a full main is retired and never given again");
	}

	// --- db restart: ledger reloaded, the cores reconnect with SETUP (no BOOT) ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 1);
		Boot(led, db, Core(11012), 2);
		std::vector<L::Block> rows;
		for (uint32_t k = L::FIRST_BLOCK; k <= L::LAST_BLOCK; ++k)
			if (const L::Block* b = led.Find(L::BlockMin(k)))
				rows.push_back(*b);

		L::Ledger restarted;
		restarted.Load(rows);
		L::Plan s = Setup(restarted, db, Core(11011), 1, L::Range{ 10000001u, 20000000u, 10000777u },
				L::Range{ 20000001u, 30000000u, 20000001u });
		check(s.eResult == L::RESULT_OK && s.vecWrite.empty() && !s.bSendSpare, "D1 matching SETUP writes nothing");

		// a third core boots while the others are still reconnecting: it never gets their blocks
		L::Plan c = Boot(restarted, db, Core(11013), 9);
		check(c.main.dwMin == 50000001u && c.spare.dwMin == 60000001u, "D2 a booting core never gets blocks the ledger holds");

		// the 11012 process reconnects: also matches
		L::Plan s2 = Setup(restarted, db, Core(11012), 2, L::Range{ 30000001u, 40000000u, 30000001u },
				L::Range{ 40000001u, 50000000u, 40000001u });
		check(s2.eResult == L::RESULT_OK && s2.vecWrite.empty(), "D3 second core matches");
		check(Disjoint(restarted), "D4 ledger consistent after the restart");
	}

	// --- SETUP right after this connection's BOOT (no range claimed yet) ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 5);
		L::Plan s = Setup(led, db, Core(11011), 5, L::Range{}, L::Range{});
		check(s.eResult == L::RESULT_OK && s.main.dwMin == 10000001u && s.spare.dwMin == 20000001u, "S1 SETUP after BOOT binds");
		L::Plan bad = Setup(led, db, Core(11011), 6, L::Range{}, L::Range{});
		check(bad.eResult == L::RESULT_CONFLICT, "S2 no claim and no BOOT of this process is refused");
		L::Plan unknown = Setup(led, db, Core(11099), 1, L::Range{}, L::Range{});
		check(unknown.eResult == L::RESULT_CONFLICT, "S3 an identity with no rows and no claim is refused");
	}

	// --- spare request reached db, its answer was lost (outage) ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 1);
		L::Plan sp = Spare(led, db, Core(11011), 1);
		check(sp.eResult == L::RESULT_OK && sp.spare.dwMin == 30000001u && led.Find(10000001u)->eRole == L::ROLE_USED &&
				led.Find(20000001u)->eRole == L::ROLE_MAIN, "P1 spare request: main retired, spare is main, new spare");
		// the game never got 30000001: it reconnects with main = 20000001, no spare
		L::Plan s = Setup(led, db, Core(11011), 1, L::Range{ 20000001u, 30000000u, 20000050u }, L::Range{});
		check(s.eResult == L::RESULT_OK && s.bSendSpare && s.spare.dwMin == 30000001u,
				"P2 the spare db already holds for it is sent again, not burnt");
		check(led.Find(30000001u)->eRole == L::ROLE_SPARE && led.Size() == 3, "P3 no block wasted");
	}

	// --- spare request lost before db (outage) ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 1);
		// the game switched to its spare (main full) and has no spare now
		L::Plan s = Setup(led, db, Core(11011), 1, L::Range{ 20000001u, 30000000u, 20000003u }, L::Range{});
		check(s.eResult == L::RESULT_OK && s.bSendSpare && s.spare.dwMin == 30000001u,
				"P4 SETUP applies the switch and sends a new spare");
		check(led.Find(10000001u)->eRole == L::ROLE_USED && led.Find(20000001u)->eRole == L::ROLE_MAIN,
				"P5 the left main is retired, the spare is main");
	}

	// --- ledger rolled back (restored backup) while a core ran: claims are adopted when free, refused when held ---
	{
		L::Ledger led;
		FakeDB db;
		L::Plan adopt = Setup(led, db, Core(11011), 4, L::Range{ 70000001u, 80000000u, 70000100u },
				L::Range{ 80000001u, 90000000u, 80000001u });
		check(adopt.eResult == L::RESULT_OK && led.Find(70000001u) && led.Find(70000001u)->eRole == L::ROLE_MAIN &&
				led.Find(80000001u)->eRole == L::ROLE_SPARE, "A1 free blocks a running core holds are adopted");
		Boot(led, db, Core(11012), 8);	// takes 10M/20M
		L::Plan clash = Setup(led, db, Core(11013), 3, L::Range{ 10000001u, 20000000u, 10000001u }, L::Range{});
		check(clash.eResult == L::RESULT_CONFLICT && clash.vecWrite.empty(), "A2 a block held by another identity is refused");
		L::Plan odd = Setup(led, db, Core(11013), 3, L::Range{ 10000002u, 20000000u, 10000002u }, L::Range{});
		check(odd.eResult == L::RESULT_CONFLICT, "A3 a claimed range that is not a block is refused");
		db.Save(10000999u);
		Boot(led, db, Core(11012), 9);	// nothing changes for 11013
		L::Plan used = Setup(led, db, Core(11012), 9, L::Range{ 70000001u, 80000000u, 70000100u }, L::Range{});
		check(used.eResult == L::RESULT_CONFLICT, "A4 a block of another identity is refused even for a known core");
	}

	// --- a core still uses a block of its own that a row retired: active again, still nobody else's ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 1);
		Spare(led, db, Core(11011), 1);	// 10M retired, 20M main, 30M spare
		L::Plan back = Setup(led, db, Core(11011), 1, L::Range{ 10000001u, 20000000u, 10000500u }, L::Range{});
		check(back.eResult == L::RESULT_OK && led.Find(10000001u)->eRole == L::ROLE_MAIN && led.Find(20000001u)->eRole == L::ROLE_USED,
				"A5 its own retired block it still uses is active again (the core is not cut off)");
		L::Plan other = Boot(led, db, Core(11012), 2);
		check(other.main.dwMin != 10000001u && other.main.dwMin != 20000001u && other.spare.dwMin != 10000001u &&
				other.spare.dwMin != 20000001u && other.main.dwMin != 30000001u && other.spare.dwMin != 30000001u,
				"A6 none of the first core's blocks (active or retired) goes to another core");
	}

	// --- creation vs transfer ---
	{
		L::Ledger led;
		FakeDB db;
		Boot(led, db, Core(11011), 1);
		Boot(led, db, Core(11012), 2);
		check(led.CheckCreate(Core(11011), 10000005u, false) == L::Ledger::CREATE_OK, "C1 new ID in own block is accepted");
		check(led.CheckCreate(Core(11011), 20000005u, false) == L::Ledger::CREATE_OK, "C2 own spare block too");
		check(led.CheckCreate(Core(11011), 30000005u, false) == L::Ledger::CREATE_FOREIGN_BLOCK,
				"C3 an ID in another core's block is refused");
		check(led.CheckCreate(Core(11011), 10000005u, true) == L::Ledger::CREATE_DUPLICATE,
				"C4 an ID db already holds is refused (no silent owner change)");
		check(led.CheckCreate(Core(11011), 2000000500u, false) == L::Ledger::CREATE_FOREIGN_BLOCK,
				"C5 db's own award range is never a game creation");
		Spare(led, db, Core(11011), 1);	// 10M retired
		check(led.CheckCreate(Core(11011), 10000006u, false) == L::Ledger::CREATE_OK,
				"C6 a late first save from the retired main is still the sender's block");
	}

	// --- failures: nothing is given, nothing changes ---
	{
		L::Ledger led;
		FakeDB db;
		db.unreadable.insert(10000001u);
		L::Plan p = Boot(led, db, Core(11011), 1);
		check(p.eResult == L::RESULT_PROBE_ERROR && p.vecWrite.empty() && led.Size() == 0,
				"F1 an unreadable block refuses the BOOT (never taken as empty)");
		db.unreadable.clear();
		Boot(led, db, Core(11011), 1);
		db.unreadable.insert(10000001u);
		L::Plan r = Boot(led, db, Core(11011), 2);
		check(r.eResult == L::RESULT_PROBE_ERROR && led.Find(10000001u)->ullNonce == 1,
				"F2 a restart whose block cannot be read changes nothing");

		// written plan not applied (write failed): the ledger does not change
		db.unreadable.clear();
		L::Ledger led2;
		L::Plan np = led2.PlanBoot(Core(11011), 1, std::ref(db), Excluded);
		check(np.eResult == L::RESULT_OK && led2.Size() == 0, "F3 a plan is not in the ledger until applied");

		// no spare request without identity
		L::Plan nb = led.PlanSpare(L::Owner{}, 1, std::ref(db), Excluded);
		check(nb.eResult == L::RESULT_NOT_BOUND, "F4 spare request of an unbound connection is refused");
	}

	// --- one identity, two connections ---
	{
		check(L::IdentityClash(false, 0, 0, 5, 100) == L::CLASH_NONE, "I1 no other connection: nothing to do");
		check(L::IdentityClash(true, 5, 99, 5, 100) == L::CLASH_FENCE_OTHER, "I2 same process on a new connection: the old one is fenced");
		check(L::IdentityClash(true, 4, 99, 5, 100) == L::CLASH_REFUSE, "I3 another live process with this identity: refused");
		check(L::IdentityClash(true, 4, 100 - L::IDENTITY_SILENCE_SECONDS, 5, 100) == L::CLASH_FENCE_OTHER,
				"I4 another process silent for the limit (dead, link gone): fenced");
		check(L::IdentityClash(true, 4, 100 - L::IDENTITY_SILENCE_SECONDS + 1, 5, 100) == L::CLASH_REFUSE,
				"I5 just under the limit: still live, refused");
	}

	// --- capacity ---
	{
		L::Ledger led;
		FakeDB db;
		int ok = 0;
		L::Plan last;
		for (uint16_t port = 30000; port < 30300; ++port)
		{
			last = Boot(led, db, Core(port), port);
			if (last.eResult != L::RESULT_OK)
				break;
			++ok;
		}
		check(last.eResult == L::RESULT_NO_FREE_BLOCK && last.vecWrite.empty(), "K1 exhaustion is an explicit refusal");
		// db's range 2000000000..2100000000 touches blocks 199..209 (block 199 ends at 2000000000): 11 blocks
		check(ok == (427 - 11) / 2, "K2 every free block (427 minus the 11 touching db's range) is used before refusing");
		check(Excluded(L::BlockMin(199), L::BlockMax(199)) && !Excluded(L::BlockMin(198), L::BlockMax(198)) &&
				!Excluded(L::BlockMin(210), L::BlockMax(210)), "K4 block 199 (ends at 2000000000) is db's, 198 and 210 are not");
		check(Disjoint(led), "K3 ledger consistent at exhaustion");
	}

	std::printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
