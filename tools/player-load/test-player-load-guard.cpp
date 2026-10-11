// TEST TOOL ONLY (no runtime code). Unit tests for the pure functions of server-src/src/common/player_load_guard.h
// and db/QID.h IsPlayerLoadQuery (A-17 player load guards). db and game call the same functions.
//
//   c++ -std=c++20 -I server-src/src -o test-player-load-guard tools/player-load/test-player-load-guard.cpp && ./test-player-load-guard
#include "common/player_load_guard.h"
#include "db/QID.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace plg = player_load_guard;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	struct Slot { uint32_t dwID; };
	struct Row { uint32_t owner; uint32_t other[5]; };	// 24 bytes, owner first

	std::vector<char> Buffer(uint32_t pid, uint32_t count, size_t rowBytes)
	{
		std::vector<char> v(sizeof(uint32_t) * 2 + rowBytes, 0);
		std::memcpy(v.data(), &pid, sizeof(pid));
		std::memcpy(v.data() + sizeof(pid), &count, sizeof(count));
		return v;
	}
}

int main()
{
	// Ownership: a pid is loadable only if one of the account's slots holds it
	Slot slots[4] = { { 10 }, { 0 }, { 30 }, { 0 } };
	check(plg::IsAccountPlayer(slots, 4, 10) && plg::IsAccountPlayer(slots, 4, 30), "ownership: pids in the slots are accepted");
	check(!plg::IsAccountPlayer(slots, 4, 20), "ownership: a pid in no slot is refused");
	check(!plg::IsAccountPlayer(slots, 4, 0), "ownership: pid 0 (empty slot) is never a character");
	check(!plg::IsAccountPlayer(slots, 0, 10), "ownership: no slots, nothing is accepted");

	// Slot set: create success
	check(plg::SetSlot(slots, 4, 1, 11) && slots[1].dwID == 11 && plg::IsAccountPlayer(slots, 4, 11), "create: slot 1 holds the new pid, loadable at once");
	check(slots[0].dwID == 10 && slots[2].dwID == 30 && slots[3].dwID == 0, "create: other slots unchanged");
	check(!plg::SetSlot(slots, 4, 4, 99) && !plg::IsAccountPlayer(slots, 4, 99), "create: index out of range changes nothing");
	check(!plg::SetSlot(slots, 4, 3, 0) && slots[3].dwID == 0, "create: pid 0 is not written");

	// Slot clear: delete success, only when the slot still holds that pid
	check(!plg::ClearSlot(slots, 4, 1, 12) && slots[1].dwID == 11, "delete: another pid in the slot is not cleared");
	check(!plg::ClearSlot(slots, 4, 0, 11) && slots[0].dwID == 10, "delete: the pid in a different slot is not cleared");
	check(!plg::ClearSlot(slots, 4, 5, 11), "delete: index out of range changes nothing");
	check(plg::ClearSlot(slots, 4, 1, 11) && slots[1].dwID == 0 && !plg::IsAccountPlayer(slots, 4, 11), "delete: slot cleared, old pid no longer loadable");

	// delete -> create -> load at once
	check(plg::SetSlot(slots, 4, 1, 12) && plg::IsAccountPlayer(slots, 4, 12) && !plg::IsAccountPlayer(slots, 4, 11),
			"delete then create: new pid loadable, deleted pid still refused");

	// PID equality: a result applies only to the character it was loaded for
	check(plg::IsForCharacter(12, 12), "pid: same pid applies");
	check(!plg::IsForCharacter(11, 12), "pid: other pid is dropped");
	check(!plg::IsForCharacter(0, 0) && !plg::IsForCharacter(0, 12), "pid: pid 0 never applies");

	// Row owners
	Row rows[3] = { { 12, {} }, { 12, {} }, { 12, {} } };
	auto ownerOf = [](const Row& r) { return r.owner; };
	check(plg::AllRowsOwnedBy(rows, 3, 12, ownerOf), "rows: all owned by the pid");
	rows[2].owner = 11;
	check(!plg::AllRowsOwnedBy(rows, 3, 12, ownerOf), "rows: one foreign row refuses the result");
	check(plg::AllRowsOwnedBy(rows, 0, 12, ownerOf), "rows: an empty result passes on its header pid (checked by IsForCharacter)");

	// Packet size: [pid][count][rows]
	uint32_t count = 99;
	auto empty = Buffer(12, 0, 0);
	check(plg::IsLoadResultSize(empty.size(), sizeof(Row), &count, empty.data()) && count == 0, "size: empty result (8 bytes) accepted, count 0");
	auto one = Buffer(12, 1, sizeof(Row));
	check(plg::IsLoadResultSize(one.size(), sizeof(Row), &count, one.data()) && count == 1, "size: 1 row accepted");
	auto many = Buffer(12, 7, sizeof(Row) * 7);
	check(plg::IsLoadResultSize(many.size(), sizeof(Row), &count, many.data()) && count == 7, "size: N rows accepted");
	check(!plg::IsLoadResultSize(many.size() - 1, sizeof(Row), &count, many.data()), "size: one byte short refused");
	check(!plg::IsLoadResultSize(many.size() + 1, sizeof(Row), &count, many.data()), "size: one byte extra refused");
	check(!plg::IsLoadResultSize(4, sizeof(Row), &count, empty.data()), "size: shorter than the header refused");
	auto huge = Buffer(12, 0xFFFFFFFFu, 0);
	check(!plg::IsLoadResultSize(huge.size(), sizeof(Row), &count, huge.data()), "size: count larger than the payload refused (no overflow)");
	check(!plg::IsLoadResultSize(one.size(), 0, &count, one.data()), "size: row size 0 refused");

	// The pre-A-17 layout [count][rows] never matches: 4 + n*R == 8 + c*R has no solution for R > 4
	int legacyAccepted = 0;
	for (uint32_t n = 0; n <= 200; ++n)
	{
		std::vector<char> legacy(sizeof(uint32_t) + sizeof(Row) * n, 0);
		std::memcpy(legacy.data(), &n, sizeof(n));
		for (uint32_t i = 0; i < n; ++i)	// any owner value in the rows, read as a count by the new layout
			std::memcpy(legacy.data() + sizeof(uint32_t) + sizeof(Row) * i, &i, sizeof(i));
		if (plg::IsLoadResultSize(legacy.size(), sizeof(Row), &count, legacy.data()))
			++legacyAccepted;
	}
	check(legacyAccepted == 0, "size: legacy [count][rows] layout refused for 0..200 rows");

	// Query ownership on peer loss: the four load queries own a ClientHandleInfo, others do not
	check(IsPlayerLoadQuery(QID_PLAYER) && IsPlayerLoadQuery(QID_ITEM) && IsPlayerLoadQuery(QID_QUEST) && IsPlayerLoadQuery(QID_AFFECT),
			"queries: player/item/quest/affect loads own their ClientHandleInfo");
	check(!IsPlayerLoadQuery(QID_LOGIN) && !IsPlayerLoadQuery(QID_ITEM_SAVE) && !IsPlayerLoadQuery(QID_PLAYER_DELETE)
			&& !IsPlayerLoadQuery(QID_SAFEBOX_LOAD) && !IsPlayerLoadQuery(QID_ITEM_AWARD_LOAD),
			"queries: other queries are not freed by the peer-loss path");

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
