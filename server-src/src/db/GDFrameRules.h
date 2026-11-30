#pragma once

// The size rule of every game -> db header db handles (A-50, db/GDFrame.h). Each size is the struct the game senders put
// in the frame (game/*: DBPacket(GD::X, handle, &p, sizeof(p))) and the db handler reads (db/ClientManager.cpp
// ProcessPackets); tools/db/test-gd-frame.cpp checks this table against those sizes. A header missing here is unknown and
// closes the connection, as db logged it before ("Unknown header") without handling it.

#include "common/tables.h"
#include "GDFrame.h"

namespace gd_frame
{
	inline bool FindRule(uint16_t wHeader, Rule & rule)
	{
#define GD_EXACT(h, size)	case GD::h: rule = Rule{ KIND_EXACT, static_cast<uint32_t>(size), 0 }; return true
		switch (wHeader)
		{
			GD_EXACT(BOOT, sizeof(TPacketGDBoot));
			GD_EXACT(LOGIN_BY_KEY, sizeof(TPacketGDLoginByKey));
			GD_EXACT(LOGOUT, sizeof(TLogoutPacket));
			GD_EXACT(PLAYER_LOAD, sizeof(TPlayerLoadPacket));
			GD_EXACT(PLAYER_SAVE, sizeof(TPlayerTable));
			GD_EXACT(PLAYER_CREATE, sizeof(TPlayerCreatePacket));
			GD_EXACT(PLAYER_DELETE, sizeof(TPlayerDeletePacket));
			GD_EXACT(PLAYER_COUNT, sizeof(TPlayerCountPacket));
			GD_EXACT(SAFEBOX_LOAD, sizeof(TSafeboxLoadPacket));
			GD_EXACT(SAFEBOX_SAVE, sizeof(TSafeboxTable));
			GD_EXACT(SAFEBOX_CHANGE_SIZE, sizeof(TSafeboxChangeSizePacket));
			GD_EXACT(SAFEBOX_CHANGE_PASSWORD, sizeof(TSafeboxChangePasswordPacket));
			GD_EXACT(SAFEBOX_ACTIVATE, sizeof(TPacketGDSafeboxActivate));
			GD_EXACT(MALL_LOAD, sizeof(TSafeboxLoadPacket));
			GD_EXACT(EMPIRE_SELECT, sizeof(TEmpireSelectPacket));
			GD_EXACT(GUILD_CREATE, sizeof(uint32_t));
			GD_EXACT(GUILD_SKILL_UPDATE, sizeof(TPacketGuildSkillUpdate));
			GD_EXACT(GUILD_EXP_UPDATE, sizeof(TPacketGuildExpUpdate));
			GD_EXACT(GUILD_ADD_MEMBER, sizeof(TPacketGDGuildAddMember));
			GD_EXACT(GUILD_REMOVE_MEMBER, sizeof(TPacketGuild));
			GD_EXACT(GUILD_CHANGE_GRADE, sizeof(TPacketGuild));
			GD_EXACT(GUILD_CHANGE_MEMBER_DATA, sizeof(TPacketGuildChangeMemberData));
			GD_EXACT(GUILD_DISBAND, sizeof(TPacketGuild));
			GD_EXACT(GUILD_WAR, sizeof(TPacketGuildWar));
			GD_EXACT(GUILD_WAR_SCORE, sizeof(TPacketGuildWarScore));
			GD_EXACT(GUILD_CHANGE_LADDER_POINT, sizeof(TPacketGuildLadderPoint));
			GD_EXACT(GUILD_USE_SKILL, sizeof(TPacketGuildUseSkill));
			GD_EXACT(FLUSH_CACHE, sizeof(uint32_t));
			GD_EXACT(ITEM_SAVE, sizeof(TPlayerItem));
			GD_EXACT(ITEM_CREATE, sizeof(TPlayerItem));
			GD_EXACT(ITEM_DESTROY, 2 * sizeof(uint32_t));
			GD_EXACT(ITEM_FLUSH, sizeof(uint32_t));
			GD_EXACT(ADD_AFFECT, sizeof(TPacketGDAddAffect));
			GD_EXACT(REMOVE_AFFECT, sizeof(TPacketGDRemoveAffect));
			GD_EXACT(HIGHSCORE_REGISTER, sizeof(TPacketGDHighscore));
			GD_EXACT(PARTY_CREATE, sizeof(TPacketPartyCreate));
			GD_EXACT(PARTY_DELETE, sizeof(TPacketPartyDelete));
			GD_EXACT(PARTY_ADD, sizeof(TPacketPartyAdd));
			GD_EXACT(PARTY_REMOVE, sizeof(TPacketPartyRemove));
			GD_EXACT(PARTY_STATE_CHANGE, sizeof(TPacketPartyStateChange));
			GD_EXACT(PARTY_SET_MEMBER_LEVEL, sizeof(TPacketPartySetMemberLevel));
			GD_EXACT(RELOAD_PROTO, 0);
			GD_EXACT(CHANGE_NAME, sizeof(TPacketGDChangeName));
			GD_EXACT(AUTH_LOGIN, sizeof(TPacketGDAuthLogin));
			GD_EXACT(REQUEST_GUILD_PRIV, sizeof(TPacketGiveGuildPriv));
			GD_EXACT(REQUEST_EMPIRE_PRIV, sizeof(TPacketGiveEmpirePriv));
			GD_EXACT(REQUEST_CHARACTER_PRIV, sizeof(TPacketGiveCharacterPriv));
			GD_EXACT(MONEY_LOG, sizeof(TPacketMoneyLog));
			GD_EXACT(GUILD_DEPOSIT_MONEY, sizeof(TPacketGDGuildMoney));
			GD_EXACT(GUILD_WITHDRAW_MONEY, sizeof(TPacketGDGuildMoney));
			GD_EXACT(GUILD_WITHDRAW_MONEY_GIVE_REPLY, sizeof(TPacketGDGuildMoneyWithdrawGiveReply));
			GD_EXACT(GUILD_WAR_BET, sizeof(TPacketGDGuildWarBet));
			GD_EXACT(SET_EVENT_FLAG, sizeof(TPacketSetEventFlag));
			GD_EXACT(CREATE_OBJECT, sizeof(TPacketGDCreateObject));
			GD_EXACT(DELETE_OBJECT, sizeof(uint32_t));
			GD_EXACT(UPDATE_LAND, 2 * sizeof(uint32_t));
			GD_EXACT(MARRIAGE_ADD, sizeof(TPacketMarriageAdd));
			GD_EXACT(MARRIAGE_UPDATE, sizeof(TPacketMarriageUpdate));
			GD_EXACT(MARRIAGE_REMOVE, sizeof(TPacketMarriageRemove));
			GD_EXACT(WEDDING_REQUEST, sizeof(TPacketWeddingRequest));
			GD_EXACT(WEDDING_READY, sizeof(TPacketWeddingReady));
			GD_EXACT(WEDDING_END, sizeof(TPacketWeddingEnd));
			GD_EXACT(BLOCK_CHAT, sizeof(TPacketBlockChat));
			GD_EXACT(MYSHOP_PRICELIST_UPDATE, sizeof(TItemPriceListTable));
			GD_EXACT(MYSHOP_PRICELIST_REQ, sizeof(uint32_t));
			GD_EXACT(RELOAD_ADMIN, 0);	// game sends no body (cmd_gm.cpp, input.cpp); ReloadAdmin reads p->szIP anyway
			GD_EXACT(BREAK_MARRIAGE, 2 * sizeof(int32_t));
			GD_EXACT(REQ_SPARE_ITEM_ID_RANGE, sizeof(uint32_t));
			GD_EXACT(REQ_CHANGE_GUILD_MASTER, sizeof(TPacketChangeGuildMaster));
			GD_EXACT(UPDATE_HORSE_NAME, sizeof(TPacketUpdateHorseName));
			GD_EXACT(REQ_HORSE_NAME, sizeof(uint32_t));
			GD_EXACT(DC, sizeof(TPacketDC));
			GD_EXACT(VALID_LOGOUT, sizeof(TPacketNeedLoginLogInfo));
			GD_EXACT(REQUEST_CHARGE_CASH, sizeof(TRequestChargeCash));
			GD_EXACT(DELETE_AWARDID, sizeof(TPacketDeleteAwardID));
			GD_EXACT(UPDATE_CHANNELSTATUS, sizeof(TChannelStatus));
			GD_EXACT(REQUEST_CHANNELSTATUS, 0);
			GD_EXACT(HAMMER_OF_TOR, 0);	// handled as a no-op and nobody sends it: a body is never accepted

			case GD::QUEST_SAVE:
				rule = Rule{ KIND_MULTIPLE, static_cast<uint32_t>(sizeof(TQuestTable)), 0 };
				return true;

			case GD::SETUP:
				rule = Rule{ KIND_SETUP, static_cast<uint32_t>(sizeof(TPacketGDSetup)), static_cast<uint32_t>(sizeof(TPacketLoginOnSetup)) };
				return true;
		}
#undef GD_EXACT
		return false;
	}
}
