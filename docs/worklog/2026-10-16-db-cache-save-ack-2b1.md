# db player/item önbelleği yazımı onaylanmadan bırakılıyordu (2b-1)

- **Tarih:** 2026-10-16
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#36](https://github.com/heyomert/metin2-development/pull/36) (merge `55ee9a8aa`, 2026-10-16; kod `e9d48b0fc`,
  `ea11df735`, `40638fafa`, telemetri `71423a5d6`; RB-23 BEFORE/AFTER ve telemetri doğrulaması runtime **PASS**, 2026-10-13/16)

## Problem / hedef
db oyuncu ve item verisini önbellekte tutup aralıklarla yazıyor. Bir yazım başarısız olunca önbellek bunu bilmiyordu: çıkıştan
sonra son yazım başarısız olursa önbellek yine bırakılıyor, sonraki giriş veritabanındaki eski durumu yüklüyordu (player
konumu/yang/exp, item yeri/sahibi). 2b'nin ilk parçası: db prosesi yaşadığı sürece başarısız yazımdan sonra önbelleğin erken
bırakılmasını ve sessiz kaybı önlemek.

## Kök neden / kanıt
- `cache<T>::Flush` sorguyu kuyruğa koyup **hemen** `m_bNeedQuery=false` yapıyordu (`common/cache.h:47-55`); `CItemCache::OnFlush`
  da aynısını yapıyordu. Sonuç hiç okunmuyordu: `QID_PLAYER_SAVE`, `QID_ITEM_SAVE`, `QID_ITEM_DESTROY` → `break`; `ident=0` olan
  flush sonuçları peer kontrolünde atılıyordu.
- Çıkış zaman aşımı (`g_iLogoutSeconds`, 600 sn) `FlushItemCacheSet` + `FlushPlayerCacheSet` ile flush edip hemen siliyordu. Kirli
  bayrak başarısız gönderimde temizlendiği için silme adımı hiçbir şey yazmadan siliyordu.
- **RB-23 BEFORE (2026-10-13, kurulu `1a10c04c4` = `main` server-src):** fixture'a özel trigger'larla çıkıştan sonra item (01:07:09)
  ve player (01:12:03) yazımları 1644 ile reddedildi; ~01:15'te önbellek **hata satırı olmadan** silindi; relog `Load from PlayerDB` +
  `ITEM_LOAD count 1`; karakter eski konumda, item eski slotta. Kanıt `/root/acceptance/rb23/` (`SUMMARY.txt`).
- **AMBIGUOUS sırası (geçici MariaDB 11.8.9, gerçek libsql `ReturnQuery` + `tcpdrop`):** bağlantısı düşen SAVE N client'ta AMBIGUOUS
  (2013) görünürken sunucudaki eski thread **yaşamaya devam etti ve N'yi sonradan uyguladı**. Üç senaryoda da (InnoDB satır kilidi,
  InnoDB tablo/MDL kilidi, Aria tablo kilidi) yeni oturumdaki N+1 aynı kilidin arkasında bekledi ve N'den sonra çalıştı. Sonuç:
  AMBIGUOUS "uygulanmadı" sayılamaz; yeni oturumdaki APPLIED'ın her durumda kesin olduğu da kanıtlanmadı (N kilit kuyruğuna girmeden
  N+1'in onu geçtiği pencere ve kilit sırasının garanti olup olmadığı **Unverified**).

## Reddedilen yaklaşımlar
- **Başarısız sorguyu aynen tekrar göndermek:** aynı satıra daha yeni bir yazım kuyruktaysa eski değer onu ezer. Bunun yerine sonuç
  yalnız durum bayrağını değiştirir; tekrar deneme her zaman önbelleğin **o anki** durumunu yazar (tam satır `UPDATE`/`REPLACE`,
  tombstone için `DELETE`).
- **`cache.h` şablonunu değiştirmek:** fiyat listesi önbelleği de aynı şablonu kullanıyor. State türetilmiş sınıflarda; şablonun
  `m_bNeedQuery`'si onun aynası.
