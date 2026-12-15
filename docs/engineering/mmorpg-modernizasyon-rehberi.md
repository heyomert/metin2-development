# Metin2'de mevcut oyun davranışını koruyarak modernizasyon

14 Aralık 2026 · Teknik araştırma ve karar önerisi · Oyun kodu, sunucu ayarları ve veritabanı değişmedi.

**Öneri.** Önce iki oyunculu ticaretin ve tek kullanımlık işlemlerin sonucunu doğrulayacak testler oluştur. C++20 oyun döngüsünü koru. Yeni ekonomi kararlarını tek yetkili yazma yolunda topla. Yönetim, okuma ve raporlamayı bağımsız geliştirebileceğin sınırlar oluştur. Bir dil veya servis değişikliği için gidereceği ölçülmüş sorunu, yeni arıza biçimini ve geri dönüş yolunu birlikte belirt.

**Kanıt sınırı.** İncelenen taban `d4bf17b22`, PR #48 (`3b71c8d93`) ile aynı oyun kodunu içeriyor. Kaynak yolları repo köküne göre verildi. A-60, A-52 ve A-58/A-61 sonuçları ayrı yerel çalışmalara ait. Bu belgelerle birlikte ana dala uygulama kodu eklenmedi. Kod, yerel test ve geçmiş VM kabulü ayrı kanıtlardır. Aşağıdaki dış kaynaklar örnek veya API sözleşmesidir. Bu projede çalışan bir özellik ya da kapasite kanıtı sayılmaz. Öneriler yeni ürün kararı veya kurulmuş servis anlamına gelmez.

## 1. Korumamız gereken davranış

