// vim: ts=8 sw=4
#ifndef __INC_PEER_H__
#define __INC_PEER_H__

#include "PeerBase.h"
#include "ItemIDLedger.h"

class CPeer : public CPeerBase
{
    protected:
	virtual void OnAccept();
	virtual void OnClose();
	virtual void OnConnect();

    public:
#pragma pack(1)
	typedef struct _header
	{
	    uint16_t wHeader;
	    DWORD   dwHandle;
	    DWORD   dwSize;
	} HEADER;
#pragma pack()
	enum EState
	{
	    STATE_CLOSE = 0,
	    STATE_PLAYING = 1
	};

	CPeer();
	virtual ~CPeer();

	enum EFrame
	{
	    FRAME_NONE,		// the next header is not in yet
	    FRAME_HEADER,	// header in, body not yet (its size can be checked already)
	    FRAME_READY,	// header and body in
	};

	void	EncodeHeader(uint16_t wHeader, DWORD dwHandle, DWORD dwSize);
	EFrame	PeekFrame(int & iBytesProceed, uint16_t & wHeader, DWORD & dwHandle, DWORD & dwLength, const char ** data);
	void	EncodeReturn(uint16_t wHeader, DWORD dwHandle);

	void	ProcessInput();
	int	Send();

	DWORD	GetHandle();
	DWORD	GetUserCount();
	void	SetUserCount(DWORD dwCount);

	void	SetPublicIP(const char * ip)	{ m_stPublicIP = ip; }
	const char * GetPublicIP()		{ return m_stPublicIP.c_str(); }

	void	SetChannel(BYTE bChannel)	{ m_bChannel = bChannel; }
	BYTE	GetChannel()			{ return m_bChannel; }

	void	SetListenPort(WORD wPort) { m_wListenPort = wPort; }
	WORD	GetListenPort() { return m_wListenPort; }

	void	SetP2PPort(WORD wPort);
	WORD	GetP2PPort() { return m_wP2PPort; }

	void	SetMaps(int32_t* pl);
	int32_t*	GetMaps() { return &m_alMaps[0]; }

	bool	SetItemIDRange(TItemIDRangeTable itemRange);
	bool	SetSpareItemIDRange(TItemIDRangeTable itemRange);
	const TItemIDRangeTable & GetItemIDRange() const	{ return m_itemRange; }
	const TItemIDRangeTable & GetSpareItemIDRange() const	{ return m_itemSpareRange; }

	// The game core this connection belongs to (A-51, ItemIDLedger.h): identity and process nonce, from its BOOT or SETUP
	void	SetItemOwner(const item_id_ledger::Owner & owner, uint64_t ullNonce)	{ m_itemOwner = owner; m_ullBootNonce = ullNonce; }
	const item_id_ledger::Owner & GetItemOwner() const	{ return m_itemOwner; }
	uint64_t	GetBootNonce() const	{ return m_ullBootNonce; }

	// Last time data came in (a running core sends PLAYER_COUNT every second); a fenced connection may write nothing more
	// and is closed at its next event (another connection took its identity; A-51)
	void	SetLastRecv(int64_t llNow)	{ m_llLastRecv = llNow; }
	int64_t	GetLastRecv() const	{ return m_llLastRecv; }
	void	Fence()			{ m_bFenced = true; }
	bool	IsFenced() const	{ return m_bFenced; }

	// SETUP of this connection processed: until then only BOOT and SETUP are accepted (A-50, GDFrame.h)
	bool	IsSetupDone() const	{ return m_bSetupDone; }
	void	SetSetupDone()		{ m_bSetupDone = true; }

    private:
	int	m_state;

	BYTE	m_bChannel;
	DWORD	m_dwHandle;
	DWORD	m_dwUserCount;
	WORD	m_wListenPort;	// 게임서버가 클라이언트를 위해 listen 하는 포트
	WORD	m_wP2PPort;	// 게임서버가 게임서버 P2P 접속을 위해 listen 하는 포트
	int32_t	m_alMaps[32];	// 어떤 맵을 관장하고 있는가?

	TItemIDRangeTable m_itemRange;
	TItemIDRangeTable m_itemSpareRange;
	item_id_ledger::Owner m_itemOwner;
	uint64_t	m_ullBootNonce;
	int64_t	m_llLastRecv;
	bool	m_bFenced;

	std::string m_stPublicIP;
	bool	m_bSetupDone;
};

#endif