- **Eski DB thread'ini `KILL` ile kesmek (fence):** ek yetki ve karmaşıklık; probe gerektirmediğini gösterdi. Onun yerine: her
  APPLIED dışı sonuç önbelleği kirli yapar, kalıcılık için AMBIGUOUS sonucundan **sonra** gönderilen bir yazımın APPLIED olması gerekir.
- **N denemeden sonra önbelleği atmak:** sessiz kayıp olur. PERMANENT'ta önbellek süresiz tutulur, alarm verir (karar 2026-10-13).
- **Yeni tekrar deneme aralığı:** mevcut player (420 sn) / item (300 sn) flush zamanlayıcıları kullanılıyor.
- **Önbelleği parça parça bırakmak:** `QUERY_PLAYER_LOAD` item'ları player önbelleği varken setten, yokken DB'den okuyor (DB yolunda
  `RESULT_ITEM_LOAD` tutulan item önbelleklerinin üzerine yazar). Player tablosu ve item seti yalnız birlikte bırakılıyor.
- **`cache_held`'i yalnız `bHeld`'i koruyarak düzeltmek:** seçim ekranı reconnect'i çıkış kaydını yeniden kuruyor, ardından yükleme
  kaydı siliyor; sayaç yine 0 olurdu. Gösterge önbelleğin kendi durumundan türetildi (aşağıda).

## Çözüm
- **State machine** `common/cache_flush_state.h` (game/libsql tipi yok, birim testi aynı header'ı kullanıyor): `dirty` (gönderilmemiş
  yerel değişiklik), `issued`/`applied` (flush numaraları), `gen` (nesne kimliği), `RetryPending` (yalnız hatadan kirli),
  `LastWriteFailed` (en yeni sonuç başarısız). Kalıcı = `!dirty && applied == issued`. Sonuç veri taşımaz, DB'ye yazmaz.
- **Her yazım tek noktadan** (`OnFlush`: `Flush`, `Delete`, sahipsiz doğrudan kayıt) token alır; bilet `{tür, anahtar, token}`
  `ReturnQuery` udata'sıdır, işaretçi tutmaz. Sonuç `AnalyzeQueryResult`'ta peer kontrolünden önce işlenir; nesne yoksa ya da başka
  nesilse sonuç bayat sayılır (karakter silme, depo/mall taşıması). Biletsiz önbelleksiz kayıtlar bugünkü gibi (S5).
- **Bırakma:** çıkış zaman aşımı bir kez flush eder; player ve item seti yalnız hepsi kalıcıyken birlikte silinir; değilse kayıt
  durur, tekrar denemeyi mevcut zamanlayıcılar yapar. Relog bekletmeyi iptal eder ve tutulan önbelleği okur. `QUERY_FLUSH_CACHE`
  (GM `/flush`) yazar, yalnız kalıcıysa bırakır (**davranış değişikliği:** artık hemen bırakmayı garanti etmiyor).