Blizzard, WoW Classic için eski içerik ve veriyi modern kodda çalıştırırken eski istemciyi karşılaştırma amacıyla kullandı. Veri biçimi değişince aynı değerlerin oyunda aynı sonucu vermediği örnekler kaydetti. [Blizzard geliştirme özeti](https://news.blizzard.com/en-us/article/22646759/restoring-history-creating-wow-classic-panel-recap) ve [prototipin teknik geçmişi](https://news.blizzard.com/en-us/article/21881587/dev-watercooler-world-of-warcraft-classic).

Bizde referans, kaynaktan derlenmiş son kabul edilen client, onunla uyumlu game/db, quest çıktısı, proto ve aynı başlangıç verisidir. Hazır upstream exe ile sonuçları karıştırma. Bir hata düzeltilirken korunacak başarı yolunu ve bilerek değişecek hatalı davranışı iki ayrı beklenti olarak yaz. Eski sürümdeki her sonucu otomatik doğru kabul etme.

| Oyuncunun yaptığı işlem | Değişmemesi gereken sonuç | Yan akış ve kanıt |
|---|---|---|
| İki oyuncu item ve yang takas eder | Bir item aynı anda tek yerde, iki bakiye toplamı tanımlı ücretler dışında aynı | Çanta dolu, iptal, iki tarafa farklı sırada disconnect, warp, tekrar giriş. RB-04/06/10/11/12. İki oyuncu ve DB birlikte kontrol edilir. |
| Depoya eşya koyar ve hemen çıkar | Hesap deposu ile karakter envanteri arasında tek sahip | Kapanış, süreli eşya, yeniden giriş ve farklı karakterle depo. RB-05/06/13, A-60 dalında RB-32. |
| Görevi teslim eder | Görev adımı, tüketim ve ödül aynı mantıksal karara bağlı | İkinci diyalog, eksik tercüme, yeniden giriş, kesinti. RB-09/10/24. Yalnız quest bayrağı yeterli kanıt sağlamaz. |
| Liderliği devreder | Başarılı devirde bir yüzük tüketilir. Kesin rette yüzük kalır. Belirsiz sonuçta ikinci karar üretilmez. | Önceki ve yeni liderin dereceleri, diğer çekirdekler ve relog birlikte doğrulanır. RB-20 ve A-43. |
| Bahis yapar | Bir ücret, bir bahis, en fazla bir hak ediş ve tek teslim | Aynı hesap, ikinci karakter, iade, kazanan, kaybeden, çökme ve tekrar deneme. RB-17/28/29/30. Gerçek kazanan teslimi hâlâ açık. |
| Harita veya ekran modu değiştirir | Doğru karakter, aynı item süreleri, okunabilir metin, doğru görüntü | CH99 geçişi, Türkçe karakterler, uzun isimler, alt-tab, farklı çözünürlükler. RB-01/11 ve görsel karşılaştırma. |

[Mevcut regresyon senaryoları](regression-baseline.md) ve [değişiklik etki analizi](change-impact.md). Bazı satırlar mevcut RB kapsamını genişleten önerilerdir.

## 2. Mevcut teknoloji ve geçiş sırası

| Katman | Bu projede doğrulanan | Öneri ve kabul ölçütü |
|---|---|---|
| Oyun ve db | `server-src/CMakeLists.txt:4–9,64–72` ile `client-src/CMakeLists.txt:5–9,40–48` C++20 ve isteğe bağlı ASan ayarı içeriyor. | Önce mevcut sınırlar içinde sahipliği, kaynak ömrünü ve hata sonucunu açıklaştır. İlk aday süreli item, bağlantı kapanışı ve gecikmiş callback. Ayrı tanılama derlemesinde ASan çalıştır. Normal ve tanılama derlemelerinin performanslarını ayrı raporla. [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines) · [Clang ASan](https://clang.llvm.org/docs/AddressSanitizer.html) |
| Client Python | `client-src/extern/include/python/patchlevel.h:20–27` 3.14.3, `extern/library/Python/CMakeLists.txt:1–6` python314_static.lib, `src/UserInterface/CMakeLists.txt:36` Python hedefi. `src/ScriptLib/PythonUtils.h:98–103` PyInt isimlerini PyLong'a çeviriyor. | Başlıklardaki sürüm ile çalışan exe'nin sürümünü ayrı doğrula. C API, metin/bayt dönüşümü, nesne ömrü ve modül kaydını sınamadan eski isimleri topluca değiştirme. [CPython ABI](https://docs.python.org/3.14/c-api/stable.html) · [Thread state](https://docs.python.org/3.14/c-api/threads.html) |
| Quest | `server-src/src/game/CMakeLists.txt:14` liblua bağlıyor. `liblua/include/lua.h:17` Lua 5.0.3. `game/questlua.cpp:455–458,533–560,794` başlatma, dosya yükleme ve coroutine devamı. | İlk adım mevcut derleyiciyle aynı davranışı ölçmek. Yeni Lua sürümünü ayrı test ortamında karşılaştır. Tablo uzunluğu, sıralama, sayılar, boolean, diyalogdan devam ve hata yolunu kontrol et. [Lua 5.0](https://www.lua.org/manual/5.0/manual.html) · [5.0 → 5.1 uyumsuzlukları](https://www.lua.org/manual/5.1/manual.html#7) |
| Paketler | `server-src/src/db/GDFrameRules.h:4–20` iç paket boyutlarını C++ tiplerine bağlıyor. A-50 bağlantı sonrası çerçeveleri doğruluyor. | Yeni özelliklerde alan kimliği, boyut, sıra ve sürüm için karşılıklı test yaz. Uyumsuz game/db çiftini birlikte değiştir. Yeni servis arabiriminde alan numarası tekrar kullanımını yasaklamak yararlı. [Protobuf tasarım kuralları](https://protobuf.dev/best-practices/dos-donts/) mevcut özel paket biçimine otomatik uyumluluk kazandırmaz. |
| Servis | A-61 yerel dalında `server/service_state.py` ve `deploy/freebsd/rc.d/m2dev` tam, eksik ve durmuş durumu ayırıyor. | Süreç canlılığı, dünyaya girişe hazır olma ve ekonominin yazmaya hazır olması ayrı sonuçlar olmalı. VM'de açılış, SIGHUP, eksik çekirdek ve yedek kapısı sınanmalı. [FreeBSD rc betikleri](https://docs.freebsd.org/en/articles/rc-scripting/) |

**Quest etki alanı ölçümü.** Kaynakta `server/share/locale/english/quest/locale_list` içindeki 239 dosya okundu. Her satırda ilk `--` sonrasını dışarıda bırakıp fonksiyon adı ve açılış parantezi arandı. Sonuçlar sözdizimi taramasıdır. Her eşleşmenin çalıştığı veya hata olduğu sonucunu vermez.

| Aranan kullanım | Eşleşen satır | Farklı quest |
|---|---:|---:|
| `table.getn` | 75 | 19 |
| `table.foreachi` | 10 | 6 |
| `table.foreach` | 3 | 2 |
| `math.mod` | 10 | 8 |
| Dört kullanımın birleşimi | 98 | 27 |
| `pc.changegold` veya `pc.remove_item` | 363 | 142 |

Örnek olarak `guild_war_bet.quest:15–59` liste ve seçim hesabında birden çok eski fonksiyon kullanıyor. Aynı quest'in 65–68. satırları ekonomik sonucu başlatıyor. Bu yüzden dil geçişi ile ekonomi değişikliğini ayrı sınamak gerekir. EVE ekibi de Python geçişini ara aşamalarda test sunucusuna taşıdığını anlatıyor. [CCP teknik yazısı](https://www.eveonline.com/news/view/the-move-to-python-3-begins).

## 3. Ekonomi için en önemli mimari karar

```text
Client isteği
  → game doğrular ve işlem için sunucu kimliği üretir
  → kalıcı niyet onayı gelene kadar aynı kaynakta ikinci işlem bekler
  → db yetkili sahipliği ve beklenen sürümü denetler
  → ekonomik etkiler + işlem sonucu aynı transaction içinde kesinleşir
  → game onaylanmış sonucu uygular ve kullanıcıya bildirir
  → gerekiyorsa raporlama olayı aynı transaction içindeki outbox'tan çıkar
```

Bu hedef tasarımdır. A-52 dalındaki model, geçici dosyalarda iki ayrı SQLite deposuyla karar davranışını sınar. Gerçek game/db akışına bağlı değildir.

- **İşlem kimliği** aynı talebin iki kez uygulanmasını önler. Tekrar aynı sonucu döndürmeli. Aynı kimlik ve farklı içerik hata olmalı. Yeni bir talep farklı kimlik alır. Yetkiyi sunucu doğrular. [AWS Builders' Library](https://aws.amazon.com/builders-library/making-retries-safe-with-idempotent-APIs/).
- **Sürüm ve sahiplik** eski bir kaydın yeni oyuncu durumunu ezmesini önler. Başka bir kimlik taşıyan gecikmiş kayıt da reddedilmelidir. Aynı hesaptaki karakterler için depo hesabı, kişisel envanter için karakter, ortak işlemde her iki taraf ayrı ayrı kontrol edilir. [PlayFab ETag yaklaşımı](https://learn.microsoft.com/en-us/xbox/playfab/economy-monetization/economy-v2/tutorials/etags-and-concurrency-control).
- **İş kuralının benzersizliği** üçüncü korumadır. İki farklı talep kimliğiyle aynı savaş ve hesaba ikinci bahis açılamamalı. `server/sql/player.sql:242–248` anahtarı savaş ve login birlikte. `item_award:449–467` tablosunda aynı işleme bağlı ikinci ödemeyi önleyecek kalıcı işlem anahtarı bu dökümde görünmüyor. [PlayFab toplu işlem sözleşmesi](https://learn.microsoft.com/en-us/rest/api/playfab/economy/inventory/execute-inventory-operations?view=playfab-rest) tekrar önleme kimliklerinin sınırlı ömrünü de belirtir. Burada saklama süresi açık tasarım kararıdır.
- **Kesinti politikası** kullanıcının kararı uyarınca yeni ekonomik işlemleri durdurur. Sadece socket açıldığı için işlemler açılmaz. Bekleyen sonuçlar, oturum ve önbellek sürümleri doğrulandıktan sonra devam edilir. Yarım kalmış bir isteği başarısız sayıp ikinci ödeme veya iade üretme.
- **Niyet ile yayın farklıdır.** Önce kaydedilen yerel niyet, uzaktaki ekonomik değişikliğin sonucunu garanti etmez. Bir olayı dış servise güvenilir göndermek için ilgili durum ve gönderilecek olay aynı yetkili DB işlemi içinde kaydedilebilir. Tekrar teslim ve sıralama tüketicide ayrıca çözülür. [AWS transactional outbox](https://docs.aws.amazon.com/prescriptive-guidance/latest/cloud-design-patterns/transactional-outbox.html).

### MariaDB'de atlanmaması gereken üç ayrıntı

1. [Aria'da TRANSACTIONAL](https://mariadb.com/docs/server/server-usage/storage-engines/aria/aria-storage-engine) tabloya çökme dayanımı sağlayabilir. Birden fazla ifadeyi tek işlem olarak geri alabilme güvencesi vermez. Repo dökümünde `guild_member`, `item_award`, `player`, `safebox` Aria (`server/sql/player.sql:199,467,1052,1248`). Kurulu VM motorları ayrıca doğrulanmalı.
2. [InnoDB kilit bekleme zaman aşımı](https://mariadb.com/docs/server/server-usage/storage-engines/innodb/innodb-system-variables#innodb_lock_wait_timeout) varsayılan davranışta hata veren ifadeyi geri alabilir, önceki ifadeler işlemde kalabilir. İkinci adımı zaman aşımına uğrayan bir ödeme testinde hata sonrası aynı bağlantıda tüm işlemin geri alındığı kanıtlanmalı. Bağlantı COMMIT sırasında koparsa önce kalıcı sonuç araştırılmalı.
3. [ALTER TABLE gibi DDL ifadeleri](https://mariadb.com/docs/server/reference/sql-statements/transactions/sql-statements-that-cause-an-implicit-commit) örtük commit oluşturabilir. Şema geçişi ayrı bakım işidir. Yedek geri yükleme provası, satır içeriği karşılaştırması, uyumlu binary çifti ve geri dönüş planı gerekir. [Projenin DB standardı](db-standard.md).

**Ek test önerisi.** Aynı oyuncu üzerinde eski cache flush geciktirilsin. Yeni ticaret kararı kesinleştikten sonra eski flush sonuçlansın. Eşya tek yerde ve yeni sahibinde kalmalı. İşlem kaydı tek başına bu testi geçirmez. `server-src/src/db/Cache.cpp:110,188` ayrı DELETE ve REPLACE yollarına, `ClientManager.cpp:1414–1470,1886–1905` depo ve önbelleksiz yollarına sahip. Tek tek yazıcıları aynı sürüm kuralına almak gerekir.


## 4. Açık kaynak MMORPG'lerden aktarılabilecek kararlar

İncelenen sürümler bağlantılardaki commit'lere sabitlendi. Bu örneklerde önemli olan çağıran kod ile işlemi gerçekten yapan katmanın birlikte okunması.

| Kaynak | Kodun gösterdiği | Metin2'ye uygulanışı |
|---|---|---|
| [AzerothCore ticaret](https://github.com/azerothcore/azerothcore-wotlk/blob/b5a1e2eed4afddb494bb65a2cff86ed6efb20ce5/src/server/game/Handlers/TradeHandler.cpp#L696-L718) ve [DatabaseWorkerPool](https://github.com/azerothcore/azerothcore-wotlk/blob/b5a1e2eed4afddb494bb65a2cff86ed6efb20ce5/src/server/database/Database/DatabaseWorkerPool.cpp#L248-L268) | Aynı DB yolunda iki oyuncunun envanteri ve altını tek işlemde toplanıyor. Ayrı realm yolunda iki işlem var. `CommitTransaction` işi kuyruğa veriyor. Çağrıdan sonra ticaret sonucu gönderiliyor. | İki tarafı beraber kaydetme fikri yararlı. Kuyruğa kabul, kalıcı commit kanıtı sağlamaz. A-52 için yanıtı kaybolan commit de çözülebilmeli. |
| [TrinityCore MapUpdater](https://github.com/TrinityCore/TrinityCore/blob/8e791d03e7a85dbe130f9002014e918ed9293b94/src/server/game/Maps/MapUpdater.cpp#L68-L96) | Harita işleri sıraya alınıyor. Bekleyen iş sayısı ve tamamlanma noktası izleniyor. | Paralellikten önce harita sınırını geçen oyuncu, grup, lonca ve event'in hangi aşamada yeni sahibine geçtiğini belirle. En yavaş haritanın diğerlerini ne kadar beklettiğini ölç. |
| [The Forgotten Server görev döngüsü](https://github.com/otland/forgottenserver/blob/2beaf08038b49bd4b428bd53a2cffa80279253a9/src/tasks.cpp#L17-L62) | Bekleyen liste kilit altında taşınıyor. Görevler kilit bırakıldıktan sonra yürütülüyor. Süresi geçmiş görevler atlanabiliyor. | Süresi dolmuş görsel bildirim atlanabilir. Bekleyen item devri, ödeme veya iade için kalıcı sonucun sorgulanması gerekir. |

**İlk karşılaştırma örneği iki oyunculu takas.** `server-src/src/game/exchange.cpp:450,474–475,545–565` içinde eşya kaydı, yang değişikliği, bağlantı kontrolü, iki taraf için sıralı `Done()`, koşullu `Save()` ve başarı bildirimleri görülüyor. O noktada iki tarafı kapsayan kalıcı sonuç onayı görünmüyor. Tek başına bu gözlem eşya çoğalması veya kaybı kanıtlamaz. [A-27 denetimindeki](economy-atomicity-audit.md) aday akış için aşağıdaki test önerilir.

1. Aynı başlangıç verisiyle, iki oyuncunun eşya kimliklerini, konumlarını, adetlerini ve yang bakiyelerini kaydet. Ücret ve tüketim kurallarını önceden belirt.
2. Mevcut başarıyı ve iptali kaydet. Yeni karar modelini aynı girdide yalnız karşılaştırma için çalıştır. İkinci bir DB yazımı, oyuncu mesajı veya ödül üretme.
3. Niyet kaydından önce, iki tarafın etkileri arasında, commit öncesi, commit sonrası yanıt öncesi ve yeniden giriş sırasında kes. Tekrar denemeyi hem aynı hem farklı oturumdan yap.
4. Kesin rette iki taraf da eski durumda kalmalı. Başarıda iki taraf da yeni durumda olmalı. Sonuç belirsizken ilgili kaynaklar kilitli kalmalı ve kurtarma süresi izlenmeli. Başarıdan sonra eski bir cache yazımı sonucu değiştirmemeli. Kararı iki oyuncu ekranı, yetkili kayıt, bekleyen işler ve sonraki oturumdan doğrula.

## 5. Dinamik kurallar ve yeni servis sınırı

[Mevcut mimari](../architecture.md) ve [panel taslağı](admin-panel-db-observability.md) başlangıç noktası. [AWS kademeli geçiş yaklaşımı](https://docs.aws.amazon.com/prescriptive-guidance/latest/modernization-decomposing-monoliths/strangler-fig.html) bağımsız bir sorumluluğu ayırma fikri veriyor. Burada her oyun adımına uzaktan servis çağrısı eklemek, servis gecikmesini doğrudan oyuna taşır.

- **game** hareket, savaş, mesafe, sahiplik ve anlık kuralların yetkisini korur. `server-src/src/game/main.cpp:625–671` oyun döngüsüdür. `server-src/src/libsql/AsyncSQL.cpp:577,707–775` tarafında zaten işçi yolu var. Yeni bir arka plan işi için değişmez veri, oturum kimliği ve sürüm gönder. Geri dönüşte karakteri yeniden bul ve oturumu doğrula. İşçiye ham karakter işaretçisi bırakma.
- **db** kalıcı alanların tek yazma sorumlusu olacak şekilde evrilmeli. İlgili cache ve kayıt sürümü birlikte yönetilmeli. Yönetim servisinden çevrimiçi oyuncu satırına doğrudan yazım bu kuralı bozar. İleride yetkili bir yönetim komutu gerekirse aynı doğrulama, kayıt ve uzlaştırma yolundan geçmeli.
- **İlk bağımsız servis adayı** kritik açıklar kapandıktan sonra salt okunur izleme. Yerel ölçümleri sınırlı sıklıkta tüketen, durduğunda oyunu durdurmayan bir uygulama. I/O ağırlıklı bir prototip için [Python asyncio](https://docs.python.org/3.14/library/asyncio.html) değerlendirilebilir. Ayrı binary dağıtımı gerekiyorsa [Go'nun platform tablosu](https://go.dev/doc/install/source) üzerinden hedef FreeBSD sürümü, mimari ve bağımlılıkları doğrulanmalı. Kararı aynı yük altında bellek, gecikme, paketleme ve bakım maliyeti belirlesin.
- **Yeni altyapı için kanıt** ölçülen darboğaz, ayrı ölçekleme ihtiyacı veya arıza yalıtımı. Redis, mesaj kuyruğu ya da yeni bir veri deposu eklenirse kesinti halinde kaydın sahibinin kim olduğu, biriken iş üst sınırı ve yeniden oynatma sırası önceden açıklanmalı.

### Örnek tasarım — etkinlik ödülünü sürümleyerek değiştirmek

Örneğin bir etkinliğin ödül katsayısı değişecek. Kural dosyası tip, aralık, başlangıç/bitiş, sürüm ve içerik özetiyle doğrulanır. İlgili çekirdekler aynı sürümü yüklediğini bildirene kadar yeni etkinlik açılmaz. Talep kabul edildiğinde işlem o sürüme bağlanır. Yeniden denemede o anki katsayıyla ödül tekrar hesaplanmaz. Hatalı dağıtımda yeni talepler durdurulur, önceki geçerli sürüme dönülür. Tamamlanan ödüller için ayrı inceleme gerekir.

Geçersiz ayar için son doğrulanmış ve hâlâ geçerli sürüm kullanılır. Bu da yoksa ilgili yeni ekonomik işlem kapalı kalır. Değişikliği kim, ne zaman, hangi sürümden hangi sürüme yaptı kaydedilir. Paket düzeni, DB şeması ve çalışmakta olan quest'in durum biçimi bu mekanizma ile değiştirilmez. [OpenFeature tipli değerlendirme](https://openfeature.dev/specification/sections/flag-evaluation/) ve [Google SRE yapılandırma tasarımı](https://sre.google/workbook/configuration-design/) bu ayrım için başvuru kaynaklarıdır. Sürümü işleme bağlamak projeye özgü öneridir.

## 6. Yük, regresyon ve geri dönüş

CCP'nin [Fleet Fight Notification](https://www.eveonline.com/news/view/fleet-fight-notification-tool) uygulaması, kalabalığın hangi sistemde toplanacağını önceden bilmenin önemini gösteriyor. [Google SRE aşırı yük rehberi](https://sre.google/sre-book/handling-overload/) de farklı isteklerin aynı maliyette olmadığını anlatıyor.

Bizde `server/channels.py:1–19` CH1–4 için üçer çekirdek ve ortak CH99 tanımlıyor. `server/share/conf/game.txt:8` ve `server-src/src/game/main.cpp:522,636,671` üzerinden 60 pulse/sn yaklaşık 16,67 ms nominal aralığa karşılık gelir. Bu sayı uçtan uca gecikme hedefi değildir. [Yol haritasındaki](../roadmap.md) 2.000 eşzamanlı bağlantı hedefi ve 2.500–3.000 bağlantılık yük senaryosu ölçülmüş kapasite sayılmamalı. [Önceki tek istemci deneyi](../worklog/2026-10-11-guild-create-intent-a29.md) de eşzamanlı oyuncu kapasitesini göstermez.

| Aynı sürüm ve veriyle karşılaştırılacak senaryolar | Ölçülecek sonuç |
|---|---|
| Eşit dağılım, tek pazar haritası, CH99'da yoğun etkinlik | Çekirdek başına pulse süresi ve gecikme dağılımı, en uzun bekleme, oyuncu eylemi yanıt süresi |
| Warp, yeniden giriş, karakter değişimi, yoğun depo ve ticaret | Kuyruk derinliği ve en eski işin yaşı, SQL bekleme süresi, hatalı oturuma teslim, belirsiz işlem sayısı |
| Bağlantı kaybı, yeniden bağlanma, ayrı yedek penceresi | Yeni işlemlerin durması, bekleyenlerin uzlaşma süresi, çift uygulama ve kayıp sayısı, normale dönüş süresi |

p95/p99 için süre örnekleri veya uygun histogram gerekir. Tek maksimum değerden yüzdelik hesaplama. [Prometheus ölçüm önerileri](https://prometheus.io/docs/practices/naming/) doğrultusunda etiketleri çekirdek, işlem türü ve sonuç gibi sınırlı kümelerden seç. Oyuncu, item ve işlem kimliği metrik etiketi olmamalı. [Mevcut kayıtlar](../monitoring.md) hangi alanların bugün bulunduğunu gösteriyor.

**Önerilen yayın sırası**

1. Kapsamı [etki analizi](change-impact.md) ile seç. Aynı başlangıç durumunda eski ve yeni sürümü çalıştır. Rastgele seçim, saat ve olay sırası için tekrarlanabilir girdiler kullan.
2. Taşınabilir C++ testlerini kademeli olarak [CTest](https://cmake.org/cmake/help/latest/command/add_test.html) altında topla. Mevcut komut ile yeni çalıştırıcının aynı testleri gerçekten bulduğunu doğrula. Sıfır test keşfi başarı sayılmamalı.
3. Yerel model, motor üzerinde kesinti testi, FreeBSD game/db ve kaynaktan derlenmiş Windows client kabulü ayrı sonuçlar olsun. Bu araştırmada VM veya gerçek DB kullanılmadı.
4. Uyumsuz game/db paketlerini aynı dünyada karıştırma. Önce izole veri kopyasında eski ve yeni sürümü karşılaştır. [Google SRE kademeli yayın](https://sre.google/workbook/canarying-releases/) fikrini ancak veri ve protokol uyumu kanıtlıysa sınırlı oyuncu grubuna uygula. Ortak ekonomi farklı gruplar arasında etki taşıyabilir.
5. Çift ödeme, kayıp eşya, yanlış sahip veya doğrulanamayan başarı görülürse yayını durdur. Gecikme sınırlarını önceki sürümün aynı yükteki ölçümüne göre önceden belirle. Binary geri dönüşü tamamlanmış ekonomik kayıtları geri almaz. Uyumlu kayıt biçimi ve bekleyen işlemleri okuyabilen sürüm hazır olmalı.


## 7. Araştırmada bulunan iki bağımsız konu

### A-62

**Çekirdek kimliği çakışmasında geçen süre sistem saatine bağlı.** Aynı kimliğin eski bağlantısı açık görünürken farklı açılış kimliğiyle BOOT veya SETUP gelmesi gerekir. Aynı açılış kimliğiyle yeniden bağlantıda karar süreye bakmadan veriliyor.

- `server-src/src/db/Peer.cpp:14` ve `ClientManager.cpp:2410` son alımı `time(0)` ile tutuyor. `ClientManager.cpp:361,1213,1654–1675` karşılaştırma anını aynı şekilde alıyor. `ItemIDLedger.h:85,94–102` fark en az 15 saniye ise eski bağlantının yazma yetkisini kesiyor.
- `tools/db/test-item-id-ledger.cpp:318–323` normal sınırları kapsıyor. Bu araştırmada gerçek başlıkla ayrı bir yerel MSVC C++20 testi çalıştırıldı. Sistem saati değiştirilmedi. Yeniden üretmek için `item_id_ledger::IdentityClash(true, 4, 100, 5, 100 + elapsed + shift)` çağrısının sonucunu aşağıdaki beklentiyle karşılaştır. Tüm süreler saniye cinsinden.

| Geçen süre | Saat değişimi | Beklenen | Gerçek sonuç |
|---:|---:|---|---|
| 1 | 0 | Yeni bağlantıyı reddet | Beklendiği gibi |
| 14 | 0 | Yeni bağlantıyı reddet | Beklendiği gibi |
| 15 | 0 | Eski bağlantının yazma hakkını kes | Beklendiği gibi |
| 1 | +20 | Yeni bağlantıyı reddet | Eski bağlantının yazma hakkını kesti |
| 16 | −20 | Eski bağlantının yazma hakkını kes | Yeni bağlantıyı reddetti |

**Kanıt sınırı.** Test karar fonksiyonunu kapsıyor. VM'de bu çakışmanın yaşandığı, iki çekirdeğin aynı anda yazabildiği veya veri kaybı oluştuğu doğrulanmadı. A-56'daki saat kayması ile bu testteki ani saat sıçraması farklı olaylar.

**Düzeltme adayı.** Sürecin içinde son alımı ve karşılaştırmayı aynı monoton saatten al. Süreyi saniyeye erken yuvarlamadan karşılaştır. Log ve takvim tarihlerini ayrı tut. `server-src/src/libsql/AsyncSQL.cpp:865–870` içinde `steady_clock` örneği var. [C++ çalışma taslağı](https://eel.is/c++draft/time.clock.steady) ve [FreeBSD clock_gettime](https://man.freebsd.org/cgi/man.cgi?query=clock_gettime&sektion=2). Saat kaynağından karara kadar test et. Aynı nonce, farklı nonce, ilk bağlantı, 15 saniyenin hemen altı ve üstü, eski bağlantıdan gelen gecikmiş yazım ve RB-31 tekrar edilmeli. Yalnız sayı alan fonksiyonun testi saat kaynağının değiştiğini ispatlayamaz.

### A-63

**Client 9Ex aygıtıyla eski durum sorgusunu kullanıyor.** `client-src/src/EterLib/GrpDevice.cpp:323,443` 9Ex oluşturuyor. `src/UserInterface/PythonApplication.cpp:443–450,478` cihaz kaybı, kurtarma ve görüntü akışını çağırıyor. `src/EterLib/GrpScreen.cpp:629–660,722–731` ve `GrpDevice.cpp:248` içinde eski sorgu ve sunum yolu görülüyor.

Microsoft'a göre 9Ex'te `TestCooperativeLevel` her zaman `S_OK` döndürür. [CheckDeviceState](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9ex-checkdevicestate) çağrısını her karede yapmak önerilmiyor. Belgede önerilen akış `PresentEx` hatasına bağlı. İncelenen kod `Present` kullanıyor. [Direct3D cihaz kaybı davranışı](https://learn.microsoft.com/en-us/windows/win32/direct3d9/lost-devices).

**Kanıt sınırı ve test.** Siyah ekran veya oyuncu şikâyeti doğrulanmadı. [Önceki font kabulü](../worklog/2026-10-05-font-gdi-render.md) korunmalı. Önce pencere ve tam ekran, küçültme, alt-tab, monitör ve çözünürlük geçişinde sunum sonuçlarını kaydet. Kurtarma sonrasında font, gölge, doku, UI ve kare süresini karşılaştır. Sonra 9Ex'e uygun durum ve kaynak ömrü yönetimine karar ver.

## 8. Bir sonraki düzeltmede kullanılacak kısa araştırma kaydı

- **Davranış** hangi oyuncu işlemi, önceki kabul, korunacak başarı, beklenen yeni hata sonucu ve yan akışlar?
- **Yerel kanıt** aktif çağrı yolu, flag, paket, kayıt sahibi, son yazıcı, sürüm ve ilgili RB senaryoları hangileri?
- **Dış kanıt** kullanılan sürüm için resmî API ne garanti ediyor? Açık kaynak örneği hangi commit'te, hangi varsayımla çalışıyor? Aynı varsayım burada geçerli mi?
- **Deney** eski ve yeni sürüm aynı girdide ne üretti? Kesinti, tekrar, gecikmiş iş, başka çekirdek ve geri dönüş nasıl sınandı?
- **Karar** başarı hangi kanıtla ilan edilecek, hangi sonuçta durulacak, neler doğrulanmadı?

Bu kayıt mevcut etki analizine eklenebilir. Öncelik A-52/A-60/A-61 için eksik kabulleri tamamlamak, A-62'yi ayrı ele almak ve A-27 için çift taraflı ticaret modelini sınamak. A-63 oyuncu etkisi ayrıca ölçülmeli. [Yol haritasındaki](../roadmap.md) diğer kritik ve yüksek işler yeni özellik ve panel geliştirmesinden önce ele alınır.

## A-64

### x64 uyumluluğu ve sayısal veri bütünlüğü

**Açık · 15 Aralık 2026.** [Yol haritası](../roadmap.md) Faz 2.4. Yönetim servisi, Admin Panel ve yeni özelliklerden
önce aşağıdaki incelemeyi ve [RB-33](regression-baseline.md#rb-33) kabulünü tamamla. Bu karar grafik API'sini
değiştirmeyi veya her kimliği 64 bite taşımayı gerektirmiyor.

### Başlangıç kanıtı

- **Program mimarisi.** 14 Aralık yerel ön kontrolünde iki masaüstü çalışma ağacındaki `Metin2.exe`, `config.exe`,
  `PackMaker.exe` ve `qc.exe` için PE makine kodu `0x8664`, başlık `0x20b` görüldü. Depodaki `qc` ELF64 x86-64.
  Eski çalışma ağacındaki `DumpProto.exe` ve taranan Windows kütüphaneleri de x64. Bu, VM'deki kurulu
  `game`, `db`, `qc` ve MariaDB süreçlerinin mimarisini ya da her dönüşümün doğru olduğunu kanıtlamaz.
- **Sabit genişlik.** [Upstream server değişikliği](https://github.com/d1str4ught/m2dev-server-src/commit/08043416c5f2e07532820f332b8f9a0595ddd780)
  ve [client değişikliği](https://github.com/d1str4ught/m2dev-client-src/commit/71ba5e0c9b75704af29577a6b76053ddf83403bd)
  paket alanlarını açıkça sabitliyor. `server-src/src/game/dungeon.h:17,204` zindan kimliği için 32 bit seçimini belgeliyor.
  `server-src/src/common/tables.h:69–82` ve `server-src/src/db/GDFrameRules.h:46–47` birlikte okunmalı.
  `TPlayerItem` boyutu game ve db arasındaki kayıt paketinin kabulünü etkiliyor.
- **Adresler.** [Upstream Lua düzeltmesi](https://github.com/d1str4ught/m2dev-server-src/commit/581605e6fdde6ceee03bbcfea1484079ca95cfd1)
  ve [client düzeltmesi](https://github.com/d1str4ught/m2dev-client-src/commit/61a04096ee8f9a753a98c8b10097f6e5979fbd90)
  adres kaybını ele alıyor. Yerel karşılıklar `server-src/src/game/questmanager.cpp:1608,1623` ve
  `client-src/src/EterBase/Singleton.h:14,55`. [Windows veri modeli](https://learn.microsoft.com/en-us/windows/win32/winprog64/abstract-data-models)
  nedeniyle x64'te de `long` üzerinden adres taşıma varsayımına güvenme.

### İnceleme listesi

| Alan | Denetlenecek sınırlar | Gereken kanıt |
|---|---|---|
| Derleme ve kurulum | Windows client, araçlar, bağlı kütüphaneler, FreeBSD game/db/qc ve MariaDB | Derleme hedefi ve kullanılan dosyanın yolu, sürümü, mimarisi ve özeti. Kurulu dosyayı depodaki kopyadan ayrı kaydet. |
| Bellek ve dil geçişleri | İşaretçi, tanıtıcı, `size_t`, dosya boyu, Python ve Lua bağları | Daraltma, adres ve hassasiyet kaybı kontrolleri. İki platformda ilgili derleyici uyarıları ve sınır testleri. |
| Paketler ve kayıt | Client ↔ game ↔ db ↔ SQL, önbellek, proto ve dosya biçimleri | Üreten ve okuyan tarafta alan sırası, genişlik, işaret, hizalama ve örnek değerler. Etkilenen eski kayıtları okuma ve geri dönüş deneyi. |
| Ekonomi ve kimlikler | Yang, fiyat × adet, ödül, item ve karakter kimlikleri, tahsis blokları | Ara hesap dahil geçerli aralık, gerçek üretim hızı ve kalan kapasite. Ölçüm yoksa tükenme tarihi çıkarma. |
| Zaman ve tanılama | Saniye, milisaniye, süreli item, tarih, sayaç ve log biçimleri | Birim ve tarih sınırları, sayaç taşması, biçim belirtecinin gerçek türle uyumu. A-62 saat kaynağı ayrıca doğrulanır. |

**Örnek inceleme.** `server/sql/player.sql:328,457` içinde `item.id` işaretsiz, `item_award.item_id` işaretli INT.
Ödül için ayrılan aralık `server/share/conf/db.txt:17` içinde 2.000.000.000–2.100.000.000.
`server-src/src/db/ClientManager.cpp:836,884,898–913,3360–3386` bu aralığı kontrol edip tahsis edilen kimliği
`ItemAwardManager.cpp:96–118` yoluna taşıyor. Mevcut üst sınır [işaretli INT sınırına](https://mariadb.com/docs/server/reference/data-types/numeric-data-types/int)
sığıyor. Aralık değişirse yeniden doğrula. Bu fark tek başına kayıp kanıtı sağlamaz.
[Önceki A-51 değerlendirmesi](../worklog/2026-11-30-a51-item-id-ledger.md) ve A-27 teslim testleri birlikte ele alınmalı.

### Kapanış

Her satır için sürüm, aktif çağrı yolu, geçerli aralık, test sonucu ve kalan belirsizliği kaydet. Her alan için karar ver.

- **Koru** — Geçerli değerler bütün katmanlarda korunuyor.
- **İzle** — Bugünkü sınır yeterli. Kalan kapasiteyi, ölçümü ve yeniden değerlendirme eşiğini belirt.
- **Düzelt** — Kayıp, taşma veya uyumsuzluk doğrulandı. [Etki analizi](change-impact.md) §6a ile ilişkilendir,
  kök nedeni düzelt, eski ve yeni sürüm sonuçlarını kaydet. Paket ve şema değişikliği ayrı onaya tabidir.

Denetim kapsamı, kurulu hedeflerin doğrulaması, RB-33 ve doğrulanan kusurların düzeltme testleri tamamlanmadan
A-64 kapanmaz. Test edilmemiş bir alanı “izle” olarak geçme. Sonuçları ve kanıt bağlantılarını yol haritasına işle.
