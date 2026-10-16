// TEST TOOL ONLY (no runtime code). Step 2b-1: server-src/src/common/cache_flush_state.h tested as is (db will use the
// same header). A model of db's player/item caches runs on top of it: one FIFO SQL connection (results in order), a
// server that executes or refuses each statement (AMBIGUOUS may have executed), logout drop, relog, character delete and
// the safebox/mall move. The pre-2b behaviour (dirty cleared at send, result ignored, drop at logout) is modelled too,
// so the RB-23 BEFORE loss shows up next to the fix.
//
//   c++ -std=c++20 -I server-src/src -o test-cache-flush-state tools/db-cache/test-cache-flush-state.cpp && ./test-cache-flush-state
#include "common/cache_flush_state.h"

#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <string>

namespace cf = cache_flush;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string& what)
	{
		(ok ? g_pass : g_fail)++;
		printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	// Final outcome of one statement, as libsql reports it, and whether the server executed it
	enum class Sql { APPLIED, PERMANENT, NOT_DELIVERED, AMBIGUOUS_EXECUTED, AMBIGUOUS_NOT_EXECUTED };
	bool Executes(Sql o) { return o == Sql::APPLIED || o == Sql::AMBIGUOUS_EXECUTED; }
	bool Applied(Sql o) { return o == Sql::APPLIED; }

	struct Item
	{
		int owner = 0;
		int window = 1;	// 1 inventory, 3 safebox
		int pos = 0;
		bool deleted = false;	// tombstone (vnum 0)
		bool operator==(const Item& o) const { return owner == o.owner && window == o.window && pos == o.pos && deleted == o.deleted; }
	};

	enum class Kind { ITEM_REPLACE, ITEM_DELETE, PLAYER_UPDATE, ITEM_REPLACE_UNCACHED };

	struct Stmt
	{
		Kind kind;
		uint32_t key;
		Item item;
		int x = 0;
		bool tokened = false;
		cf::Token tok{ 0, 0 };
	};

	struct ItemCache
	{
		cf::State st;
		Item data;
	};

	struct PlayerCache
	{
		cf::State st;
		int x;
	};

	struct World
	{
		bool legacy = false;	// pre-2b: dirty cleared at send, result ignored, drop at logout

		// database
		std::map<uint32_t, Item> dbItem;
		std::map<uint32_t, int> dbPlayer;	// pid -> x

		// main SQL connection: queue, then results in order
		std::deque<Stmt> queue;
		std::deque<std::pair<Stmt, Sql>> results;
		std::deque<Sql> outcomes;	// injected outcomes for the next executed statements (default APPLIED)

		// db caches
		uint64_t nextGen = 1;
		std::map<uint32_t, ItemCache> item;
		std::map<uint32_t, std::set<uint32_t>> ownerSet;
		std::map<uint32_t, PlayerCache> player;
		std::set<uint32_t> loggedOut;
		int stale = 0;

		// ---- items
		void PutItem(uint32_t id, const Item& d)
		{
			auto it = item.find(id);
			if (it == item.end())
				it = item.emplace(id, ItemCache{ cf::State(nextGen++, true), d }).first;
			else
			{
				if (it->second.data.owner != d.owner)
					ownerSet[it->second.data.owner].erase(id);
				it->second.data = d;
				it->second.st.MarkDirty();
			}
			ownerSet[d.owner].insert(id);
		}
		void LoadItem(uint32_t id)	// relog without an item cache: rows come from the database, not dirty
		{
			const Item d = dbItem.at(id);
			item.emplace(id, ItemCache{ cf::State(nextGen++, false), d });
			ownerSet[d.owner].insert(id);
		}
		void FlushItem(uint32_t id)
		{
			ItemCache& c = item.at(id);
			if (!c.st.IsDirty())
				return;
			Stmt s{ c.data.deleted ? Kind::ITEM_DELETE : Kind::ITEM_REPLACE, id, c.data };
			s.tokened = true;
			s.tok = c.st.Issue();
			queue.push_back(s);
		}
		void DestroyItem(uint32_t id)	// CItemCache::Delete: tombstone, flushed at once
		{
			ItemCache& c = item.at(id);
			if (c.data.deleted)
				return;
			c.data.deleted = true;
			c.st.MarkDirty();
			FlushItem(id);
		}
		// QUERY_ITEM_SAVE to SAFEBOX/MALL: the cache object is removed and the row written uncached (S5 from here on)
		void MoveToSafebox(uint32_t id, const Item& d)
		{
			ownerSet[item.at(id).data.owner].erase(id);
			item.erase(id);
			Stmt s{ Kind::ITEM_REPLACE_UNCACHED, id, d };
			queue.push_back(s);
		}

		// ---- player
		void PutPlayer(uint32_t pid, int x)
		{
			auto it = player.find(pid);
			if (it == player.end())
				player.emplace(pid, PlayerCache{ cf::State(nextGen++, true), x });
			else
			{
				it->second.x = x;
				it->second.st.MarkDirty();
			}
		}
		void FlushPlayer(uint32_t pid)
		{
			PlayerCache& c = player.at(pid);
			if (!c.st.IsDirty())
				return;
			Stmt s{ Kind::PLAYER_UPDATE, pid, Item{}, c.x };
			s.tokened = true;
			s.tok = c.st.Issue();
			queue.push_back(s);
		}

		// ---- server: executes the queue head with the next injected outcome
		void Execute(int n = 1)
		{
			for (int i = 0; i < n && !queue.empty(); ++i)
			{
				const Stmt s = queue.front();
				queue.pop_front();
				Sql o = Sql::APPLIED;
				if (!outcomes.empty())
				{
					o = outcomes.front();
					outcomes.pop_front();
				}
				if (o != Sql::AMBIGUOUS_EXECUTED && Executes(o))
					Apply(s);
				else if (o == Sql::AMBIGUOUS_EXECUTED)
					lateAmbiguous.push_back(s);	// still runs on the server; ApplyLate() decides when
				results.emplace_back(s, o);
			}
		}
		std::deque<Stmt> lateAmbiguous;
		void ApplyLate() { while (!lateAmbiguous.empty()) { Apply(lateAmbiguous.front()); lateAmbiguous.pop_front(); } }
		void Apply(const Stmt& s)
		{
			switch (s.kind)
			{
				case Kind::ITEM_REPLACE:
				case Kind::ITEM_REPLACE_UNCACHED:
					dbItem[s.key] = s.item;
					break;
				case Kind::ITEM_DELETE:
					dbItem.erase(s.key);
					break;
				case Kind::PLAYER_UPDATE:
					if (dbPlayer.count(s.key))	// UPDATE never creates a row
						dbPlayer[s.key] = s.x;
					break;
			}
		}
		void DeleteByOwnerDirect(uint32_t owner)	// d21: DirectQuery on the other connection, runs at once
		{
			for (auto it = dbItem.begin(); it != dbItem.end();)
				it = it->second.owner == (int) owner && !it->second.deleted ? dbItem.erase(it) : std::next(it);
		}

		// ---- results in order (CClientManager::AnalyzeQueryResult)
		void Deliver()
		{
			while (!results.empty())
			{
				const auto [s, o] = results.front();
				results.pop_front();
				if (legacy || !s.tokened)
					continue;
				bool matched = false;
				if (s.kind == Kind::PLAYER_UPDATE)
				{
					auto it = player.find(s.key);
					matched = it != player.end() && it->second.st.OnResult(s.tok, Applied(o));
				}
				else
				{
					auto it = item.find(s.key);
					matched = it != item.end() && it->second.st.OnResult(s.tok, Applied(o));
				}
				if (!matched)
					++stale;
			}
		}
		void Run() { Execute(1000); Deliver(); }

		// ---- logout timer (UpdateLogoutPlayer): flush, drop only when every write of the player is durable
		bool PlayerDurable(uint32_t pid)
		{
			if (player.count(pid) && !player.at(pid).st.IsDurable())
				return false;
			for (uint32_t id : ownerSet[pid])
				if (!item.at(id).st.IsDurable())
					return false;
			return true;
		}
		void Logout(uint32_t pid)
		{
			loggedOut.insert(pid);
		}
		void LogoutTimer(uint32_t pid, bool bFirstPass)
		{
			if (!loggedOut.count(pid))
				return;
			if (bFirstPass || legacy)
			{
				for (uint32_t id : ownerSet[pid])
					FlushItem(id);
				if (player.count(pid))
					FlushPlayer(pid);
			}
			if (legacy || PlayerDurable(pid))
				Drop(pid);
		}
		void Drop(uint32_t pid)
		{
			for (uint32_t id : ownerSet[pid])
				item.erase(id);
			ownerSet.erase(pid);
			player.erase(pid);
			loggedOut.erase(pid);
		}
		// periodic retry (UpdatePlayerCache / UpdateItemCache with CheckFlushTimeout): flushes what is dirty
		void Timer()
		{
			for (auto& [pid, c] : player)
				FlushPlayer(pid);
			for (auto& [id, c] : item)
				FlushItem(id);
		}
		// relog (QUERY_PLAYER_LOAD): cancels the drop, reads the cache if there is one
		struct Seen { int x; std::map<uint32_t, Item> items; bool fromCache; };
		Seen Relog(uint32_t pid)
		{
			loggedOut.erase(pid);
			Seen v{};
			if (player.count(pid))
			{
				v.fromCache = true;
				v.x = player.at(pid).x;
				for (uint32_t id : ownerSet[pid])
					if (!item.at(id).data.deleted)
						v.items[id] = item.at(id).data;
				return v;
			}
			v.fromCache = false;
			v.x = dbPlayer.at(pid);
			player.emplace(pid, PlayerCache{ cf::State(nextGen++, false), v.x });
			for (auto& [id, d] : dbItem)
				if (d.owner == (int) pid && d.window == 1)
				{
					v.items[id] = d;
					LoadItem(id);
				}
			return v;
		}
		// __RESULT_PLAYER_DELETE: player cache removed, item caches made tombstones (set dropped, objects stay),
		// then the direct-connection deletes
		void DeleteCharacter(uint32_t pid)
		{
			player.erase(pid);
			for (uint32_t id : std::set<uint32_t>(ownerSet[pid]))
				DestroyItem(id);
			ownerSet.erase(pid);
			dbPlayer.erase(pid);
			DeleteByOwnerDirect(pid);
		}
	};

	const Item INV0{ 33, 1, 0, false };
	const Item INV5{ 33, 1, 5, false };
	const Item INV7{ 33, 1, 7, false };
	const Item SAFE2{ 33, 3, 2, false };

	World Fresh(bool legacy = false)
	{
		World w;
		w.legacy = legacy;
		w.dbPlayer[33] = 100;
		w.dbItem[9001] = INV0;
		w.Relog(33);	// online, loaded from the database
		return w;
	}

	// ---------------------------------------------------------------- pure state machine
	void TestStateMachine()
	{
		cf::State s(7, false);
		check(s.IsDurable() && !s.IsDirty(), "S1 loaded from the database: not dirty, durable");

		s.MarkDirty();
		check(!s.IsDurable(), "S2 local change: not durable");
		cf::Token t1 = s.Issue();
		check(!s.IsDirty() && !s.IsDurable() && t1.gen == 7 && t1.seq == 1, "S3 flush sent: dirty cleared, not durable while in flight, token {7,1}");
		check(s.OnResult(t1, true) && s.IsDurable(), "S4 normal SAVE APPLIED -> durable");

		s.MarkDirty();
		cf::Token t2 = s.Issue();
		check(s.OnResult(t2, false) && s.IsDirty() && !s.IsDurable(), "S5 SAVE failure -> dirty again, not durable");
		cf::Token t3 = s.Issue();
		check(s.OnResult(t3, true) && s.IsDurable(), "S6 retry -> APPLIED -> durable");

		s.MarkDirty();
		cf::Token t4 = s.Issue();
		s.MarkDirty();	// change while t4 is in flight
		check(s.OnResult(t4, true) && s.IsDirty() && !s.IsDurable(), "S7 local change while the result is pending: APPLIED does not clear it");

		cf::Token t5 = s.Issue();
		s.MarkDirty();
		cf::Token t6 = s.Issue();
		check(s.OnResult(t5, true) && !s.IsDurable() && s.Applied() == t5.seq, "S8 older APPLIED (N) with N+1 in flight: not durable");
		check(s.OnResult(t6, true) && s.IsDurable(), "S9 N+1 APPLIED: durable");

		s.MarkDirty();
		cf::Token t7 = s.Issue();
		s.MarkDirty();
		cf::Token t8 = s.Issue();
		s.OnResult(t7, false);
		check(s.OnResult(t8, true) && s.IsDirty() && !s.IsDurable(), "S10 older failure, newer flush APPLIED: one more write needed (failure may be AMBIGUOUS)");
		cf::Token t9 = s.Issue();
		check(s.OnResult(t9, true) && s.IsDurable(), "S11 the confirming write APPLIED: durable (not dirty forever)");

		const uint32_t issued = s.Issued(), applied = s.Applied();
		check(!s.OnResult(cf::Token{ 8, t9.seq }, false) && s.IsDurable() && s.Issued() == issued && s.Applied() == applied,
			"S12 generation mismatch: result refused, state unchanged");
		check(!s.OnResult(cf::Token{ 7, 0 }, false) && !s.OnResult(cf::Token{ 7, issued + 1 }, true) && s.IsDurable(),
			"S13 unknown flush number (0 or not yet issued): refused, state unchanged");

		s.MarkDirty();
		cf::Token ta = s.Issue();
		s.MarkDirty();
		cf::Token tb = s.Issue();
		s.OnResult(tb, true);
		s.OnResult(ta, true);	// out of order: a late older APPLIED
		check(s.IsDurable() && s.Applied() == tb.seq, "S14 late older APPLIED after the newer one: applied not lowered");
		s.MarkDirty();
		cf::Token tc = s.Issue();
		s.OnResult(tc, true);
		s.OnResult(ta, false);	// out of order: a late older failure
		check(!s.IsDurable() && s.IsDirty(), "S15 late older failure after the newer APPLIED: dirty (conservative re-write, not a loss)");
	}

	// ---------------------------------------------------------------- items: SAVE / DELETE / tombstone
	void TestItems()
	{
		{
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);
			w.Run();
			check(w.dbItem.at(9001) == INV5 && w.item.at(9001).st.IsDurable(), "I1 SAVE APPLIED: row written, cache durable");
		}
		for (Sql o : { Sql::APPLIED, Sql::PERMANENT, Sql::NOT_DELIVERED, Sql::AMBIGUOUS_NOT_EXECUTED })
		{
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);	// SAVE N
			w.DestroyItem(9001);	// DELETE N+1 (tombstone)
			w.outcomes = { o, Sql::APPLIED };
			w.Run();
			const ItemCache& c = w.item.at(9001);
			check(c.data.deleted && !w.dbItem.count(9001) && c.st.IsDurable() == Applied(o),
				std::string("I2 SAVE N (") + (o == Sql::APPLIED ? "APPLIED" : o == Sql::PERMANENT ? "PERMANENT" : o == Sql::NOT_DELIVERED ?
				"NOT_DELIVERED" : "AMBIGUOUS not executed") + ") -> DELETE N+1 APPLIED: tombstone kept, row gone, durable only if N applied");
			w.Timer();
			const bool resent = !w.queue.empty();
			const bool resentDelete = resent && w.queue.front().kind == Kind::ITEM_DELETE;
			w.Run();
			check(!resent || (resentDelete && !w.dbItem.count(9001)), "I3 a re-write after an old SAVE result is a DELETE, never a REPLACE");
			check(w.item.at(9001).data.deleted && w.item.at(9001).st.IsDurable() && !w.dbItem.count(9001), "I4 old SAVE result cannot revive the item");
		}
		{
			// SAVE N AMBIGUOUS, still running on the server; DELETE N+1 queued behind the same lock (probe B1/B2 order)
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);
			w.DestroyItem(9001);
			w.outcomes = { Sql::AMBIGUOUS_EXECUTED };
			w.Execute(1);	// N: AMBIGUOUS, not yet applied
			w.ApplyLate();	// the old server thread applies N after the lock is released ...
			w.Execute(1);	// ... and N+1 (same lock) runs after it
			w.Deliver();
			check(!w.dbItem.count(9001) && !w.item.at(9001).st.IsDurable(), "I5 AMBIGUOUS SAVE N applied late, DELETE N+1 APPLIED: row gone, not yet durable");
			w.Timer();
			check(!w.queue.empty() && w.queue.front().kind == Kind::ITEM_DELETE, "I6 confirming write after the AMBIGUOUS result is a DELETE");
			w.Run();
			check(w.item.at(9001).st.IsDurable() && !w.dbItem.count(9001), "I7 confirming DELETE APPLIED: durable, row gone");
		}
		{
			// Unverified ordering residual: the late AMBIGUOUS SAVE lands after the DELETE (not observed in the probe)
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);
			w.DestroyItem(9001);
			w.outcomes = { Sql::AMBIGUOUS_EXECUTED };
			w.Execute(2);
			w.Deliver();
			w.ApplyLate();	// revives the row on the server
			check(w.dbItem.count(9001) && !w.item.at(9001).st.IsDurable(), "I8 residual: late SAVE after the DELETE revives the row, cache still not durable");
			w.Timer();
			w.Run();
			check(!w.dbItem.count(9001) && w.item.at(9001).st.IsDurable(), "I9 the confirming DELETE removes it again before the tombstone may go");
		}
		{
			World w = Fresh();
			w.DestroyItem(9001);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			check(w.item.count(9001) && w.item.at(9001).data.deleted && w.item.at(9001).st.IsDirty() && w.dbItem.count(9001),
				"I10 DELETE failure: tombstone kept, dirty, row still there");
			w.Logout(33);
			w.LogoutTimer(33, true);
			w.outcomes = { Sql::PERMANENT };
			w.Run();
			w.LogoutTimer(33, false);
			check(w.item.count(9001) && w.item.at(9001).data.deleted, "I11 logout timer does not drop the failed tombstone");
			w.Timer();
			w.Run();
			w.LogoutTimer(33, false);
			check(!w.item.count(9001) && !w.dbItem.count(9001), "I12 DELETE retry APPLIED -> durable -> dropped, row gone");
		}
	}

	// ---------------------------------------------------------------- generations
	void TestGenerations()
	{
		World w = Fresh();
		const uint64_t g0 = w.item.at(9001).st.Gen();
		w.PutItem(9001, INV5);
		w.FlushItem(9001);	// token of generation g0 in flight
		w.MoveToSafebox(9001, SAFE2);	// object removed (authority to the uncached write)
		w.PutItem(9001, INV7);	// taken out again: new object, same id
		const uint64_t g1 = w.item.at(9001).st.Gen();
		w.outcomes = { Sql::PERMANENT };	// the old generation's SAVE fails
		w.Execute(2);
		w.Deliver();
		check(g1 != g0 && w.stale == 1, "G1 removed and re-created with the same item id: new generation, old result counted stale");
		check(w.item.at(9001).st.IsDirty() && w.item.at(9001).st.Issued() == 0, "G2 old failure neither touched nor re-issued the new object (still its own first change)");
		w.FlushItem(9001);
		w.Run();
		check(w.dbItem.at(9001) == INV7 && w.item.at(9001).st.IsDurable(), "G3 new generation's own SAVE APPLIED: durable, row is the new state");

		World v = Fresh();
		v.PutItem(9001, INV5);
		v.FlushItem(9001);
		v.MoveToSafebox(9001, SAFE2);
		v.PutItem(9001, INV7);
		v.Run();	// old SAVE APPLIED arrives for the new object
		check(v.stale == 1 && !v.item.at(9001).st.IsDurable(), "G4 old generation's APPLIED does not make the new object durable");

		// Same flush number on both generations: only the generation tells the results apart
		for (Sql o : { Sql::APPLIED, Sql::PERMANENT })
		{
			World u = Fresh();
			u.PutItem(9001, INV5);
			u.FlushItem(9001);	// old generation, seq 1
			u.MoveToSafebox(9001, SAFE2);
			u.PutItem(9001, INV7);
			u.FlushItem(9001);	// new generation, also seq 1, still in flight
			u.outcomes = { o };
			u.Execute(1);	// only the old generation's result
			u.Deliver();
			const ItemCache& c = u.item.at(9001);
			check(u.stale == 1 && !c.st.IsDurable() && !c.st.IsDirty() && c.st.Applied() == 0,
				std::string("G") + (o == Sql::APPLIED ? "5" : "6") + " old generation's " + (o == Sql::APPLIED ? "APPLIED" : "failure") +
				" with the same flush number: stale; the new object's own write is still in flight");
			u.Run();
			check(u.item.at(9001).st.IsDurable() && u.dbItem.at(9001) == INV7, std::string("G") + (o == Sql::APPLIED ? "5" : "6") + " new generation durable only on its own result");
		}
	}

	// ---------------------------------------------------------------- player logout / relog
	void TestPlayer()
	{
		{
			// pre-2b (RB-23 BEFORE): final writes fail after logout, the drop flushes nothing, relog reads the old state
			World w = Fresh(true);
			w.PutPlayer(33, 250);
			w.PutItem(9001, INV5);
			w.Logout(33);
			w.outcomes = { Sql::PERMANENT, Sql::PERMANENT };
			w.LogoutTimer(33, true);
			w.Run();
			World::Seen v = w.Relog(33);
			check(!v.fromCache && v.x == 100 && v.items.at(9001) == INV0, "P1 before the fix: failed final writes, cache dropped, relog returns the old position and slot (RB-23 BEFORE)");
		}
		{
			World w = Fresh();
			w.PutPlayer(33, 250);
			w.PutItem(9001, INV5);
			w.Logout(33);
			w.outcomes = { Sql::PERMANENT, Sql::PERMANENT };
			w.LogoutTimer(33, true);
			w.Run();
			w.LogoutTimer(33, false);
			check(w.player.count(33) && w.item.count(9001) && w.loggedOut.count(33), "P2 failed final writes: player and item caches kept, still logged out");
			w.Timer();
			w.Run();
			w.LogoutTimer(33, false);
			check(!w.player.count(33) && !w.item.count(9001) && w.dbPlayer.at(33) == 250 && w.dbItem.at(9001) == INV5,
				"P3 logout durability: retry APPLIED, then dropped; database holds the new state");
			World::Seen v = w.Relog(33);
			check(!v.fromCache && v.x == 250 && v.items.at(9001) == INV5, "P4 relog after the drop reads the new state");
		}
		{
			World w = Fresh();
			w.PutPlayer(33, 250);
			w.PutItem(9001, INV5);
			w.Logout(33);
			w.outcomes = { Sql::PERMANENT, Sql::PERMANENT };
			w.LogoutTimer(33, true);
			w.Run();
			World::Seen v = w.Relog(33);
			check(v.fromCache && v.x == 250 && v.items.at(9001) == INV5 && !w.loggedOut.count(33), "P5 relog before durability: cache kept and used (new state), drop cancelled");
			check(w.player.at(33).st.IsDirty() && w.item.at(9001).st.IsDirty(), "P6 the cache stays dirty: the online timer writes it again");
		}
		{
			World w = Fresh();
			w.PutPlayer(33, 250);
			w.Logout(33);
			w.LogoutTimer(33, true);
			int n = 0;
			for (; n < 50; ++n)
			{
				w.outcomes = { Sql::PERMANENT };
				w.Run();
				w.LogoutTimer(33, false);
				w.Timer();
			}
			check(w.player.count(33) && w.player.at(33).x == 250 && w.player.at(33).st.Issued() == 51, "P7 PERMANENT: 51 writes refused, cache kept with its data, never discarded");
			w.queue.clear();
		}
		for (Sql o : { Sql::NOT_DELIVERED, Sql::AMBIGUOUS_NOT_EXECUTED, Sql::AMBIGUOUS_EXECUTED })
		{
			World w = Fresh();
			w.PutPlayer(33, 250);
			w.Logout(33);
			w.outcomes = { o };
			w.LogoutTimer(33, true);
			w.Execute(1);
			w.ApplyLate();
			w.Deliver();
			w.LogoutTimer(33, false);
			const std::string name = o == Sql::NOT_DELIVERED ? "NOT_DELIVERED" : o == Sql::AMBIGUOUS_EXECUTED ? "AMBIGUOUS (executed)" : "AMBIGUOUS (not executed)";
			check(w.player.count(33) && w.player.at(33).st.IsDirty(), "P8 " + name + ": not durable, cache kept, dirty");
			w.Timer();
			w.Run();
			w.LogoutTimer(33, false);
			check(!w.player.count(33) && w.dbPlayer.at(33) == 250, "P9 " + name + ": retry APPLIED -> dropped, database has the new state");
		}
	}

	// ---------------------------------------------------------------- character delete / safebox boundary
	void TestDeleteAndSafebox()
	{
		{
			World w = Fresh();
			w.PutPlayer(33, 250);
			w.FlushPlayer(33);	// player UPDATE pending
			w.PutItem(9001, INV5);
			w.FlushItem(9001);	// item SAVE N pending (REPLACE)
			w.DeleteCharacter(33);	// player cache removed, tombstone DELETE N+1, direct DELETE by owner at once
			check(!w.dbItem.count(9001) && w.item.count(9001) && w.item.at(9001).data.deleted, "D1 character delete: direct delete ran first, item cache is a tombstone");
			w.Run();	// pending REPLACE re-creates the row on the main connection, the tombstone DELETE removes it
			check(!w.dbItem.count(9001) && !w.dbPlayer.count(33), "D2 pending SAVE after the direct delete is undone by the tombstone DELETE; UPDATE created no player row");
			check(w.stale == 1, "D3 the removed player cache's result is stale and ignored");
			check(w.item.at(9001).st.IsDurable(), "D4 tombstone durable once its DELETE is applied");
		}
		{
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);
			w.DeleteCharacter(33);
			w.outcomes = { Sql::APPLIED, Sql::PERMANENT };	// REPLACE applied, tombstone DELETE fails
			w.Run();
			check(w.dbItem.count(9001) && w.item.count(9001) && w.item.at(9001).st.IsDirty(), "D5 tombstone DELETE fails: row left, tombstone kept and dirty (no set: retried by the item timer)");
			w.Timer();
			w.Run();
			check(!w.dbItem.count(9001) && w.item.at(9001).st.IsDurable(), "D6 tombstone DELETE retry APPLIED: row gone");
		}
		{
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);	// cached SAVE N in flight
			w.MoveToSafebox(9001, SAFE2);
			w.outcomes = { Sql::PERMANENT, Sql::APPLIED };
			w.Run();
			check(!w.item.count(9001) && w.dbItem.at(9001) == SAFE2 && w.stale == 1, "B1 safebox/mall move: cache object removed, its failed SAVE ignored, the later uncached REPLACE wins (FIFO)");
		}
		{
			World w = Fresh();
			w.PutItem(9001, INV5);
			w.FlushItem(9001);
			w.MoveToSafebox(9001, SAFE2);
			w.outcomes = { Sql::APPLIED, Sql::PERMANENT };
			w.Run();
			w.Timer();
			check(!w.item.count(9001) && w.queue.empty() && w.dbItem.at(9001) == INV5,
				"B2 boundary: if the uncached safebox REPLACE fails, no cache state exists to retry it (S5, outside 2b-1)");
		}
	}

	// ---------------------------------------------------------------- retry pending (step 1b)
	void TestRetryPending()
	{
		cf::State s(9, false);
		check(!s.RetryPending(), "R1 loaded: no retry pending");

		s.MarkDirty();
		cf::Token t1 = s.Issue();
		s.OnResult(t1, false);
		check(s.RetryPending() && s.IsDirty(), "R2 failure after a clean send: retry pending (dirty)");
		s.MarkDirty();
		check(!s.RetryPending() && s.IsDirty(), "R3 local change clears it: the change keeps the normal pace");

		cf::Token t2 = s.Issue();
		check(!s.RetryPending() && !s.IsDirty(), "R4 a send clears it");
		s.MarkDirty();	// change while t2 is in flight
		s.OnResult(t2, false);
		check(!s.RetryPending() && s.IsDirty(), "R5 failure while a local change is pending: not a bare retry (normal pace)");

		cf::Token t3 = s.Issue();
		cf::Token t4 = (s.MarkDirty(), s.Issue());
		s.OnResult(t3, false);
		check(s.RetryPending(), "R6 older failure with the newer write in flight: retry pending");
		s.OnResult(t4, true);
		check(s.RetryPending() && !s.IsDurable(), "R7 newer APPLIED does not end it: the confirming write is still due, on the interval");
		s.OnResult(t4, false);
		check(s.RetryPending(), "R8 a further failure keeps it");

		const bool before = s.RetryPending();
		s.OnResult(cf::Token{ 10, t4.seq }, true);
		s.OnResult(cf::Token{ 9, s.Issued() + 1 }, false);
		check(s.RetryPending() == before && s.IsDirty(), "R9 stale or unknown results do not touch it");

		cf::Token t5 = s.Issue();
		s.OnResult(t5, true);
		check(!s.RetryPending() && s.IsDurable(), "R10 retry sent and APPLIED: durable, nothing pending");
		check(cf::State(11, true).RetryPending() == false, "R11 new dirty object (first change): not a retry");
	}

	// ---------------------------------------------------------------- pacing on db's existing timers (step 1b)
	// The rules of common/cache.h, second by second: CheckTimeout = no update for expire seconds, CheckFlushTimeout =
	// dirty and the last flush older than expire. UpdatePlayerCache runs every second: CheckTimeout -> Flush (and
	// UpdateItemCacheSet flushes the player's items), else CheckFlushTimeout -> Flush. The gate: on the paths that run
	// every pass, a bare retry is flushed only when CheckFlushTimeout holds.
	struct Paced
	{
		cf::State st{ 1, false };
		long lastUpdate = 0, lastFlush = 0;
		long expire;
		std::deque<cf::Token> inFlight;
		std::deque<long> sendTimes;
		explicit Paced(long e) : expire(e) {}

		void Put(long now) { st.MarkDirty(); lastUpdate = now; }
		bool CheckTimeout(long now) const { return now - lastUpdate > expire; }
		bool CheckFlushTimeout(long now) const { return st.IsDirty() && now - lastFlush > expire; }
		void Flush(long now)
		{
			if (!st.IsDirty())
				return;
			inFlight.push_back(st.Issue());
			lastFlush = now;
			sendTimes.push_back(now);
		}
		// one UpdatePlayerCache pass; results of the previous second have arrived
		void Results(bool bApplied)
		{
			while (!inFlight.empty())
			{
				st.OnResult(inFlight.front(), bApplied);
				inFlight.pop_front();
			}
		}
		// bGetResets: db's branch also calls c->Get(), which sets the update time (UpdateItemCacheSet(c->Get()->id)), so
		// CheckTimeout is false again for an interval; without it the branch would run every pass
		void Pass(long now, bool gated, bool bApplied, bool bGetResets = false)
		{
			Results(bApplied);
			if (CheckTimeout(now))
			{
				if (!gated || !st.RetryPending() || CheckFlushTimeout(now))
					Flush(now);
				if (bGetResets)
					lastUpdate = now;
			}
			else if (CheckFlushTimeout(now))
				Flush(now);
		}
	};

	void TestPacing()
	{
		const long kPlayer = 420, kItem = 300;	// db defaults: g_iPlayerCacheFlushSeconds, g_iItemCacheFlushSeconds
		for (long e : { kPlayer, kItem })
		{
			const std::string tag = e == kPlayer ? "player 420 s" : "item 300 s";
			// Logged out at t=0 with one change; every write is refused (PERMANENT); 1800 s observed
			Paced ungated(e), gated(e);
			for (Paced* p : { &ungated, &gated })
				p->Put(0);
			for (long t = 1; t <= 1800; ++t)
			{
				ungated.Pass(t, false, false);
				gated.Pass(t, true, false);
			}
			check(ungated.sendTimes.size() > 1000, "T1 " + tag + ": a CheckTimeout path that stays true re-writes an idle failed cache every pass without the gate (" +
				std::to_string(ungated.sendTimes.size()) + " writes in 1800 s)");

			// db's actual branch: c->Get() resets the update time there, so even ungated it is paced; the gate keeps the
			// pacing when that side effect is gone (T1) and changes nothing while it is there
			Paced realUngated(e), realGated(e);
			for (Paced* p : { &realUngated, &realGated })
				p->Put(0);
			for (long t = 1; t <= 1800; ++t)
			{
				realUngated.Pass(t, false, false, true);
				realGated.Pass(t, true, false, true);
			}
			bool realSpaced = true;
			for (size_t i = 1; i < realGated.sendTimes.size(); ++i)
				realSpaced = realSpaced && realGated.sendTimes[i] - realGated.sendTimes[i - 1] > e;
			check(realUngated.sendTimes.size() <= static_cast<size_t>(1800 / e + 1) && realSpaced && realGated.sendTimes.size() >= 2,
				"T8 " + tag + ": with db's update-time reset retries are paced with or without the gate (" +
				std::to_string(realUngated.sendTimes.size()) + " / " + std::to_string(realGated.sendTimes.size()) + " writes)");
			bool spaced = true;
			for (size_t i = 1; i < gated.sendTimes.size(); ++i)
				spaced = spaced && gated.sendTimes[i] - gated.sendTimes[i - 1] > e;
			check(spaced && gated.sendTimes.size() <= static_cast<size_t>(1800 / e + 1) && gated.sendTimes.size() >= 2,
				"T2 " + tag + ": with the gate retries are spaced by more than the flush interval (" + std::to_string(gated.sendTimes.size()) + " writes)");
			check(gated.st.IsDirty() && gated.st.RetryPending() && !gated.st.IsDurable(), "T3 " + tag + ": still kept, still a retry (PERMANENT never discards)");

			// Success path: the same schedule of local changes, every write APPLIED -> identical send times
			Paced a(e), b(e);
			const long changes[] = { 5, 30, 31, 200, 640, 641, 900, 1500 };
			size_t ci = 0;
			for (long t = 1; t <= 2400; ++t)
			{
				if (ci < sizeof(changes) / sizeof(changes[0]) && changes[ci] == t)
				{
					a.Put(t);
					b.Put(t);
					++ci;
				}
				a.Pass(t, false, true);
				b.Pass(t, true, true);
			}
			check(a.sendTimes == b.sendTimes && !a.sendTimes.empty() && b.st.IsDurable(),
				"T4 " + tag + ": success path unchanged by the gate (same " + std::to_string(a.sendTimes.size()) + " send times)");

			// A failure followed by a local change: the change is written at the pace of a cache that never failed
			Paced ref(e), d(e);
			for (Paced* p : { &ref, &d })
				p->Put(0);
			bool failed = false;
			for (long t = 1; t <= 2000; ++t)
			{
				if (t == e + 10)
				{
					ref.Put(t);
					d.Put(t);
				}
				const bool dOk = failed || d.inFlight.empty();	// only d's first write fails
				if (!d.inFlight.empty())
					failed = true;
				ref.Pass(t, true, true);
				d.Pass(t, true, dOk);
			}
			check(ref.sendTimes == d.sendTimes && d.st.IsDurable(), "T5 " + tag + ": a local change after a failure is sent when a never-failed cache would send it (" +
				std::to_string(d.sendTimes.size()) + " sends, " + std::to_string(d.sendTimes.empty() ? 0 : d.sendTimes.back()) + " s last)");
		}

		// Items flushed through UpdateItemCacheSet: every pass while their owner's player cache is idle (CheckTimeout),
		// besides UpdateItemCache's own CheckFlushTimeout. Here an idle owner from t=0.
		{
			// success path: an item changed shortly after its own flush is written by the set path at once, gate or not
			Paced ungated(kItem), gated(kItem);
			for (long t = 1; t <= 1200; ++t)
			{
				for (Paced* p : { &ungated, &gated })
				{
					if (t == 10 || t == 320 || t == 700)
						p->Put(t);
					p->Results(true);
					const bool g = p == &gated;
					if (!g || !p->st.RetryPending() || p->CheckFlushTimeout(t))	// UpdateItemCacheSet (owner idle)
						p->Flush(t);
					if (p->CheckFlushTimeout(t))	// UpdateItemCache
						p->Flush(t);
				}
			}
			check(ungated.sendTimes == gated.sendTimes && gated.sendTimes.size() == 3 && gated.sendTimes[1] == 320,
				"T6 item set path, success: same send times with the gate (changes written in the same pass: " +
				std::to_string(gated.sendTimes.size()) + " sends)");
		}
		{
			// failure: every write refused; the set path runs every pass
			Paced ungated(kItem), gated(kItem);
			for (Paced* p : { &ungated, &gated })
				p->Put(1);
			for (long t = 1; t <= 1800; ++t)
			{
				for (Paced* p : { &ungated, &gated })
				{
					p->Results(false);
					const bool g = p == &gated;
					if (!g || !p->st.RetryPending() || p->CheckFlushTimeout(t))
						p->Flush(t);
					if (p->CheckFlushTimeout(t))
						p->Flush(t);
				}
			}
			bool spaced = true;
			for (size_t i = 1; i < gated.sendTimes.size(); ++i)
				spaced = spaced && gated.sendTimes[i] - gated.sendTimes[i - 1] > kItem;
			check(ungated.sendTimes.size() > 800 && spaced && gated.sendTimes.size() <= static_cast<size_t>(1800 / kItem + 1),
				"T7 item set path, failure: without the gate " + std::to_string(ungated.sendTimes.size()) + " writes, with it " +
				std::to_string(gated.sendTimes.size()) + " spaced by the item interval");
		}
	}
}

