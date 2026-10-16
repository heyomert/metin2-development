// vim:ts=8 sw=4
#ifndef __INC_DB_CACHE_H__
#define __INC_DB_CACHE_H__

#include "common/cache.h"
#include "common/cache_flush_state.h"

// The write a ReturnQuery result belongs to (step 2b-1): allocated with the player/item cache write (the query's
// pvData), freed by CClientManager when the result is handled. No pointer: the cache object may be gone by then.
struct TCacheFlushTicket
{
	enum EKind : uint8_t { PLAYER, ITEM };

	EKind			eKind;
	DWORD			dwKey;	// pid or item id
	cache_flush::Token	token;
};

// Player and item cache objects whose newest write result was a failure (telemetry; kept as the results arrive)
int CacheFailedWriteCount();

// Player and item caches keep cache<T>::m_bNeedQuery as the mirror of their flush state's dirty flag, so the
// template's Flush and CheckFlushTimeout work unchanged; the state itself (common/cache_flush_state.h) decides when a
// cache may be dropped. Every write goes through OnFlush, which takes the token.
class CItemCache : public cache<TPlayerItem>
{
    public:
	CItemCache();
	virtual ~CItemCache();

	void Put(TPlayerItem * pNew, bool bSkipQuery = false);	// cache<T>::Put plus the flush state
	void Delete();
	virtual void OnFlush();

	bool OnFlushResult(const cache_flush::Token & token, bool bApplied);	// false: not this object's write
	bool IsDurable() const { return m_flush.IsDurable(); }
	// On paths that run every pass: a retry after a failed write waits for the flush interval
	bool MayFlushNow() { return !m_flush.RetryPending() || CheckFlushTimeout(); }
	const cache_flush::State & FlushState() const { return m_flush; }

    private:
	cache_flush::State m_flush;
};

class CPlayerTableCache : public cache<TPlayerTable>
{
    public:
	CPlayerTableCache();
	virtual ~CPlayerTableCache();

	void Put(TPlayerTable * pNew, bool bSkipQuery = false);	// cache<T>::Put plus the flush state
	virtual void OnFlush();

	bool OnFlushResult(const cache_flush::Token & token, bool bApplied);	// false: not this object's write
	bool IsDurable() const { return m_flush.IsDurable(); }
	bool MayFlushNow() { return !m_flush.RetryPending() || CheckFlushTimeout(); }
	const cache_flush::State & FlushState() const { return m_flush; }

	DWORD GetLastUpdateTime() { return m_lastUpdateTime; }

    private:
	cache_flush::State m_flush;
};

// MYSHOP_PRICE_LIST
/**
 * @class	CItemPriceListTableCache
 * @brief	개인상점의 아이템 가격정보 리스트에 대한 캐시 class
 * @version	05/06/10 Bang2ni - First release.
 */
class CItemPriceListTableCache : public cache< TItemPriceListTable >
{
    public:

	/// Constructor
	/**
	 * 캐시 만료 시간을 설정한다.
	 */
	CItemPriceListTableCache(void);

	/// 리스트 갱신
	/**
	 * @param [in]	pUpdateList 갱신할 리스트
	 *
	 * 캐시된 가격정보를 갱신한다.
	 * 가격정보 리스트가 가득 찼을 경우 기존에 캐싱된 정보들을 뒤에서 부터 삭제한다.
	 */
	void	UpdateList(const TItemPriceListTable* pUpdateList);

	/// 가격정보를 DB 에 기록한다.
	virtual void	OnFlush(void);

    private:

	static const int	s_nMinFlushSec;		///< Minimum cache expire time
};
// END_OF_MYSHOP_PRICE_LIST
#endif
