// TEST TOOL ONLY (no runtime code). A-50 frame checks on the game -> db stream: server-src/src/db/GDFrame.h and the
// table db/GDFrameRules.h, run as is. (1) the decisions; (2) the table against the struct every game sender puts in the
// frame (inventory of game/* DBPacket calls, 2026-10-19); (3) a model of db's ProcessPackets loop (same order: peek the
// header, check it, wait for the body, process) fed with byte streams: normal BOOT/SETUP starts, the RB-30 stream (a
// header left without its body in front of SETUP), a huge length, unknown headers. The loop before A-50 (frame by the
// header size only) is modelled too and must reproduce the RB-30 state.
//
//   c++ -std=c++20 -I server-src/src -o test-gd-frame tools/db/test-gd-frame.cpp && ./test-gd-frame
// db/stdafx.h order: the libthecore types first, then common/tables.h (through GDFrameRules.h)
#include <cstdint>
#include <cstring>
#include <ctime>
#include "libthecore/typedef.h"
#include "db/GDFrameRules.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace gf = gd_frame;

namespace
{
	int g_pass = 0, g_fail = 0;

	void check(bool ok, const std::string & what)
	{
		(ok ? g_pass : g_fail)++;
		if (!ok || getenv("VERBOSE"))
			printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
	}

	// ---- byte streams as the game writes them: header(2) handle(4) size(4) body ----
	typedef std::vector<unsigned char> TBytes;

	void Put(TBytes & b, const void * p, size_t n) { const unsigned char * c = (const unsigned char *) p; b.insert(b.end(), c, c + n); }
	void Frame(TBytes & b, uint16_t h, uint32_t handle, const void * body, uint32_t n) { Put(b, &h, 2); Put(b, &handle, 4); Put(b, &n, 4); if (n) Put(b, body, n); }
	void HeaderOnly(TBytes & b, uint16_t h, uint32_t n) { uint32_t handle = 0; Put(b, &h, 2); Put(b, &handle, 4); Put(b, &n, 4); }

	TBytes SetupBody(bool bAuth, uint32_t uiLogins)
	{
		TPacketGDSetup p;
		memset(&p, 0, sizeof(p));
		strncpy(p.szPublicIP, "10.0.0.1", sizeof(p.szPublicIP) - 1);
		p.bChannel = 1; p.wListenPort = 11013; p.wP2PPort = 12013;
		p.dwLoginCount = uiLogins;
		p.bAuthServer = bAuth ? 1 : 0;
		TBytes b;
		Put(b, &p, sizeof(p));
		for (uint32_t i = 0; i < uiLogins && !bAuth; ++i)
		{
			TPacketLoginOnSetup l;
			memset(&l, 0, sizeof(l));
			l.dwID = 4 + i;
			strncpy(l.szLogin, "pr2b", sizeof(l.szLogin) - 1);
			Put(b, &l, sizeof(l));
		}
		return b;
	}

	// ---- model of db ProcessPackets: returns false when the peer is closed ----
	struct Peer
	{
		TBytes in;
		bool bSetupDone = false;
		std::vector<uint16_t> processed;	// headers handed to a handler, in order
		std::vector<uint32_t> lengths;
		int iRejects = 0;
		gf::EVerdict eLast = gf::VERDICT_OK;
	};

	bool Process(Peer & peer)
	{
		size_t i = 0;
		for (;;)
		{
			if (peer.in.size() < i + 10)
				break;
			uint16_t h; uint32_t len;
			memcpy(&h, &peer.in[i], 2);
			memcpy(&len, &peer.in[i + 6], 4);
			const bool bReady = static_cast<uint64_t>(i) + 10 + len <= peer.in.size();

			gf::Rule rule;
			const bool bKnown = gf::FindRule(h, rule);
			gf::EVerdict v = gf::CheckHeader(bKnown ? &rule : nullptr, h == GD::BOOT, h == GD::SETUP, peer.bSetupDone, len);
			if (v == gf::VERDICT_OK && bReady && h == GD::SETUP)
			{
				TPacketGDSetup s;
				memcpy(&s, &peer.in[i + 10], sizeof(s));
				v = gf::CheckSetupBody(rule, len, s.bAuthServer != 0, s.dwLoginCount);
			}
			if (v != gf::VERDICT_OK)
			{
				++peer.iRejects;
				peer.eLast = v;
				return false;
			}
			if (!bReady)
				break;
			peer.processed.push_back(h);
			peer.lengths.push_back(len);
			if (h == GD::SETUP)
				peer.bSetupDone = true;
			i += 10 + len;
		}
		peer.in.erase(peer.in.begin(), peer.in.begin() + i);
		return true;
	}

