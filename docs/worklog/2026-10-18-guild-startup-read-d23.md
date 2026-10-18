# Lonca açılış okuması (A-17 d23): başarısız SELECT "0 lonca" sayılmıyor

- **Tarih:** 2026-10-18
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif
- **PR / commit:** [PR #40](https://github.com/heyomert/metin2-development/pull/40), merge `c5af6f48e6d0f8cbe3357bd9233ad29cdfc700d4`; kod `d74d5f055702d2b3c9a9c657a43dd05dd9110c94` (runtime'da test edilen, sonrası yalnız docs)

## Problem / hedef
db açılışta loncaları tek bir `SELECT … FROM guild` ile belleğe alıyor (`CGuildManager::Initialize`). Bu okuma başarısız olursa db
hatayı fark etmeden ana döngüye boş lonca haritasıyla giriyordu; game çekirdekleri ise loncaları kendi sorgularıyla yüklediği için
oyuncular loncalarını normal görüyordu. Sonuç: lonca geliri kayboluyor, ardından gerçek kasa yanlış mutlak değerle eziliyordu.

## Kök neden / kanıt
- `Initialize` yalnız `if (uiNumRows)` bakıyordu; başarısız `DirectQuery`'de sonuç seti yok, satır sayısı 0, `eResult` okunmuyordu.
  `DirectQuery` tek deneme yapar (`libsql/AsyncSQL.cpp`, "No retry and no waiting here").
- Haritada olmayan loncada: `DepositMoney` "No guild" yazıp isteği atıyor (game yangı önceden düşmüş). `GuildAddMember` →
  `TouchGuild` (`db/ClientManagerGuild.cpp:42`) loncayı sıfır değerlerle yaratıyor; sonraki yatırma `MoneyChange` ile
  `UPDATE guild SET gold=<0+f>` yazıp gerçek kasayı eziyor.
- **Düzeltme:** lonca penceresinden yatırma/çekme game'de kapalı (`game/input_main.cpp` `GuildSub_DepositMoney`/`WithdrawMoney`
  hiçbir şey yapmadan dönüyor). `DepositMoney`'nin canlı yolu **lonca demircisi ücreti** (`game/char.cpp` `PayRefineFee`: üye olmayan
  oyuncunun ücretinin %10'u). Lonca demircisi ücreti `iCost × 5` (aynı imparatorluk NPC), `iMultiply = 5` varsayılanı
  (`game/char.h:1084`); Sword+0 → 3000, lonca payı 300.
- **RB-27 BEFORE** (kurulu `298bba8fb10f`, gerçek client): yalnız db'nin tam tablo SELECT'i bir kez öldürüldü (1317,
  `ambiguous/ambiguous_no_retry`); db ana döngüye girdi, `ParseResult` satırı yok, game F'yi biliyordu. İlk demirci refine'ında
  game `GUILD_DEPOSIT 300`, db `No guild by id 15`, kasa 7.654.321'de kaldı (pay kayboldu); üye ekle/çıkar sonrası ikinci refine'da db
  `Deposit 300 Total 300`, DB kasası **7.654.321 → 300** (doğrusu 7.654.921).

## Reddedilen yaklaşımlar
- **Doğrudan fail-closed / sınırlı retry + exit:** `start.py` db'yi yeniden başlatmıyor, game çekirdekleri db'ye sonsuza kadar
  bağlanmayı deniyor; bütçeden uzun geçici bir kesinti operatöre kadar tam kesintiye dönerdi.
- **Degraded açılış + sonradan yükleme:** game yatırmada yangı önce düşüyor; db'nin her reddi yang kaybı. Bütün lonca yollarını
  kapılamak gerekirdi.
- **`INTERNAL_PROTOCOL_STATE`'in tamamını sınırsız beklemek (ilk taslak):** libsql direct bağlantıyı bu durumlarda sıfırlamıyor; out
  of sync/malformed/OOM büyük olasılıkla kalıcı, sonsuz bekleme kalıcı bir client hatasını gizlerdi → sınırlı.
- **Tabloyu `RENAME` ile saklayarak test:** çekirdekler de lonca okuyamazdı (g16 karışırdı), geri dönüş riski; yerine `LOCK TABLES` +
  yalnız hedef sorguya tek `KILL QUERY` (dry run 21/21).
- **Runtime `Load` ve bütün `TouchGuild` kullanımlarını yeniden tasarlamak:** RB-27 zinciri açılış haritasının eksikliğinden doğuyor;
  harita tam olunca var olan loncaya sıfır kayıt yaratılamıyor. Ayrı aday (aşağıda).

## Çözüm
Kod commit'i `d74d5f055`: `db/StartupRead.h` (yalnız açılıştaki read-only sorgular için karar ve bekleme döngüsü),
`CGuildManager::Initialize` `bool` döner, `main` başarısızlıkta ana döngüye girmeden 1 ile çıkar.
- **Veri:** yalnız `APPLIED` + sonuç seti (0 satır = gerçek boş tablo). Başarısız deneme haritaya hiçbir şey bırakmaz.
- **WAIT (sınırsız, 1/2/4/8/16 sn, sonra 30 sn):** NOT_DELIVERED + TRANSIENT_CONNECTION (2002/2006/2013) ya da RESOURCE_LIMIT
  (1040/1203/1226); AMBIGUOUS + AMBIGUOUS_NO_RETRY ve errno 1317, 1927, 1053, 2006, 2013, 1158–1161, 1205.