namespace
{
	// ---------------------------------------------------------------- last write failed (telemetry, cache_write_failed)
	void TestLastWriteFailed()
	{
		cf::State s(12, false);
		check(!s.LastWriteFailed(), "L1 loaded: no failed write");

		s.MarkDirty();
		cf::Token t1 = s.Issue();
		s.OnResult(t1, false);
		check(s.LastWriteFailed(), "L2 failure: last write failed");
		s.MarkDirty();
		check(s.LastWriteFailed(), "L3 a local change does not clear it (the database still lacks the state)");
		cf::Token t2 = s.Issue();
		check(s.LastWriteFailed(), "L4 a send does not clear it (no result yet)");
		s.OnResult(t2, true);
		check(!s.LastWriteFailed(), "L5 the newer write APPLIED clears it");

		s.MarkDirty();
		cf::Token t3 = s.Issue();
		s.MarkDirty();
		cf::Token t4 = s.Issue();
		s.OnResult(t4, true);
		s.OnResult(t3, false);	// late older failure
		check(!s.LastWriteFailed() && s.IsDirty(), "L6 a late older failure after the newer APPLIED: not 'last write failed' (still re-written)");

		s.MarkDirty();
		cf::Token t5 = s.Issue();
		s.MarkDirty();
		cf::Token t6 = s.Issue();
		s.OnResult(t6, false);
		s.OnResult(t5, true);	// late older APPLIED
		check(s.LastWriteFailed(), "L7 a late older APPLIED after the newer failure does not clear it");

		s.OnResult(cf::Token{ 13, t6.seq }, true);
		s.OnResult(cf::Token{ 12, s.Issued() + 1 }, true);
		check(s.LastWriteFailed(), "L8 stale or unknown results do not touch it");

		// Over a long mixed sequence a durable object never reports a failed last write
		cf::State d(14, true);
		bool invariant = true;
		for (int i = 0; i < 200; ++i)
		{
			if (i % 3 == 0)
				d.MarkDirty();
			if (d.IsDirty())
			{
				cf::Token t = d.Issue();
				d.OnResult(t, (i % 5) != 1);
			}
			invariant = invariant && !(d.IsDurable() && d.LastWriteFailed());
		}
		check(invariant, "L9 durable implies no failed last write (200 mixed steps)");
	}