	// The loop before A-50: frames by the header size only
	std::vector<uint16_t> LegacyProcess(TBytes & in, uint32_t & uiWaitingFor)
	{
		std::vector<uint16_t> out;
		size_t i = 0;
		uiWaitingFor = 0;
		for (;;)
		{
			if (in.size() < i + 10)
				break;
			uint16_t h; uint32_t len;
			memcpy(&h, &in[i], 2);
			memcpy(&len, &in[i + 6], 4);
			if (static_cast<uint64_t>(i) + 10 + len > in.size())
			{
				uiWaitingFor = 10 + len;
				break;
			}
			out.push_back(h);
			i += 10 + len;
		}
		in.erase(in.begin(), in.begin() + i);
		return out;
	}

	uint32_t Exact(uint16_t h) { gf::Rule r; return gf::FindRule(h, r) && r.eKind == gf::KIND_EXACT ? r.uiSize : 0xFFFFFFFFu; }

	// ---- model of the game's db connection (game/desc_client.cpp, desc.cpp, desc_manager.cpp, main.cpp) ----
	// bNew: A-50 behaviour (one call per frame; buffers emptied on PHASE_DBCLIENT); otherwise the code before it.
	struct GameLink
	{
		bool bNew = true;
		bool bConnected = false;
		bool bBooted = false;			// static bSentBoot
		TBytes out;
		uint32_t uiDropped = 0;

		void DBPacket(uint16_t h, const void * body, uint32_t n)	// CLIENT_DESC::DBPacket
		{
			if (!bConnected) { ++uiDropped; return; }
			Frame(out, h, 0, body, n);
		}
		void SplitWrite(uint16_t h, const void * body, uint32_t n)	// the 9 call sites (QUEST_SAVE, ITEM_SAVE, ...)
		{
			if (bNew) { DBPacket(h, body, n); return; }
			HeaderOnly(out, h, n);						// DBPacketHeader: no connection check
			if (bConnected) Put(out, body, n);			// Packet: returns while not connected
		}
		void Drop()		// EOF -> PHASE_CLOSE -> DestroyClosed -> Reset (buffer emptied) -> Connect fails -> CONNECTING
		{
			out.clear();
			bConnected = false;
		}
		void Connect(const TBytes & setup)	// Connect succeeds -> SetPhase(PHASE_DBCLIENT)
		{
			bConnected = true;
			if (bNew) out.clear();						// DiscardBeforeDBSetup
			if (!bBooted) { TPacketGDBoot b; memset(&b, 0, sizeof(b)); Frame(out, GD::BOOT, 0, &b, sizeof(b)); bBooted = true; }
			Frame(out, GD::SETUP, 0, setup.data(), (uint32_t) setup.size());
		}
	};

	// One run: start, traffic, db goes away, a quest save, an item destroy and a count during the outage, db back, traffic
	TBytes Outage(bool bNewGame, uint32_t & uiDropped)
	{
		GameLink g; g.bNew = bNewGame;
		TBytes s = SetupBody(false, 1);
		TPlayerCountPacket pc; memset(&pc, 0, sizeof(pc));
		TQuestTable aq[8]; memset(aq, 0, sizeof(aq));
		const uint32_t adw[2] = { 1, 9 };

		g.Connect(s);
		g.DBPacket(GD::PLAYER_COUNT, &pc, sizeof(pc));
		g.out.clear();						// sent to the old db
		g.Drop();
		g.SplitWrite(GD::QUEST_SAVE, aq, sizeof(aq));
		g.SplitWrite(GD::ITEM_DESTROY, adw, sizeof(adw));
		g.DBPacket(GD::PLAYER_COUNT, &pc, sizeof(pc));
		g.Connect(s);						// the new db's connection: what it receives first
		g.DBPacket(GD::PLAYER_COUNT, &pc, sizeof(pc));
		uiDropped = g.uiDropped;
		return g.out;
	}
}

