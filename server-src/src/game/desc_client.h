#ifndef __CLIENT_H__
#define __CLIENT_H__

#include "desc.h"

class CLIENT_DESC : public DESC
{
	public:
		CLIENT_DESC();
		virtual ~CLIENT_DESC();

		virtual BYTE	GetType() { return DESC_TYPE_CONNECTOR; }
		virtual void	Destroy();
		virtual void	SetPhase(int phase);

		bool 		Connect(int iPhaseWhenSucceed = 0);
		void		Setup(LPFDWATCH _fdw, const char * _host, WORD _port);

		void		SetRetryWhenClosed(bool);

		// One db frame (header + body) in one call: written whole while connected, dropped whole (and counted) otherwise
		// (A-50: a header written without its body framed every later byte of the next connection wrongly)
		bool		DBPacket(uint16_t wHeader, DWORD dwHandle, const void * c_pvData, DWORD dwSize);	// false: not queued (not connected)
		void		Packet(const void * c_pvData, int iSize);	// P2P connections only; refused on the db connection
		bool		IsRetryWhenClosed();

		void		Update(DWORD t);
		void		UpdateChannelStatus(DWORD t, bool fForce);

		// Non-destructive close for reuse
		void Reset();

	private:
		void InitializeBuffers();
		void DBPacketHeader(uint16_t wHeader, DWORD dwHandle, DWORD dwSize);
		void DiscardBeforeDBSetup();

	protected:
		int			m_iPhaseWhenSucceed;
		bool		m_bRetryWhenClosed;
		time_t		m_LastTryToConnectTime;
		time_t		m_tLastChannelStatusUpdateTime;

		// db frames dropped while not connected since the last db setup (diagnostics only)
		DWORD		m_dwDroppedDBFrames;
		DWORD		m_dwDroppedDBBytes;

		CInputDB 	m_inputDB;
		CInputP2P 	m_inputP2P;
};


extern LPCLIENT_DESC db_clientdesc;
extern LPCLIENT_DESC g_pkAuthMasterDesc;
extern LPCLIENT_DESC g_NetmarbleDBDesc;

#endif