	int FailedWrites(const World& w)
	{
		int n = 0;
		for (const auto& kv : w.player)
			n += kv.second.st.LastWriteFailed() ? 1 : 0;
		for (const auto& kv : w.item)
			n += kv.second.st.LastWriteFailed() ? 1 : 0;
		return n;
	}

	// The RB-23 AFTER reconnect: the logout entry is re-armed and then removed by the load, the caches stay failed
	void TestFailedWriteTelemetry()
	{
		World w = Fresh();
		w.PutPlayer(33, 250);
		w.PutItem(9001, INV5);
		w.Logout(33);
		w.outcomes = { Sql::PERMANENT, Sql::PERMANENT };
		w.LogoutTimer(33, true);
		w.Run();
		check(FailedWrites(w) == 2 && w.loggedOut.count(33), "W1 logged out, both writes failed: 2 caches with a failed write");

		World::Seen v = w.Relog(33);	// the load removes the logout entry
		check(v.fromCache && !w.loggedOut.count(33) && FailedWrites(w) == 2,
			"W2 relog from the kept caches: no logout entry any more, still 2 failed caches (what a logout-based count missed)");

		w.PutPlayer(33, 260);	// online change
		check(FailedWrites(w) == 2, "W3 an online change does not hide the failure");

		w.outcomes = { Sql::APPLIED, Sql::PERMANENT };	// Timer sends the player first: it applies, the item retry fails again
		w.Timer();
		w.Run();
		check(FailedWrites(w) == 1, "W4 player write applied, item refused again: 1");
		w.Timer();
		w.Run();
		check(FailedWrites(w) == 0 && w.dbPlayer.at(33) == 260 && w.dbItem.at(9001) == INV5, "W5 everything applied: 0, database current");

		World d = Fresh();
		d.PutPlayer(33, 250);
		d.PutItem(9001, INV5);
		d.FlushPlayer(33);
		d.FlushItem(9001);
		d.outcomes = { Sql::PERMANENT, Sql::PERMANENT };
		d.Run();
		d.DeleteCharacter(33);	// player cache removed by force, item becomes a tombstone (DELETE in flight)
		check(FailedWrites(d) == 1, "W6 character delete: the removed player cache no longer counts, the tombstone keeps its failed write until its DELETE applies");
		d.Run();
		check(FailedWrites(d) == 0, "W7 tombstone DELETE applied: 0");
	}
}

int main()
{
	TestLastWriteFailed();
	TestFailedWriteTelemetry();
	TestRetryPending();
	TestPacing();
	TestStateMachine();
	TestItems();
	TestGenerations();
	TestPlayer();
	TestDeleteAndSafebox();
	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