int main()
{
	// ---- V: decisions ----
	const gf::Rule kExact8{ gf::KIND_EXACT, 8, 0 }, kExact0{ gf::KIND_EXACT, 0, 0 }, kMul{ gf::KIND_MULTIPLE, 53, 0 },
		kSetup{ gf::KIND_SETUP, 100, 40 }, kAny{ gf::KIND_ANY, 0, 0 };
	check(gf::CheckHeader(nullptr, false, false, true, 8) == gf::VERDICT_UNKNOWN_HEADER, "V1 unknown header rejected");
	check(gf::CheckHeader(&kExact8, false, false, false, 8) == gf::VERDICT_BEFORE_SETUP, "V2 any other header before SETUP rejected");
	check(gf::CheckHeader(&kExact8, true, false, false, 8) == gf::VERDICT_OK, "V3 BOOT before SETUP accepted");
	check(gf::CheckHeader(&kSetup, false, true, false, 180) == gf::VERDICT_OK, "V4 SETUP before SETUP accepted (fixed + 2 logins)");
	check(gf::CheckHeader(&kExact8, true, false, true, 8) == gf::VERDICT_AFTER_SETUP, "V5 BOOT after SETUP rejected");
	check(gf::CheckHeader(&kSetup, false, true, true, 100) == gf::VERDICT_AFTER_SETUP, "V6 second SETUP rejected");
	check(gf::CheckHeader(&kExact8, false, false, true, 8) == gf::VERDICT_OK && gf::CheckHeader(&kExact8, false, false, true, 7) == gf::VERDICT_SIZE
			&& gf::CheckHeader(&kExact8, false, false, true, 9) == gf::VERDICT_SIZE, "V7 exact size: only that size");
	check(gf::CheckHeader(&kExact0, false, false, true, 0) == gf::VERDICT_OK && gf::CheckHeader(&kExact0, false, false, true, 1) == gf::VERDICT_SIZE, "V8 no-body frame: only 0");
	check(gf::CheckHeader(&kMul, false, false, true, 53) == gf::VERDICT_OK && gf::CheckHeader(&kMul, false, false, true, 849) == gf::VERDICT_SIZE
			&& gf::CheckHeader(&kMul, false, false, true, 0) == gf::VERDICT_SIZE && gf::CheckHeader(&kMul, false, false, true, 530) == gf::VERDICT_OK,
			"V9 multiple: whole elements, at least one");
	check(gf::CheckHeader(&kMul, false, false, true, gf::MAX_VARIABLE_BODY + 53) == gf::VERDICT_TOO_LARGE, "V10 multiple above the cap rejected");
	check(gf::CheckHeader(&kSetup, false, true, false, 99) == gf::VERDICT_SIZE && gf::CheckHeader(&kSetup, false, true, false, 101) == gf::VERDICT_SIZE
			&& gf::CheckHeader(&kSetup, false, true, false, 0xFFFFFFF0u) == gf::VERDICT_TOO_LARGE, "V11 SETUP layout and cap");
	check(gf::CheckSetupBody(kSetup, 180, false, 2) == gf::VERDICT_OK && gf::CheckSetupBody(kSetup, 180, false, 3) == gf::VERDICT_SETUP_BODY
			&& gf::CheckSetupBody(kSetup, 180, false, 0xFFFFFFFFu) == gf::VERDICT_SETUP_BODY, "V12 SETUP body matches its login count (no overflow)");
	check(gf::CheckSetupBody(kSetup, 100, true, 7) == gf::VERDICT_OK && gf::CheckSetupBody(kSetup, 140, true, 1) == gf::VERDICT_SETUP_BODY,
			"V13 auth SETUP: fixed part only, its count is not read");
	check(gf::CheckHeader(&kAny, false, false, true, 12345) == gf::VERDICT_OK && gf::CheckHeader(&kAny, false, false, true, gf::MAX_VARIABLE_BODY + 1) == gf::VERDICT_TOO_LARGE,
			"V14 no size rule: still capped");

	// ---- T: the table against the struct each game sender puts in the frame (game/*, 2026-10-19) ----
	struct { uint16_t h; uint32_t uiSender; const char * pszWhere; } aSenders[] = {
		{ GD::ADD_AFFECT, sizeof(TPacketGDAddAffect), "char_affect.cpp:369,625" },
		{ GD::AUTH_LOGIN, sizeof(TPacketGDAuthLogin), "db.cpp:215" },
		{ GD::BLOCK_CHAT, sizeof(TPacketBlockChat), "cmd_gm.cpp:2671,2742" },
		{ GD::BOOT, sizeof(TPacketGDBoot), "desc_client.cpp:164" },
		{ GD::BREAK_MARRIAGE, 2 * sizeof(int), "cmd_gm.cpp:3484 (tTwoPID: int, int)" },
		{ GD::CHANGE_NAME, sizeof(TPacketGDChangeName), "input_login.cpp:171" },
		{ GD::CREATE_OBJECT, sizeof(TPacketGDCreateObject), "building.cpp:578" },
		{ GD::DC, sizeof(TPacketDC), "input.cpp:395" },
		{ GD::DELETE_AWARDID, sizeof(TPacketDeleteAwardID), "input.cpp:347" },
		{ GD::DELETE_OBJECT, sizeof(uint32_t), "building.cpp:590,605" },
		{ GD::EMPIRE_SELECT, sizeof(TEmpireSelectPacket), "input_login.cpp:832" },
		{ GD::FLUSH_CACHE, sizeof(uint32_t), "cmd_gm.cpp:3655, shopEx.cpp:224" },
		{ GD::GUILD_ADD_MEMBER, sizeof(TPacketGDGuildAddMember), "guild.cpp:173" },
		{ GD::GUILD_CHANGE_GRADE, sizeof(TPacketGuild), "guild.cpp:815" },
		{ GD::GUILD_CHANGE_LADDER_POINT, sizeof(TPacketGuildLadderPoint), "guild_war.cpp:746" },
		{ GD::GUILD_CHANGE_MEMBER_DATA, sizeof(TPacketGuildChangeMemberData), "guild.cpp:1001,1217,1639" },
		{ GD::GUILD_CREATE, sizeof(uint32_t), "guild.cpp:107" },
		{ GD::GUILD_DEPOSIT_MONEY, sizeof(TPacketGDGuildMoney), "guild.cpp:1863" },
		{ GD::GUILD_DISBAND, sizeof(TPacketGuild), "guild.cpp:1036" },
		{ GD::GUILD_EXP_UPDATE, sizeof(TPacketGuildExpUpdate), "guild.cpp:970" },
		{ GD::GUILD_REMOVE_MEMBER, sizeof(TPacketGuild), "guild.cpp:222" },
		{ GD::GUILD_SKILL_UPDATE, sizeof(TPacketGuildSkillUpdate), "guild.cpp:115,683" },
		{ GD::GUILD_USE_SKILL, sizeof(TPacketGuildUseSkill), "guild.cpp:1340" },
		{ GD::GUILD_WAR, sizeof(TPacketGuildWar), "guild_manager.cpp:486,497,531; guild_war.cpp:326,345,373,556" },
		{ GD::GUILD_WAR_BET, sizeof(TPacketGDGuildWarBet), "questlua_guild.cpp:197" },
		{ GD::GUILD_WAR_SCORE, sizeof(TPacketGuildWarScore), "guild_manager.cpp:831" },
		{ GD::GUILD_WITHDRAW_MONEY, sizeof(TPacketGDGuildMoney), "guild.cpp:1896" },
		{ GD::GUILD_WITHDRAW_MONEY_GIVE_REPLY, sizeof(TPacketGDGuildMoneyWithdrawGiveReply), "guild.cpp:1934" },
		{ GD::HIGHSCORE_REGISTER, sizeof(TPacketGDHighscore), "fishing.cpp:684" },
		{ GD::ITEM_DESTROY, 2 * sizeof(uint32_t), "item_manager.cpp:444,564" },
		{ GD::ITEM_FLUSH, sizeof(uint32_t), "input_main.cpp:2250" },
		{ GD::ITEM_CREATE, sizeof(TPlayerItem), "input_db.cpp:279, item_manager.cpp:470" },
		{ GD::ITEM_SAVE, sizeof(TPlayerItem), "item_manager.cpp:475" },
		{ GD::LOGIN_BY_KEY, sizeof(TPacketGDLoginByKey), "input_login.cpp:134" },
		{ GD::LOGOUT, sizeof(TLogoutPacket), "desc.cpp:130, input_db.cpp:126,137" },
		{ GD::MALL_LOAD, sizeof(TSafeboxLoadPacket), "cmd_general.cpp:961" },
		{ GD::MARRIAGE_ADD, sizeof(TPacketMarriageAdd), "marriage.cpp:559" },
		{ GD::MARRIAGE_REMOVE, sizeof(TPacketMarriageRemove), "marriage.cpp:628" },
		{ GD::MARRIAGE_UPDATE, sizeof(TPacketMarriageUpdate), "marriage.cpp:604" },
		{ GD::MONEY_LOG, sizeof(TPacketMoneyLog), "db.cpp:550" },
		{ GD::MYSHOP_PRICELIST_REQ, sizeof(uint32_t), "char_item.cpp:1630" },
		{ GD::MYSHOP_PRICELIST_UPDATE, sizeof(TItemPriceListTable), "char.cpp:739" },
		{ GD::PARTY_ADD, sizeof(TPacketPartyAdd), "party.cpp:463" },
		{ GD::PARTY_CREATE, sizeof(TPacketPartyCreate), "party.cpp:148" },
		{ GD::PARTY_DELETE, sizeof(TPacketPartyDelete), "party.cpp:176" },
		{ GD::PARTY_REMOVE, sizeof(TPacketPartyRemove), "party.cpp:531" },
		{ GD::PARTY_SET_MEMBER_LEVEL, sizeof(TPacketPartySetMemberLevel), "party.cpp:600" },
		{ GD::PARTY_STATE_CHANGE, sizeof(TPacketPartyStateChange), "input_main.cpp:2365" },
		{ GD::PLAYER_COUNT, sizeof(TPlayerCountPacket), "main.cpp:208" },
		{ GD::PLAYER_CREATE, sizeof(TPlayerCreatePacket), "input_login.cpp:486" },
		{ GD::PLAYER_DELETE, sizeof(TPlayerDeletePacket), "input_login.cpp:525" },
		{ GD::PLAYER_LOAD, sizeof(TPlayerLoadPacket), "input_login.cpp:228" },
		{ GD::PLAYER_SAVE, sizeof(TPlayerTable), "char.cpp:1316, main.cpp:220" },
		{ GD::RELOAD_ADMIN, 0, "cmd_gm.cpp:2058, input.cpp:448" },
		{ GD::RELOAD_PROTO, 0, "cmd_gm.cpp:2043,2074; input.cpp:423,436" },
		{ GD::REMOVE_AFFECT, sizeof(TPacketGDRemoveAffect), "char_affect.cpp:37" },
		{ GD::REQUEST_CHANNELSTATUS, 0, "input.cpp:556" },
		{ GD::REQUEST_CHARACTER_PRIV, sizeof(TPacketGiveCharacterPriv), "priv_manager.cpp:82" },
		{ GD::REQUEST_CHARGE_CASH, sizeof(TRequestChargeCash), "questlua_pc.cpp:2717" },
		{ GD::REQUEST_EMPIRE_PRIV, sizeof(TPacketGiveEmpirePriv), "priv_manager.cpp:64" },
		{ GD::REQUEST_GUILD_PRIV, sizeof(TPacketGiveGuildPriv), "priv_manager.cpp:44" },
		{ GD::REQ_CHANGE_GUILD_MASTER, sizeof(TPacketChangeGuildMaster), "guild.cpp:2172" },
		{ GD::REQ_HORSE_NAME, sizeof(uint32_t), "input_login.cpp:767" },
		{ GD::REQ_SPARE_ITEM_ID_RANGE, sizeof(uint32_t), "item_manager_idrange.cpp:38" },
		{ GD::SAFEBOX_ACTIVATE, sizeof(TPacketGDSafeboxActivate), "char.cpp:6096" },
		{ GD::SAFEBOX_CHANGE_PASSWORD, sizeof(TSafeboxChangePasswordPacket), "cmd_general.cpp:926" },
		{ GD::SAFEBOX_CHANGE_SIZE, sizeof(TSafeboxChangeSizePacket), "questlua_game.cpp:76" },
		{ GD::SAFEBOX_LOAD, sizeof(TSafeboxLoadPacket), "char.cpp:5781" },
		{ GD::SAFEBOX_SAVE, sizeof(TSafeboxTable), "safebox.cpp:132" },
		{ GD::SET_EVENT_FLAG, sizeof(TPacketSetEventFlag), "questmanager.cpp:1182" },
		{ GD::UPDATE_CHANNELSTATUS, sizeof(TChannelStatus), "desc_client.cpp:292" },
		{ GD::UPDATE_HORSE_NAME, sizeof(TPacketUpdateHorseName), "horsename_manager.cpp:55" },
		{ GD::UPDATE_LAND, 2 * sizeof(uint32_t), "building.cpp:625" },
		{ GD::VALID_LOGOUT, sizeof(TPacketNeedLoginLogInfo), "cmd_general.cpp:284" },
		{ GD::WEDDING_END, sizeof(TPacketWeddingEnd), "marriage.cpp:751" },
		{ GD::WEDDING_READY, sizeof(TPacketWeddingReady), "wedding.cpp:382" },
		{ GD::WEDDING_REQUEST, sizeof(TPacketWeddingRequest), "marriage.cpp:590" },
	};
	int iMismatch = 0;
	for (const auto & s : aSenders)
	{
		const uint32_t uiRule = Exact(s.h);
		if (uiRule != s.uiSender)
		{
			++iMismatch;
			printf("FAIL T table header %u: rule %u, sender %u (%s)\n", s.h, uiRule, s.uiSender, s.pszWhere);
		}
	}
	check(iMismatch == 0, "T1 every fixed-size game sender (" + std::to_string(sizeof(aSenders) / sizeof(aSenders[0])) + " headers) matches its exact rule");
	{
		gf::Rule q, st, hm;
		check(gf::FindRule(GD::QUEST_SAVE, q) && q.eKind == gf::KIND_MULTIPLE && q.uiSize == sizeof(TQuestTable), "T2 QUEST_SAVE: whole TQuestTable entries (questpc.cpp:582)");
		check(gf::FindRule(GD::SETUP, st) && st.eKind == gf::KIND_SETUP && st.uiSize == sizeof(TPacketGDSetup) && st.uiElement == sizeof(TPacketLoginOnSetup),
				"T3 SETUP: TPacketGDSetup + TPacketLoginOnSetup per login (desc_client.cpp:150-209)");
		check(gf::FindRule(GD::HAMMER_OF_TOR, hm) && hm.eKind == gf::KIND_EXACT && hm.uiSize == 0,
				"T4 HAMMER_OF_TOR (handled no-op, no sender): exact 0, never a body");
		gf::Rule x;
		check(!gf::FindRule(0, x) && !gf::FindRule(0xFFFF, x) && !gf::FindRule(0x7777, x), "T5 headers db does not handle are unknown (0, 0xFFFF, 0x7777)");
	}

	// ---- S: streams through the model of the new loop ----
	TPacketGDBoot boot; memset(&boot, 0, sizeof(boot));
	TPlayerCountPacket pc; memset(&pc, 0, sizeof(pc));
	TPlayerTable pt; memset(&pt, 0, sizeof(pt));
	{
		// first start: BOOT, SETUP with one login, then normal traffic
		Peer p; TBytes s = SetupBody(false, 1);
		Frame(p.in, GD::BOOT, 0, &boot, sizeof(boot));
		Frame(p.in, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		Frame(p.in, GD::PLAYER_COUNT, 0, &pc, sizeof(pc));
		Frame(p.in, GD::PLAYER_SAVE, 7, &pt, sizeof(pt));
		check(Process(p) && p.processed == std::vector<uint16_t>({ GD::BOOT, GD::SETUP, GD::PLAYER_COUNT, GD::PLAYER_SAVE }) && p.in.empty(),
				"S1 first start: BOOT, SETUP, then traffic, all processed in order");
	}
	{
		// reconnect: SETUP only (no BOOT), auth server SETUP
		Peer g; TBytes s = SetupBody(false, 0);
		Frame(g.in, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		Frame(g.in, GD::PLAYER_COUNT, 0, &pc, sizeof(pc));
		check(Process(g) && g.processed == std::vector<uint16_t>({ GD::SETUP, GD::PLAYER_COUNT }), "S2 reconnect without BOOT: SETUP then traffic");
		Peer a; TBytes sa = SetupBody(true, 3);
		Frame(a.in, GD::SETUP, 0, sa.data(), (uint32_t) sa.size());
		check(Process(a) && a.processed == std::vector<uint16_t>({ GD::SETUP }), "S3 auth SETUP (fixed part only, login count ignored) accepted");
	}
	{
		// frames split across reads: header first, body later; a frame is checked when its header is in
		Peer p; TBytes s = SetupBody(false, 2), all;
		Frame(all, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		Frame(all, GD::PLAYER_SAVE, 1, &pt, sizeof(pt));
		bool ok = true;
		for (size_t k = 0; k < all.size(); k += 7)
		{
			p.in.insert(p.in.end(), all.begin() + k, all.begin() + std::min(all.size(), k + 7));
			ok = ok && Process(p);
		}
		check(ok && p.processed == std::vector<uint16_t>({ GD::SETUP, GD::PLAYER_SAVE }) && p.in.empty(), "S4 7-byte reads: same frames, same order");
	}
	TBytes rb30;
	{
		// RB-30: core3 wrote QUEST_SAVE headers (848 = 8 x 106? any whole multiple) without bodies while db was away; after the
		// reconnect SETUP and PLAYER_COUNT followed them
		gf::Rule q; gf::FindRule(GD::QUEST_SAVE, q);
		const uint32_t uiOrphan = q.uiSize * 8;
		HeaderOnly(rb30, GD::QUEST_SAVE, uiOrphan);
		TBytes s = SetupBody(false, 1);
		Frame(rb30, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		for (int k = 0; k < 200; ++k)	// the core kept sending its per-second count (RB-30: +14 bytes a second)
			Frame(rb30, GD::PLAYER_COUNT, 0, &pc, sizeof(pc));

		Peer p; p.in = rb30;
		check(!Process(p) && p.processed.empty() && p.eLast == gf::VERDICT_BEFORE_SETUP, "S5 RB-30 stream: orphan header before SETUP rejected, nothing processed, peer closed");

		TBytes legacy = rb30; uint32_t uiWait = 0;
		std::vector<uint16_t> lp = LegacyProcess(legacy, uiWait);
		check(!lp.empty() && lp[0] == GD::QUEST_SAVE && std::find(lp.begin(), lp.end(), GD::SETUP) == lp.end(),
				"S6 legacy loop on the same stream: processes a QUEST_SAVE built from SETUP's bytes and never sees SETUP (RB-30)");
	}
	{
		// orphan header without a valid size, and a huge length: rejected from the header alone, without waiting for a body
		Peer p; HeaderOnly(p.in, GD::QUEST_SAVE, 36872);
		check(!Process(p) && p.eLast == gf::VERDICT_BEFORE_SETUP, "S7 header with 36872 bytes announced and 0 sent: rejected at once");
		Peer q; TBytes s = SetupBody(false, 0);
		Frame(q.in, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		HeaderOnly(q.in, GD::PLAYER_SAVE, 0x7FFFFFF0u);
		check(!Process(q) && q.processed == std::vector<uint16_t>({ GD::SETUP }) && q.eLast == gf::VERDICT_SIZE,
				"S8 after SETUP, a PLAYER_SAVE header announcing 2 GB: rejected before any body is buffered");
		Peer u; TBytes su = SetupBody(false, 0);
		Frame(u.in, GD::SETUP, 0, su.data(), (uint32_t) su.size());
		uint32_t x = 1; Frame(u.in, 0x7777, 0, &x, 4);
		check(!Process(u) && u.eLast == gf::VERDICT_UNKNOWN_HEADER, "S9 unknown header after SETUP: rejected (was logged and skipped)");
		Peer h; TBytes sh = SetupBody(false, 0);
		Frame(h.in, GD::SETUP, 0, sh.data(), (uint32_t) sh.size());
		Frame(h.in, GD::HAMMER_OF_TOR, 0, nullptr, 0);
		HeaderOnly(h.in, GD::HAMMER_OF_TOR, 36872);
		check(!Process(h) && h.processed == std::vector<uint16_t>({ GD::SETUP, GD::HAMMER_OF_TOR }) && h.eLast == gf::VERDICT_SIZE,
				"S9b HAMMER_OF_TOR: empty frame accepted, a frame announcing a body rejected from its header (no 2 MiB swallow)");
	}
	{
		// after the close the game connects again with an empty buffer: SETUP first, then normal traffic
		Peer p; TBytes s = SetupBody(false, 1);
		Frame(p.in, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		Frame(p.in, GD::PLAYER_SAVE, 3, &pt, sizeof(pt));
		check(Process(p) && p.processed.size() == 2, "S10 the reconnect after the close is accepted (no reconnect loop for a correct game)");
	}
	{
		// SETUP whose login count does not match its length; SETUP body check waits for the body
		Peer p; TBytes s = SetupBody(false, 2);
		TPacketGDSetup * ps = (TPacketGDSetup *) s.data(); ps->dwLoginCount = 5;
		Frame(p.in, GD::SETUP, 0, s.data(), (uint32_t) s.size());
		check(!Process(p) && p.eLast == gf::VERDICT_SETUP_BODY, "S11 SETUP with a login count larger than its body: rejected (db read past it before)");
	}
	{
		// ITEM_DESTROY: the array of the new call site is byte for byte the two DWORD writes of the old one
		const uint32_t dwID = 0x11223344, dwOwner = 0x55667788;
		const uint32_t adw[2] = { dwID, dwOwner };
		TBytes oldb, newb;
		HeaderOnly(oldb, GD::ITEM_DESTROY, 8); Put(oldb, &dwID, 4); Put(oldb, &dwOwner, 4);
		Frame(newb, GD::ITEM_DESTROY, 0, adw, sizeof(adw));
		check(oldb == newb, "S12 ITEM_DESTROY bytes unchanged by the one-call write");
	}

	// ---- G: the game side of an outage (model), and what each db does with it ----
	{
		uint32_t uiDroppedNew = 0, uiDroppedOld = 0;
		TBytes newStream = Outage(true, uiDroppedNew);
		TBytes oldStream = Outage(false, uiDroppedOld);
		uint16_t hFirstNew = 0, hFirstOld = 0;
		memcpy(&hFirstNew, newStream.data(), 2);
		memcpy(&hFirstOld, oldStream.data(), 2);
		check(hFirstNew == GD::SETUP, "G1 new game: the reconnect starts with SETUP (no BOOT again, nothing from the outage)");
		check(uiDroppedNew == 3, "G2 new game: the 3 frames of the outage are dropped whole and counted");
		check(hFirstOld == GD::QUEST_SAVE, "G3 old game: the reconnect starts with the orphan QUEST_SAVE header (RB-30)");

		Peer pn; pn.in = newStream;
		check(Process(pn) && pn.processed == std::vector<uint16_t>({ GD::SETUP, GD::PLAYER_COUNT }), "G4 new game + new db: SETUP and traffic processed");
		Peer po; po.in = oldStream;
		check(!Process(po) && po.processed.empty(), "G5 old game + new db: rejected before anything is processed, peer closed");
		TBytes legacy = oldStream; uint32_t uiWait = 0;
		for (int k = 0; k < 200; ++k)	// later per-second counts complete the orphan frame
		{
			TPlayerCountPacket c; memset(&c, 0, sizeof(c));
			Frame(legacy, GD::PLAYER_COUNT, 0, &c, sizeof(c));
		}
		std::vector<uint16_t> lp = LegacyProcess(legacy, uiWait);
		check(std::find(lp.begin(), lp.end(), GD::SETUP) == lp.end() && !lp.empty() && lp[0] == GD::QUEST_SAVE,
				"G6 old game + old db: garbage QUEST_SAVE processed, SETUP never seen (RB-30)");
		// old game after the close: Reset empties its buffer, Connect at once (m_LastTryToConnectTime = 0), SETUP first
		GameLink g; g.bNew = false; g.bBooted = true; g.bConnected = true;
		g.Drop();
		TBytes s = SetupBody(false, 1);
		g.Connect(s);
		Peer pr; pr.in = g.out;
		check(Process(pr) && pr.processed == std::vector<uint16_t>({ GD::SETUP }), "G7 old game reconnects after the close with SETUP first: accepted");
	}

	printf("%d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