- **Tempo:** her geçişte çalışan iki yolda (`UpdatePlayerCache`'in `CheckTimeout` dalı, `UpdateItemCacheSet`) "yalnız hatadan kirli"
  önbellek yalnız `CheckFlushTimeout` ile yazılır. Not: gerçek kodda bu dal `UpdateItemCacheSet(c->Get()->id)` içindeki `Get()`
  yüzünden güncelleme zamanını zaten sıfırlıyor, yani gate olmadan da tempolu; gate tempoyu bu yan etkiye bağlı olmaktan çıkarıyor
  (step 1b'deki T1 modeli bu yan etkiyi içermiyordu, T8 düzeltti).
- **Kapanış:** `MainLoop` yalnız flush eder; `Quit()` kuyrukları boşalttıktan sonra `FinishCacheShutdown` sonuçları okur, onaylanmamış
  önbellekleri raporlar (player başına, item'lar sahip başına; değer yok), sonra hepsini siler. Tekrar deneme yok.
- **Telemetri:** `cache_stale`, `cache_held` (zaman aşımını geçmiş, bırakılmamış çıkış kaydı; kesintide de görünür),
  `cache_write_failed` (son yazımı başarısız önbellek nesnesi; çıkış kaydından bağımsız), `cache_unsaved_at_quit`; `CACHE_HOLD` ve
  `SHUTDOWN` satırları (`docs/monitoring.md`).
- Değişmeyen: `cache.h`, libsql, game, client, paketler, şema, depo/mall ve karakter silme kodu, önbelleksiz yollar.

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Yüksek (db önbelleği, item/yang verisi)
Etkilenen: db Cache.{h,cpp}, ClientManager.cpp (sonuç, bırakma, flush, kapanış), ClientManagerPlayer.cpp (çıkış zaman aşımı),
  Main.cpp, DBMetrics; yeni common/cache_flush_state.h
Bağlı sistemler: QUERY_PLAYER_LOAD önbellek/DB yolları, RESULT_ITEM_LOAD, karakter silme, depo/mall item yolu, GM /flush, d16 RefuseCached
Regresyon riski: başarı yolunda gönderme noktaları/sayıları aynı; bırakma yalnız o geçişte yazım varsa ~1 sn gecikir
Crash riski: bilet işaretçi tutmaz; nesneler yalnız bırakma/zorla kaldırma/kapanışta silinir; kapanışta silme Quit sonrasına taşındı
Yük: başarı yolunda yeni SQL yok; yazım başına bir küçük ayırma + O(1) hash araması; nesne başına ~32 B state
Güvenlik/exploit: Etkilenmiyor — client/game girdisi değişmedi
Ekonomi/dupe: kayıp yolu kapandı; dupe/ticaret yarışı Unverified (zorla üretilmedi)
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket değişmedi
Rollback: game+db çifti birlikte .prev'e (game kaynağı değişmedi, sözleşme gereği çift)
Test: birim 106/106 + mutasyon; diğer birim testleri; izole build; RB-23 BEFORE/AFTER + telemetri runtime
Monitoring/log: cache_* alanları, CACHE_HOLD, SHUTDOWN
Panel/agent teşhisi: docs/monitoring.md olay teşhisi satırı
Doküman: bu worklog, regression-baseline RB-23, change-impact §7, monitoring, db-standard, db-step2-asyncsql-fix §11, architecture,
  roadmap A-43/A-44/A-47/A-48, status
Teknik borç: S5 (2b-2, A-47); 2b-1 kalan doğrulamalar (A-48); A-44; D-8
Alternatif değerlendirildi mi: evet — yukarıdaki "Reddedilen yaklaşımlar"
Başarı yolu önce/sonra: RB-23 AFTER'da başarılı yazımlar interval'inde, ek yazım yok; temizlik sonrası normal giriş PASS
Kanıtlamadığı / kalan bilinmeyen: aşağıda "Runtime'da kanıtlanmayanlar"
Regresyon ailesi (§7): RB-03, RB-06, RB-07…RB-14, RB-23
```

## Doğrulama
- **Birim:** `tools/db-cache/test-cache-flush-state.cpp` 106/106 (saf geçişler; FIFO bağlantı + AMBIGUOUS'un sonradan uygulanabildiği
  sunucu modeli; SAVE N → DELETE N+1 ve tombstone; nesil uyuşmazlığı; çıkışta kalıcılık ve relog; PERMANENT/NOT_DELIVERED/AMBIGUOUS;
  karakter silme; depo/mall sınırı; db zamanlayıcılarıyla tempo; telemetri). Mutasyon testleri her bozuk varyantı yakaladı. Diğer
  birim testleri değişmedi: change-empire-guard 30, change-name-logic 13, select-rename-result 24, guild-create-intent 24,
  guild-create-logic 6, guild-master-change 39, player-load-guard 30, player-load-pending 17, safebox activation 34.
- **İzole build** (VM, exact commit arşivi): 0 hata, 372 uyarı (değişmedi), değişen dosyalarda uyarı yok. Repoda CI yok.
- **RB-23 AFTER (2026-10-16, exact `40638fafa5fb`; game `b9bdf430`, db `3a93825b`, `src=archive dirty=0`): PASS.** Fixture hesap 5
  (`pr2c`) `RbAfter23` (pid 34). Tutma: item yazımları 18:05:32/18:10:33/18:15:34/18:20:35 (~301 sn), player 18:10:36/18:17:37
  (421 sn) reddedildi; 18:14:04 `CACHE_HOLD: pid 34 kept after logout…`, `cache_held=1`; DB tabanda. Relog (trigger aktif) önbellek
  yolundan, yeni konum ve slot. Trigger kaldırıldı (18:26:26): item 18:30:40, player 18:31:42 yazıldı (interval'de). İkinci zaman
  aşımından sonra relog `Load from PlayerDB` + `ITEM_LOAD count 1` (player ve item birlikte bırakılmış), yeni durum. Kapanışlarda
  `SHUTDOWN: every player and item cache write confirmed`. Temizlik ve normal giriş PASS. Kanıt `/root/acceptance/rb23/after/`.
- **Telemetri düzeltmesi (2026-10-16, exact `71423a5d6e6b`; game `7127c157`, db `c7da1df1`): PASS.** `RbTele23` (pid 35): çıkıştan
  sonra hatalar (`cache_write_failed` 1 → 2; zaman aşımı öncesi `cache_held` 0), zaman aşımında `CACHE_HOLD`, seçim reconnect'i +
  relog sırasında `CACHE_HOLD: pid 35 logged in again…` ve `cache_write_failed=2` (çıkış kaydı silindiği için `cache_held` 0);
  trigger kaldırılınca 2 → 1 → 0. Temizlik ve normal giriş PASS. Kanıt `/root/acceptance/rb23/telemetry/`.
- **Performans (kod + runtime, ayrı benchmark yok):** başarı yolunda yeni SQL ve senkron bekleme yok (gönderme noktaları aynı;
  RB-23 AFTER'da ek yazım görülmedi; eski binary'yle sorgu sayısı karşılaştırması yapılmadı → kod düzeyi iddia). Yük, bekletilen
  oyuncu başına saniyelik O(set) bayrak okuması ve nesne başına ~32 B. Yoğun hata/kesinti modu (tekrar denemelerin `UpdateItemCache`'in
  saniyede 200 flush limitini doldurması, bekletilen önbelleklerin RAM'i ~20–25 KB/oyuncu) ölçülmedi → production öncesi yük testi (A-48).
- **Runtime'da kanıtlanmayanlar (yalnız birim/model):** AMBIGUOUS ve NOT_DELIVERED (yalnız PERMANENT enjekte edildi), item
  DESTROY/tombstone yolu, yazım uçuştayken karakter silme ve depo/mall taşıması, onaylanmamış yazımla kapanış; dupe/ticaret
  (Unverified).

## Kapsam dışı ve sınır
- db prosesi yaşadığı sürece kaybı önler; **db çöker ya da yeniden başlarsa yazılmamış veri için kalıcı kurtarma yok** (kapanışta
  yalnız rapor).
- **S5 (2b-2, A-47):** önbelleksiz yazmalar (quest, depo yang'ı, depo/mall item'ı, önbelleksiz item silme, affect, fiyat listesi)
  değişmedi. **S6 / A-44:** game→db bağlantısı kaybı. **D-8:** transaction'lı oyuncu kaydı. Bunlar çözülmüş sayılmaz; 2b bütünüyle
  bitmedi.
- Kalan risk (Unverified): player önbelleği olmadan bekletilen item seti (S6 ya da setsiz doğrudan kayıt nesneleri) DB'den relog'da
  `RESULT_ITEM_LOAD` ile üzerine yazılabilir; bugünkünden kötü değil.

## Bir dahaki sefere tuzaklar
- Seçim ekranında "Başla" client'ı yeniden bağlar; kapanan bağlantı game'den `GD::LOGOUT` gönderir (`game/desc.cpp:121-130`), db
  çıkış kaydını yeniden kurar. Çıkış kaydına dayanan sayaç ve loglar relog'da bunu hesaba katmalı.
- `UpdatePlayerCache`'in `CheckTimeout` dalındaki `c->Get()` güncelleme zamanını sıfırlar (`Get(bool bUpdateTime = true)`): bu dalın
  tempolu çalışması bu yan etkiye bağlı; tempo modellerinde unutulmamalı.
- Çıkış zaman aşımı hesap çıkışında başlar (`QUERY_LOGOUT`), karakter seçimine dönmekte değil: runtime testlerinde client tamamen
  kapatılmalı.
- AMBIGUOUS bir yazım, client vazgeçtikten sonra sunucuda uygulanabilir (probe); "uygulanmadı" varsayılmamalı.
