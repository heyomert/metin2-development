// TEST TOOL ONLY (no runtime code). A-29 guild creation authorization: the decisions of
// server-src/src/game/guild_create_intent.h, tested as is (the game uses the same header).
//
//   c++ -std=c++20 -I server-src/src -o test-guild-create-intent tools/guild/test-guild-create-intent.cpp && ./test-guild-create-intent
#include "game/guild_create_intent.h"

#include <cstdio>
#include <string>

namespace gi = guild_create_intent;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	constexpr uint32_t GM1 = 11000, GM2 = 11002, GM3 = 11004;
	constexpr uint32_t OBSERVER = 11005, WAREHOUSE = 9005;

	gi::EResult Consume(int64_t ms, bool npc, uint32_t vnum, uint32_t intentVnum, int dist, int level)
	{
		return gi::CanConsume(true, ms, npc, vnum, intentVnum, dist, level);
	}
}

int main()
{
	// Parameters are the approved design values
	check(gi::MIN_LEVEL == 40 && gi::NPC_MAX_DISTANCE == 1000 && gi::TTL_MS == 180000, "design values: level 40, distance 1000, TTL 3 min");

	// Guild manager vnums (questnpc.txt guild_man1/2/3)
	check(gi::IsGuildManagerVnum(GM1) && gi::IsGuildManagerVnum(GM2) && gi::IsGuildManagerVnum(GM3), "11000/11002/11004 are guild managers");
	check(!gi::IsGuildManagerVnum(OBSERVER) && !gi::IsGuildManagerVnum(WAREHOUSE) && !gi::IsGuildManagerVnum(0) && !gi::IsGuildManagerVnum(11001),
			"observer, warehouse, 0 and 11001 are not");

	// Issue
	check(gi::CanIssue(true, GM3, 0, 40) == gi::OK, "issue: guild manager, next to it, level 40");
	check(gi::CanIssue(true, GM1, 999, 99) == gi::OK, "issue: distance 999 is inside");
	check(gi::CanIssue(false, 0, 0, 40) == gi::NPC_GONE, "issue: no current NPC (quest not from an NPC)");
	check(gi::CanIssue(true, OBSERVER, 0, 40) == gi::WRONG_NPC, "issue: another NPC");
	check(gi::CanIssue(true, GM3, 1000, 40) == gi::TOO_FAR, "issue: distance 1000 is outside");
	check(gi::CanIssue(true, GM3, 13600, 40) == gi::TOO_FAR, "issue: remote click (R2 distance) refused");
	check(gi::CanIssue(true, GM3, 0, 39) == gi::LOW_LEVEL, "issue: level 39 refused");
	check(gi::CanIssue(true, GM3, 0, 1) == gi::LOW_LEVEL, "issue: level 1 refused (R1)");

	// Consume
	check(gi::CanConsume(false, 0, true, GM3, GM3, 0, 40) == gi::NO_INTENT, "consume: no intent (forged packet, replay, second packet)");
	check(gi::CanConsume(false, 0, false, 0, 0, 0, 1) == gi::NO_INTENT, "consume: no intent wins over every other field");
	check(Consume(0, true, GM3, GM3, 0, 40) == gi::OK, "consume: fresh, same NPC, next to it, level 40");
	check(Consume(gi::TTL_MS, true, GM3, GM3, 999, 40) == gi::OK, "consume: exactly at TTL is still valid");
	check(Consume(gi::TTL_MS + 1, true, GM3, GM3, 0, 40) == gi::EXPIRED, "consume: 1 ms after TTL expired");
	check(Consume(-1, true, GM3, GM3, 0, 40) == gi::EXPIRED, "consume: negative elapsed time refused");
	check(Consume(1000, false, 0, GM3, 0, 40) == gi::NPC_GONE, "consume: NPC VID not found (despawn/respawn)");
	check(Consume(1000, true, GM1, GM3, 0, 40) == gi::WRONG_NPC, "consume: VID now holds a different guild manager vnum");
	check(Consume(1000, true, OBSERVER, OBSERVER, 0, 40) == gi::WRONG_NPC, "consume: recorded vnum is not a guild manager");
	check(Consume(1000, true, GM3, GM3, 1000, 40) == gi::TOO_FAR, "consume: walked away to 1000");
	check(Consume(1000, true, GM3, GM3, 0, 39) == gi::LOW_LEVEL, "consume: level dropped below 40 after the intent");

	// Order: an expired intent is not reported as anything else
	check(Consume(gi::TTL_MS + 1, false, 0, GM3, 5000, 1) == gi::EXPIRED, "consume: expired is checked before NPC, distance and level");

	// No combination other than a fresh valid one is accepted
	int iAccepted = 0, iCases = 0;
	for (int64_t ms : { int64_t(-1), int64_t(0), gi::TTL_MS, gi::TTL_MS + 1 })
		for (int npc = 0; npc <= 1; ++npc)
			for (uint32_t v : { GM3, GM1, OBSERVER })
				for (int dist : { 0, 999, 1000 })
					for (int level : { 39, 40 })
					{
						++iCases;
						const bool bValid = ms >= 0 && ms <= gi::TTL_MS && npc && v == GM3 && dist < 1000 && level >= 40;
						if ((Consume(ms, npc != 0, v, GM3, dist, level) == gi::OK) != bValid)
							++iAccepted;
					}
	check(iAccepted == 0, "consume: OK exactly when fresh + same guild manager + < 1000 + level >= 40 (" + std::to_string(iCases) + " cases)");

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