- **BOUNDED (en fazla 3 deneme, sonra açılmaz):** INTERNAL_PROTOCOL_STATE (2014/2027/2008/2000); AMBIGUOUS_NO_RETRY'nin diğer errno'ları
  (1969, 1213, 2000, diğer CR_*).
- **FATAL (hemen):** PERMANENT (1146/1142/1054…), CONNECTION_CONFIG_FATAL, QUERY_PERMANENT, direct statement'ın almadığı sonuçlar,
  sonuç setsiz APPLIED.
- Bekleme 1 sn'lik dilimlerle, her dilimde `thecore_is_shutdowned()` (SIGTERM süreci öldürmüyor, bayrak koyuyor); `thecore_tick()`
  ile CPU-zamanı checkpoint'i uzun beklemeyi takılma sanmaz. errno sabitleri MySQL başlıklarıyla `static_assert` ile eşleşir. Genel
  SQL sınıflandırıcısı ve yazma yolları değişmedi.

## Doğrulama
- **Birim/model** `tools/guild/test-startup-read.cpp` 147/147 (2208 sonuç×policy×errno×sonuç seti kombinasyonu bağımsız
  spesifikasyona karşı, libsql'in 37 hata türü, WAIT/BOUNDED/FATAL dizileri, 1 saatlik kesinti, log aralığı, durdurma, eski kod
  modeli); **mutasyon** 28/28; diğer 13 birim testi PASS.
- **Gerçek libsql entegrasyonu** (geçici MariaDB, yalnız test): normal, boş tablo, tek ve 4 ardışık 1317, sunucu 20 sn kapalı (2002,
  31. sn'de kendiliğinden toparlandı), 1146 hemen fatal, SIGTERM 2 sn içinde → 22/22. Araç repoda değil: `/root/acceptance/rb27/d23-impl/`.
- **Exact build:** `git archive` `d74d5f055`, dirty=0; db `4edbdac8…`, game `db8f35d3…`; uyarı seti `298bba8fb` ile aynı.
- **RB-27 AFTER** (exact `d74d5f055`, aynı fixture, F=16): 1317 → `GUILD_BOOT … waiting` → 1 sn sonra `read after 2 attempts` → 3 lonca
  → ancak sonra ana döngü. Refine 1: `Total 7654621`, DB 7.654.321 → **7.654.621**; üye ekle/çıkar kasaya dokunmadı; refine 2:
  `Total 7654921`, DB → **7.654.921**; `No guild` 0. Normal açılışta ilk denemede yükleme, bütün syserr boş, admin PASS.
- **Kanıtlanmadı:** game çekirdekleri çalışırken uzun DB beklemesi ve client zaman aşımı/yeniden bağlanma (**Unverified**: db ve game
  aynı MariaDB kullanıcısı/adresiyle bağlanıyor, game loncaları db'ye bağlanmadan önce okuyor; temiz izolasyon bulunamadı);
  BOUNDED/FATAL sınıfları VM'de denenmedi (birim + geçici MariaDB).

## Açık kalanlar (d23 dışı, kanıt seviyeleri korunarak)
- Runtime `Load(guild_id)` hatası (yalnız `GuildCreate`): yeni lonca haritaya girmez, kurucu eklenirken `TouchGuild` sıfır kayıt
  yaratır; yeni lonca zaten 0 altınla başladığı için değerler bugün tesadüfen doğru (kod; runtime'da denenmedi).
- `QueryRanking` (async) hatası: ranking boş kalır, güç/handikap sıra 20 ile hesaplanır (kod).
- d28/d24, g16, d33, d9 ayrı adaylar; `Start()` bağlantı döngüsünün 6 başarısız denemeden sonra devam etmesi ayrı Unverified aday.
- Yan gözlem (Unverified): `PayRefineFee`'de yatırma beklemesi doluyken lonca payı düşülmüyor ve oyuncu %90 ödüyor.

## Bir dahaki sefere tuzaklar
- Lonca penceresinin yatır/çek düğmeleri game'de kapalı; lonca kasasına para yalnız demirci ücreti ve savaş ödülüyle girer. Bu
  client düzeninde kasa alanı da yok (game tarafındaki kasa client'tan ölçülemez).
- Lonca demircisi ücreti `iCost × 5` (×3 yabancı imparatorluk), normal demirciden pahalı; 1800 beklemek yanlıştı.
- Yatırma karakter başına 5 dk bekleme tutar; ikinci refine'dan önce relog yoksa pay hiç gönderilmez.
- `KILL QUERY` bağlantıyı kapatmaz: aynı bağlantıdan gelen sonraki deneme aynı processlist id'sini taşır.
- `mariadb -e` kesilen bir ifadeden sonra kalanları çalıştırmaz (kilit bağlantıyla düşer); açık `UNLOCK` için stdin + `--force`.
