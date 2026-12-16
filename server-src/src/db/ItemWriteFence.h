#pragma once

#include "ItemIDLedger.h"
#include <unordered_map>
#include <vector>

// A refusal blocks untagged writes from this core for the life of db. Only
// an authoritative load can issue a tag, never CREATE, reconnect or a timeout.
class ItemWriteFence
{
	using Owner = item_id_ledger::Owner;
	struct Entry
	{
		Owner core;
		uint64_t boot = 0;
		uint32_t token = 0;
	};
	std::unordered_map<uint32_t, std::vector<Entry>> refused;
	uint32_t lastToken = 0;

	static constexpr uint32_t NextToken(uint32_t last)
	{
		return last == UINT32_MAX ? 0 : last + 1;
	}

	Entry* Find(uint32_t id, const Owner& core)
	{
		auto it = refused.find(id);
		if (it != refused.end())
			for (auto& entry : it->second)
				if (entry.core == core)
					return &entry;
		return nullptr;
	}

	// Only one grant for this item can be current, across all cores.
	Entry* RetireAndFind(uint32_t id, const Owner* loadingCore)
	{
		Entry* match = nullptr;
		auto it = refused.find(id);
		if (it == refused.end())
			return nullptr;
		for (auto& entry : it->second)
		{
			entry.token = 0;
			if (loadingCore && entry.core == *loadingCore)
				match = &entry;
		}
		return match;
	}

public:
	void Refuse(uint32_t id, const Owner& core)
	{
		if (!Find(id, core))
			refused[id].push_back({core});
	}

	bool Allows(uint32_t id, const Owner& core, uint64_t boot, uint32_t token)
	{
		if (refused.empty())
			return token == 0;
		if (auto* entry = Find(id, core))
			return token && token == entry->token && boot && boot == entry->boot;
		return token == 0;
	}

	// A later authoritative load (even on an unaffected core) or a final
	// destroy ends the previous grant. Preserve every core's refusal.
	void Retire(uint32_t id)
	{
		if (!refused.empty())
			RetireAndFind(id, nullptr);
	}

	// No extra scan on servers without refusals. Only exceptional loads
	// carry the parallel array. New rewards appended after the SQL query
	// are not proof of a prior DB row and must retain a zero tag.
	template<class Row, class Eligible>
	std::vector<uint32_t> ForLoad(const Owner& core, uint64_t boot, uint32_t owner,
		const Row* rows, size_t verified, size_t total, Eligible eligible)
	{
		std::vector<uint32_t> tokens;
		if (refused.empty() || !core.IsSet() || !boot || !owner || verified > total)
			return tokens;

		// A-17 drops the whole batch on an owner mismatch. Do not rotate
		// even the first grant until we have checked the last loaded row.
		for (size_t i = 0; i < verified; ++i)
			if (rows[i].owner != owner)
				return tokens;

		for (size_t i = 0; i < verified; ++i)
		{
			const auto& row = rows[i];
			if (!row.id || !row.vnum || !row.count || !eligible(row.window))
				continue;
			auto* entry = RetireAndFind(row.id, &core);
			if (!entry)
				continue;

			// Never wrap to a previously issued token. Fail closed on exhaustion.
			entry->boot = boot;
			static_assert(NextToken(UINT32_MAX - 1) == UINT32_MAX && NextToken(UINT32_MAX) == 0);
			entry->token = NextToken(lastToken);
			if (entry->token)
				lastToken = entry->token;
			if (tokens.empty())
				tokens.resize(total);
			tokens[i] = entry->token;
		}
		return tokens;
	}
};
