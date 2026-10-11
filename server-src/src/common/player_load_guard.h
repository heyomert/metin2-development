#pragma once

// A-17 player load guards (docs/worklog/2026-10-11-player-load-guards.md). Pure decisions shared by db and game and
// tested as is by tools/player-load/test-player-load-guard.cpp:
// - db loads a character only for the account that owns its slot (LoginData account table, kept current on create
//   and delete);
// - game applies an item or quest load result only to the character it was loaded for. The result names its pid
//   in front, so an empty result is checked like any other.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace player_load_guard
{
	// players: the account's slots (TSimplePlayer or anything with dwID); pid 0 is an empty slot, never a character
	template <class TPlayer>
	inline bool IsAccountPlayer(const TPlayer* players, size_t count, uint32_t pid)
	{
		if (pid == 0)
			return false;

		for (size_t i = 0; i < count; ++i)
			if (players[i].dwID == pid)
				return true;

		return false;
	}

	// Character create succeeded: the slot holds the new pid (the slot was checked empty before the INSERT)
	template <class TPlayer>
	inline bool SetSlot(TPlayer* players, size_t count, size_t index, uint32_t pid)
	{
		if (index >= count || pid == 0)
			return false;

		players[index].dwID = pid;
		return true;
	}

	// Character delete succeeded: the slot is cleared only if it still holds that pid
	template <class TPlayer>
	inline bool ClearSlot(TPlayer* players, size_t count, size_t index, uint32_t pid)
	{
		if (index >= count || pid == 0 || players[index].dwID != pid)
			return false;

		players[index].dwID = 0;
		return true;
	}

	// A load result belongs to this character only if it names the character's pid
	inline bool IsForCharacter(uint32_t resultPid, uint32_t characterPid)
	{
		return resultPid != 0 && resultPid == characterPid;
	}

	// Every row of the result is owned by pid (item.owner, quest.dwPID); an empty result passes on its header pid
	template <class TRow, class TOwnerOf>
	inline bool AllRowsOwnedBy(const TRow* rows, size_t count, uint32_t pid, TOwnerOf ownerOf)
	{
		for (size_t i = 0; i < count; ++i)
			if (ownerOf(rows[i]) != pid)
				return false;

		return true;
	}

	// Load result layout: [pid u32][count u32][count rows]. The size must match exactly: a mismatch is a different
	// protocol (game and db from different builds), never parsed
	inline bool IsLoadResultSize(size_t size, size_t rowSize, uint32_t* pCount, const char* data)
	{
		if (size < sizeof(uint32_t) * 2)
			return false;

		uint32_t count = 0;
		std::memcpy(&count, data + sizeof(uint32_t), sizeof(count));

		if (rowSize == 0 || count > (size - sizeof(uint32_t) * 2) / rowSize || size != sizeof(uint32_t) * 2 + rowSize * count)
			return false;

		*pCount = count;
		return true;
	}
}
