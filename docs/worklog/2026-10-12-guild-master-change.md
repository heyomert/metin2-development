# Lonca liderliği devri (A-17 d27 SHRINK): bayat ikinci devir, sonucu okunmayan UPDATE'ler, ACK'te `Load()` sıfırlaması

- **Tarih:** 2026-10-12
- **Tür:** düzeltme / karar
- **Alan:** server-src (game, db), server (quest)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#33](https://github.com/heyomert/metin2-development/pull/33) (merge `ccd3c448`,
  2026-10-12; runtime'da test edilen exact head `3f37e9608`; RB-20 runtime **PASS**; fixture cleanup ve normal giriş PASS)

**Bu PR d27'nin final çözümü değil.** Kalıcı ve küçük parçaları (S1–S5) alıyor; transaction/op-id gerektirenler aşağıda
"Deferred" bölümünde açık kalıyor.

## Problem / hedef
Successor Ring (71099) ile lonca liderliği devri (`change_guild_master.quest` → `guild.change_master_with_limit` →
`CGuild::ChangeMasterTo` → `GD::REQ_CHANGE_GUILD_MASTER` → db `CGuildManager::ChangeMaster` → `DG::ACK_CHANGE_GUILD_MASTER`
→ game `CGuildManager::ChangeMaster`). Bulgular (kod, 2026-10-12 incelemeleri):
- **Yüzük iki kez siliniyordu:** `change_master()` içinde `ret == 3`'te ve çağıranda `true` dönünce (`pc.remove_item` tek
  adet siler, `game/questlua_pc.cpp:686`); iki yüzüğü olan oyuncu iki yüzük kaybediyordu.
- **db üç UPDATE'in sonucunu okumuyordu ve koşulsuz yazıyordu:** `UPDATE guild SET master=to WHERE id=g` ve iki `guild_member`
  derece UPDATE'i `pid` ile, lonca filtresi olmadan; her zaman `true` → ACK. Aynı eski lideri adlandıran ikinci bir istek
  (iki çekirdek, ya da ilk devir işlenmeden ikinci yüzük) lideri yeniden değiştiriyordu.
- **Liderin kendine devri** game'de engellenmiyordu (quest yalnız VID ile engelliyor).
- **ACK handler'ı `Load()` çağırıyordu:** `Initialize()` `m_data`'yı sıfırlıyor (seviye 1, master 0), asenkron yükleme cevap
  verene kadar `SaveLevel`/`SaveSkill`/`SendDBSkillUpdate` sıfırlanmış değeri DB'ye yazabiliyordu (bulgu c). Ardından
  `FuncQuery(... iter->second ...)` `if` dışında: lonca bellekte yoksa end-iterator dereference (bulgu d).

## Kök neden / kanıt
- `db/GuildManager.cpp` `ChangeMaster` (önceki hâli: üç `DirectQuery`, dönüş değerleri atılıyor, `return true`).
- `db/ClientManagerGuild.cpp:247-257`: ACK `idFrom = idTo = 0` ile bütün peer'lere.
- `game/guild_manager.cpp` `ChangeMaster`: `Load()` + `if` dışında end-iterator; `game/guild.cpp` `Load` → `Initialize`.
- Bağlantı `client_flag=0` (`libsql/AsyncSQL.cpp:368`): `affected_rows` **değişen** satır sayısıdır (CLIENT_FOUND_ROWS yok).
- Lider yetkisi game belleğinden okunuyor (`RequestDisband` `game/guild.cpp:1030`, savaş `game/cmd_general.cpp:1063, 1219`,
  `game/questlua_guild.cpp:368`); `SaveMember` bellekteki dereceyi DB'ye yazıyor (`game/guild.cpp:1617-1619`).
- Tek tüketici: `DG::ACK_CHANGE_GUILD_MASTER` yalnız `game/input_db.cpp:2148/2228`'de; client'ta yok.

## Karar: SHRINK
Önceki tasarım (d27-lite: per-guild in-flight, request id, STATE/RESULT ACK ayrımı, reconciliation read) dördüncü incelemede
reddedildi: geçici async mekanizmanın çoğu final hedefe (InnoDB + transaction + op-id, `docs/engineering/db-standard.md`)
göre çöpe gidecekti ve "kilitli okuma" autocommit=1 altında kanıtlanamadı. Yalnız kalıcı parçalar alındı.

## Reddedilen yaklaşımlar
- **AMBIGUOUS'ta dereceleri yine yazmak:** uygulanmamış CAS'ta lider değişmeden derece değişir (yeni yarım durum yolu).
- **AMBIGUOUS sonrası DB'den okuyup karar vermek:** başka bağlantıdan düz SELECT InnoDB'de yazmayı beklemez, eski commit
  edilmiş değeri görür; COMMIT belirsizliği 2b'nin işi.
- **Derece UPDATE'inde 0 satırı hata saymak:** `client_flag=0` ile değeri zaten aynı olan satır da 0 döner; bozulma kararı
  yalnız son durum kontrolünde.
- **CAS'a `EXISTS(to üyeliği)` eklemek:** üye silme db'de `AsyncQuery` (ayrı bağlantı, `db/ClientManagerGuild.cpp:88`), CAS
  ile sırası garanti değil; sahte güvence.
- **S5'te üç ayrı sorgu:** callback'ler arasında game döngüsü döner (`SaveMember` araya girer), biri düşerse karışık durum.
- **Üye bellekte var DB'de yoksa silmek / DB'de var bellekte yoksa eklemek:** üyelik ekleme/çıkarma akışlarının işi
  (`DG::GUILD_REMOVE_MEMBER` yayını); S5 bunlarla yarışırdı.
- **Eksik üyede master'ı da uygulamamak:** game yetkisi eski liderde, DB/CAS yenide kalır (iki doğruluk kaynağı).
- **Ring iadesi, quest bayrak korelasyonu, transaction:** op-id ve InnoDB gerektiriyor → deferred.

## Çözüm (S1–S5)
- **S1** quest: yüzük yalnız `71099.use` içinde, bir kez silinir.
- **S2** db: `UPDATE guild SET master=to WHERE id=g AND master=from` (compare-and-set). `guild.id` PK ve `from != to` olduğu
  için eşleşen satır = değişen satır; `MasterChanged` = APPLIED ve 1 satır. Dereceler yalnız bu durumda yazılır.
  APPLIED+0, NOT_DELIVERED, PERMANENT ve AMBIGUOUS'ta dereceler atlanır. ACK her durumda gider, tek anlamı "DB'den yenile";
  ACK artık `idFrom`/`idTo` taşır (paket düzeni aynı).
- **S3** db: derece UPDATE'leri `AND guild_id=g` ile (`to` başka loncaya geçtiyse oraya `grade=1` yazılmaz). Log: SQL hatası
  `sys_err`, 0 değişen satır bilgi (`sys_log`).
- **S4** game: `ChangeMasterTo` lidere devri reddeder (quest 2 döner, yüzük silinmez).
- **S5** game: ACK'te `Load()` yok. Tek ifade:
  `SELECT g.master, m.pid, m.grade FROM guild g LEFT JOIN guild_member m ON m.guild_id=g.id AND m.pid IN (from,to) WHERE g.id=?`
  (`IN` `ON`'da: üye yoksa da lonca satırı döner; `guild_member` PK(`guild_id`,`pid`) + UNIQUE(`pid`) → en fazla 2 satır).
  Sorgu başarısız ya da lonca satırı yoksa hiçbir şey uygulanmaz. Aksi hâlde tek callback'te: `master_pid` = DB; `from`/`to`
  hem bellekte hem DB'de ise derece = DB; değişen derece için `CHANGE_MEMBER_GRADE` paketi; ardından mevcut bilgi/derece
  paketleri. DB'ye yazma ve P2P yok. Lonca callback'te yeniden aranır (dağıtıldıysa yok sayılır); bulgu c ve d kapanır.
  Değişmezlik kontrolü yalnız log: lider `from`/`to` ise üye ve derece 1 olmalı, lider olmayan derece 1 olmamalı.
- Ortak kararlar `server-src/src/common/guild_master_change.h` (db + game aynı başlık).

## S5'in garantisi (sınırlı)
"Başarılı yenilemeden sonra `master_pid` ve hem bellekte hem DB'de olan `from`/`to` üyelerinin dereceleri, okuma anında DB'de
commit edilmiş değerdir." CAS APPLIED ise bu değer CAS'ı içerir (autocommit oturum kontrolü `AsyncSQL.cpp:384/453`, ACK OK
paketinden sonra; game bağlantısı tek worker, yenilemeler sırayla). CAS AMBIGUOUS ise **içermesi garanti değil** (R5).
Üyelik bu garantiye dahil değil.

## Residual'lar (bu PR'da çözülmedi)
| # | Risk | Durum |
|---|---|---|
| R-S5-1 | Üye bellekte var, DB'de yok (ya da tersi): bellek korunur, log | Bilinçli; üyelik ekleme/çıkarma akışlarının |
| R1 | Eski bellekten geri yazma: db derece UPDATE'i ile bir çekirdeğin yenilemesi arasında `from`/`to` için `SaveMember` (`OfferExp`, `ChangeMemberGeneral`, `ChangeMemberGrade`) eski dereceyi yazar | Önceden var (`Load` penceresi daha genişti); değişmezlik logu görür; D-8/transaction |
| R2 | Yetki gecikmesi: ACK'ten yenileme cevabına kadar eski lider bellekte yetkili | Önceden var (ACK öncesi pencere daha uzun); bugün `master_pid=0` yapılıyordu |
| R3 | Lider üye değil: `to` atılması CAS ile yarışabilir (atma bellekte yalnız lider derecesini engelliyor, `game/guild.cpp:215`) | Önceden var; değişmezlik logu; transaction (aynı bağlantı, sıralı) |
| R4 | ABA: CAS tazeliği değil o anki yetkiyi kontrol eder | Op-id |
| R5 | AMBIGUOUS CAS hâlâ çalışırken game düz SELECT'i (InnoDB, kilitsiz tutarlı okuma) eski lideri okur; CAS sonra commit olursa bellek eski, DB yeni lider | Önceden var (bugün `Load` aynı); d27-lite içinde güvenilir kapatılamaz; db AMBIGUOUS critical logu; sonraki yenileme/yeniden başlatma düzeltir; 2b |

## Deferred (transaction / op-id / D-8)
- **a — yüzük iadesi / sonuç korelasyonu:** yüzük DB sonucundan bağımsız tüketiliyor; devir uygulanmazsa yüzük kaybolur.
- **Quest bayrakları erken:** `change_guild_master.*` bayrakları istek gönderilince yazılıyor (`game/questlua_guild.cpp:407-413`).
- **Hızlı çift kullanım:** DB gecikmesi sırasında hızlı ikinci Successor Ring kullanımı CAS tarafından reddedilse bile ikinci
  yüzük tüketilebilir.
- **d27-b:** üç ifade tek transaction değil; yarım derece durumu (R1, R3 dahil). InnoDB'ye geçiş ve transaction için doğru
  referans `docs/engineering/db-standard.md` §7 adım 3–4 (şema yönetimi → ilk migration); A-28 karakter adı benzersizliği işi.
- **D-8:** tüketim ile commit arasındaki pencere (`docs/engineering/db-standard.md`).
- **R5** ve R1–R4.

## Merge sonrası kararlar (2026-10-12, A-43 salt-okunur analizleri)
Kod `ccd3c448` üzerinde okundu; bu bölümdeki hiçbir karar kod değiştirmedi.

**Mevcut akış (yüzük ve istek):** quest `change_master` → `ChangeMasterTo` `GD::REQ_CHANGE_GUILD_MASTER`'ı game tamponuna yazar →
quest `pc.remove_item(71099)` → item yok edilir, `GD::ITEM_DESTROY` aynı tampona (`change_guild_master.quest:44-45`,
`game/item_manager.cpp:531-565`). Tampon io fazında yazılır, kısmi yazma mümkün; bağlantı koparsa `Reset()` gönderilmemiş baytları
atar (`game/desc.cpp:266-297`, `game/desc_client.cpp:297-313`). db'de CAS `direct` bağlantıda senkron; yüzük DELETE'i önbellek
`OnFlush` ile `main` worker'da (`db/Cache.cpp:45-62`); d29 tipi iade `AsyncQuery` ile `async` worker'da (`db/DBManager.cpp:89-157`).

**(a) "Önce tüket + `item_award` iadesi" uygulanmayacak.** Failure matrix: kalıcı DELETE ile iade INSERT'i farklı DB yollarında,
aralarında atomiklik ya da sıra garantisi yok. DELETE kalıcı olmazsa (db çökmesi, DELETE AMBIGUOUS ya da PERMANENT) ve iade
yazılırsa yeniden başlatmadan sonra iki yüzük olur; bugün aynı DELETE hatası yüzüğü geri getirip kaybı telafi ediyor. Mevcut sıra
(önce istek) ile "yalnız istek ulaştı" durumu da iadeyle dupe üretir. `item_award` teslimi idempotent değil: `taken_time`
UPDATE'i asenkron ve sonucu yok sayılıyor (`db/ItemAwardManager.cpp:95-117`, `db/ClientManager.cpp:2630`), kaybolursa db yeniden
başlatılınca tekrar teslim edilir (A-27). D27 isteğinde login yok; d29'da login'i game gönderiyor. db bağlantısı yokken istek
düşürülüyor (`game/desc_client.cpp:241-245`), bu yolda db tarafı iade de mümkün değil. Mevcut kayıp açığını daha tehlikeli bir
dupe açığına çevirmemek için reddedildi; tam çözüm sonraki 2b / InnoDB / işlem korelasyonu çalışmasına bağlı. Karşılaştırılan diğer
seçenekler (sonuç gelince tüketme, rezerve item + sonuç ACK, db'nin item satırını devirle birlikte yönetmesi, işlem defteri) paket
ya da şema değişikliği istiyor ve D-8 / 2b ile iç içe; bu turda uygulanmadı.

**(b) uykuda, çözülmedi.** Bayraklar sonuçtan önce yazılıyor ama bugün davranış üretmiyor: quest bütün değerleri 0 geçiyor
(`change_master(s, 40, 0, 0, 0, true)`); `be_other_leader` yalnız 6. argüman false iken okunuyor (`questlua_guild.cpp:386-389`);
`be_other_member` yalnız `LC_IsCanada()` dalında okunuyor, o fonksiyon her zaman false (`game/locale_service.cpp:1329`);
`resign_limit` hiçbir yerde okunmuyor. Quest değerleri ya da argümanları değişirse yeniden değerlendirilmeli.

**(c) açık; game tarafı pending (G) incelendi, uygulanmadı.** DB gecikmesi sırasında hızlı ikinci Successor Ring kullanımı CAS
tarafından reddedilse bile ikinci yüzük tüketilebilir. G (istek beklerken ikinci kullanımı game'de reddetmek) yalnız aynı
çekirdekteki dar durumu kapsıyor; (a)'yı, çekirdek değişimini, AMBIGUOUS/R5'i ve zaman aşımından uzun DB beklemelerini kapsamıyor.
Güvenli bir G için gerekenler: `CGuild` içinde pending, yenilemenin bütün çıkışlarında `from`/`to` korelasyonlu temizleme
(ACK geldiğinde değil, bellek yenilendiğinde), db yeniden bağlanınca temizleme (ACK kaybolabilir; db loncayı tanımıyorsa ACK hiç
gelmez), monoton zaman aşımı (değeri kanıtla seçilemiyor: RB-20'de 31,9 sn bekleme ölçüldü), quest'te yeni dönüş kodu ve 15
`translate*.lua` dosyasında yeni mesaj, birim testi ve RB-20 tekrarı. Bu maliyet kapsadığı dar residual için şu aşamada uygun
görülmedi.

**R1–R3 küçük iş değil.**
- R1: `SaveMember`'dan dereceyi çıkarmak DB geri yazımını keser ama bellekteki derece `GD::GUILD_CHANGE_MEMBER_DATA` ile diğer
  çekirdeklere de yayılıyor: `OfferExp` (`game/guild.cpp:993-1001`), her seviye atlamada `LevelChange` (`:1622-1639`) ve
  `ChangeMemberGrade` (`:1209-1217`); karşı çekirdekte `ChangeMemberData` dereceyi belleğe yazıyor (`:1659-1668`).
- R2: `RequestDisband` `dwInfo=0` gönderiyor ve db sonucundan önce arsayı temizliyor (`game/guild.cpp:1028-1040`); db
  `GuildDisband` master doğrulamadan asenkron DELETE'ler çalıştırıyor (`db/ClientManagerGuild.cpp:115-133`).
- R3: üye silmeyi `DirectQuery`'ye almak db ana thread'ini blokluyor (RB-20'de kilitle 31,9 sn duruş), oyuncu tetiklemeli bir
  yol (A-41 yüzeyi); `DirectQuery` tekrar denemiyor, `AsyncQuery` geçici hatayı tekrar deniyor → yeni bir hata yolu.

**Yan bulgu (Unverified, A-44):** `ITEM_DESTROY` başlığı soket kontrolü olmadan tampona yazılıyor, gövdesi soket yoksa düşüyor;
yeniden bağlanma sonrası etkisi doğrulanmadı.

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Yüksek (item tüketimi, lonca yetkisi, çekirdekler arası ACK, game+db çifti, quest)
Etkilenen: quest change_guild_master; db CGuildManager::ChangeMaster, CClientManager::GuildChangeMaster; game CGuild::ChangeMasterTo,
  CGuildManager::ChangeMaster/OnChangeMasterRefresh, CGuild::ApplyMasterChangeRefresh/__RefreshMemberGrade, CInputDB::GuildChangeMaster
Bağlı sistemler: lonca yetki kontrolleri (dağıtma, savaş, quest), SaveMember yazımları, lonca paneli paketleri (INFO, grade, CHANGE_MEMBER_GRADE)
Regresyon riski: normal devirde DB ve bellek aynı sonuca gelir (birim testi); ACK sonrası lonca seviyesi/becerisi artık sıfırlanmaz;
  kendine devir ret 2 mesajı (quest normalde VID ile önce engelliyor). Runtime: RB-20 ile doğrulanacak
Crash riski: azalır — end-iterator dereference kalktı; callback lonca kimliğiyle yeniden arar (dağıtılmış loncada `this` kullanılmaz);
  NULL üye sütunları kontrol ediliyor
Yük: devir başına 1 ek SELECT her çekirdekte (önceden Load: 3 SELECT + SELECT 1); ihmal edilebilir, nadir işlem
Güvenlik/exploit: bayat ikinci devir kapandı (CAS); client girdisi değişmedi; kendine devir sunucuda reddediliyor
Ekonomi/dupe: çift yüzük silme kapandı; yüzük kaybı (a) ve çift kullanım kaybı açık (deferred); yeni kayıp yolu yok
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket düzeni değişmedi; mevcut loncalar etkilenmez
Rollback: game+db çifti birlikte `.prev`'e (kurulum sözleşmesi), quest object'i önceki main'den yeniden derlenir
Test: tools/guild/test-guild-master-change.cpp 39/39; mevcut lonca testleri 6/6, 24/24; izole game+db derleme 0 hata, 372 uyarı
  (değişmedi), değişen dosyalarda uyarı yok; qc 0 (fonksiyonda remove_item 0, 71099.use'da 1)
Monitoring/log: db `GUILD_CHANGE_MASTER:` applied/not applied/failed (pid ile, ad yok); game refresh failed, inconsistent DB state
  (anomalies bitmask), member has no DB row, ACK without members (sürüm uyumsuzluğu)
Panel/agent teşhisi: syserr satırları kalıcı (T-1 arşivi); ayrı sayaç yok (A-40 kapsamı)
Doküman: worklog, status, roadmap (A-17, A-43), db-step2a audit d27 satırı, regression-baseline RB-20, change-impact §7
Teknik borç: deferred maddeler A-43'te; S5'in derece paketi döngüsü ChangeMemberGrade ile benzer (bilinçli; o fonksiyon DB'ye yazıyor)
Alternatif değerlendirildi mi: evet — d27-lite (async in-flight/request id) ve InnoDB'yi beklemek; SHRINK seçildi
Başarı yolu önce/sonra: RB-20 normal devir aynı senaryoyla BEFORE (c5c20caa3) ve AFTER (3f37e9608) koşuldu: ikisinde de devir
  uygulandı; AFTER'da yüzük 1 kez tüketildi, Load() yok, client relogsuz güncellendi (Doğrulama)
Kanıtlamadığı / kalan bilinmeyen: bayat yarışın BEFORE kontrollü karşılaştırması, AMBIGUOUS, R5, R1–R3 yarışları, S4 sunucu yolu,
  gerçek yarışta guild_id filtresi, gold ve sıfırdan farklı skill alanının korunması, A-43'ün hiçbir maddesi (Doğrulama)
Regresyon ailesi (§7): RB-01, RB-06, RB-16, RB-20
```

## Karışık sürüm
- Eski game + yeni db: eski handler alanları okumaz, `Load()` (eski davranış, sıfırlama penceresi dahil); CAS aktif.
- Yeni game + eski db: ACK `(0,0)` → yalnız master yenilenir, dereceler eski kalır ve `SaveMember` onları geri yazabilir;
  `ACK without members` `sys_err`. Desteklenmeyen birleşim: kurulum game+db çiftini birlikte kurar
  (`deploy/freebsd/m2dev-install-binaries.sh:73`).

## Doğrulama
- Birim: `tools/guild/test-guild-master-change.cpp` 39/39 (normal devir, bayat ikinci istek, NOT_DELIVERED/PERMANENT, iki
  AMBIGUOUS hâli, iki yarım derece hâli, üçüncü lider, ABA, `to` silinmiş, üye bellekte yok, eski db ACK'i, `from == to`,
  0/1/2 satır). Test VM'de ayrı dizinde (`c++ -std=c++20 -Wall -Wextra`, uyarı yok).
- İzole game+db derleme (test VM, servis dışı dizin): 0 hata, 372 uyarı (önceki derlemelerle aynı), değişen dosyalarda uyarı yok.
- `qc change_guild_master.quest`: 0.
- **Runtime RB-20 (test VM, 2026-10-12): PASS** (kullanıcı kabulü). Kanıt `/root/acceptance/d27/` (`SUMMARY.txt`, `before/`,
  `after/`; snapshot'lar salt-okunur `d27-snap.sh` ile).
  - **Ortam:** BEFORE `c5c20caa3` (game `e0ba1471…`, db `1258f61d…`), lonca 12 `D27Old`. AFTER exact head `3f37e9608`
    (`3f37e96085c342090382dbb883ce72380fde5e25`), `src=archive dirty=0 policy=test-vm`, game `9810b103…`, db `a48b15a5…`, game+db
    çift olarak; önceki çift `.prev.20261012T094512Z.18118`; quest `qc` 0 (fonksiyonda `remove_item` 0, `71099.use`'da 1; önceki
    dosyalar `quest-prev/` SHA ile), lonca 13 `D27New`. Consistent yedekler: `m2dev-20261012T092447Z` (R1), `…094221Z` (R2),
    `…102101Z` (R3). Fixture: `D27Lead` 27, `D27Heir` 28, `D27Peer` 29 (normal oyuncu hesapları), geçici gmlist satırları.
  - **Normal devir, başta 2 yüzük:** BEFORE'da aynı anda **iki** `QUEST remove a item vnum 71099` satırı, **0** yüzük kaldı. AFTER'da
    **bir** silme satırı, **1** yüzük kaldı.
  - **Master ve dereceler (AFTER):** db `applied guild=13 from=27 to=28`, `pid=28 grade=1 changed=1`, `pid=27 grade=15 changed=1`;
    DB master 28, Heir 1, Lead 15, Peer 15. BEFORE'da da DB sonucu aynı biçimdeydi (master 28, Heir 1, Lead 15).
  - **`Load()`:** BEFORE'da ACK anında ch1 core1/core2/core3 ve ch99 core1'de `GUILD: loading guild id 12`; AFTER'da ACK anında bu
    satır yok. AFTER'da lonca seviyesi 2, exp 10000, skill_point 1, ladder_point 1000 DB'de ve panelde (seviye 2, tecrübe 1000000)
    devirden önce ve sonra aynı.
  - **Client (relogsuz):** AFTER'da yeni liderin üye listesinde Heir "Leader", Lead/Peer "Member" ve "Savaş İlanı" düğmesi;
    eski liderde düğme yok. BEFORE'da üye listesi ancak "karakter değiştir" sonrası düzeldi (eski kod derece paketi göndermiyor).
  - **Dört çekirdekte senkron:** AFTER devirde ch1 core1/core2/core3 ve ch99 core1 aynı milisaniyelerde `master 27 -> 28`;
    bayat istek adımında dördü `master 28 -> 27`. `/gstate D27New` → `GuildMasterPID: 27` core3'te (üç karakter) ve core1'de
    (Peer harita 43'te).
  - **Eski lider / kendine devir (AFTER):** eski lider yüzüğü kullanınca "lider değil", yüzük durdu; Heir kendi adını girince quest
    reddetti ("You already are the guild leader"), yüzük durdu; ikisinde de db'ye istek gitmedi.
  - **Bayat ikinci istek (yalnız AFTER, 40 sn satır kilidi, ROLLBACK):** CAS 31.857 ms kilitte bekledi (örneklemede `Updating`),
    sonra `applied guild=13 from=28 to=27` (iki derece `changed=1`); bayat istek **`not applied guild=13 from=28 to=29 (master is
    no longer from)`**. DB master 27, Lead 1, Heir 15, Peer 15 (değişmedi). Çekirdeklerde ikinci yenileme `master is 27, neither 28
    nor 29 (a later change)`; tutarsızlık logu yok. **İkinci yüzük yine tüketildi** (Heir 3 → 1): **A-43 (c), açık.** Boş adla
    kapatılan iki deneme yüzük harcamadı.
  - **Kilit kaynaklı iki db syserr satırı (kontrollü test yan etkisi, FAIL sebebi değil):** `[SLOW-DB] DirectQuery took 31857 ms
    family=update.guild` ve `heart_idle losing 31 seconds (lag occured)`. db ana thread'i kilit süresince bekledi (planda
    öngörüldü). Timeout, bağlantı kaybı ya da AMBIGUOUS yok, CAS APPLIED döndü; game core3 geç pulse 0, `users_local=3` düşmedi,
    client'ta donma yok. Satırlar `db/log/syserr_2026-10-12_13-20-57.log` arşivinde.
  - **Fixture dışı veri:** her snapshot'ta `guild` 2 satır `391c90b9…`, `guild_member` 2 satır `8e4ffc0a…`, `guild_grade` 30 satır
    `f9afe65d…` (değişmedi).
  - **Kalıcılık:** relog sonrası ve R3 (durdur → önbellek boşaltma → başlat) sonrası DB, çekirdek belleği (`/gstate` 27) ve üç
    client aynı; durdurulmuş DB'de 71099: Lead 1, Heir 1, Peer 0 (client ile aynı).
  - **Normal başarı yolu logları:** game/db syserr'de yeni satır yok (yukarıdaki iki kilit satırı dışında); AFTER boyunca
    `GUILD_CHANGE_MASTER` tutarsızlık/hata satırı 0; 2026-10-12 için `sql_failures` dosyası oluşmadı.
  - **Plandan sapmalar:** ilk archive Windows `autocrlf` ile CRLF çıktı, dokümante prosedürle (`core.autocrlf=false`) yeniden
    alınıp derlendi ve kuruldu; gmlist yetkisi HIGH_WIZARD yerine GOD (`/item` GOD istiyor); dağıtılan BEFORE loncası nedeniyle
    Heir ve Peer'de `/setqf guild_manage.new_withdraw_time 0` (bekleme varsayılanı 1 gün). Hepsi kullanıcı onaylı.
- **Runtime'da kanıtlanmayanlar (açık):** bayat yarışın BEFORE kontrollü karşılaştırması yapılmadı (kilit yalnız AFTER'da);
  AMBIGUOUS; R5; R1–R3 yarışları; S4'ün sunucu tarafı yolu (quest kendine devri daha önce engelliyor; kanıt kod + birim);
  gerçek yarışta `guild_id` filtresi (runtime yalnız başka loncaya yan etki olmadığını gösteriyor); gold (0 kaldı) ve sıfırdan
  farklı skill alanının korunması (beceri harcanmadı, `skill` sıfır); **A-43'ün hiçbir maddesi** (a iade/korelasyon, b erken
  bayraklar, c çift kullanım kaybı, d27-b atomiklik, D-8, R1–R5) bu koşuyla kapanmadı.
- **Fixture cleanup (test VM, 2026-10-12): PASS.** Servis durduruldu, consistent yedek `m2dev-20261012T104415Z`; yalnız fixture
  kimlikleriyle: gmlist 3, `player` 3 (pid 27–29), `item` 5, `quest` 91, lonca 13 (+3 üye, 15 derece), `player_index`'te 3 slot
  sıfırlandı (hesaplar ve diğer karakterleri duruyor), `mark_index`'ten `13 1` satırı (`mark_0.tga` değişmedi). Fixture dışı
  `guild`/`guild_member`/`guild_grade`/`player`/`item`/`account` parmak izleri öncesiyle aynı; normal client girişi (pr2a) PASS;
  yeni syserr ve `sql_failures` yok. Kanıt `/root/acceptance/d27/cleanup/`; RB-20 kanıtı, yedekler ve önceki binary çifti tutuluyor.

## Bir dahaki sefere tuzaklar
- `affected_rows` değişen satırdır: "değeri aynı" ile "satır yok" ayrılamaz; CAS'ta tam, derece UPDATE'inde değil.
- 71099 `ANTI_GIVE`: RB-20 fixture'ında yüzük ticaretle verilemez; karakter kendine `/item 71099` (GOD yetkisi; GM sırası
  `LOW_WIZARD < WIZARD < HIGH_WIZARD < GOD < IMPLEMENTOR`, `common/length.h`). `/item 71099 2` değil, tek tek (ANTI_STACK).
- gmlist değişikliği `/reload a` (IMPLEMENTOR) ile yüklenir; karakter relog eder.
- Dağıtılan loncanın üyelerine `guild_manage.new_withdraw_time` yazılır; `guild_withdraw_delay` DB'de yoksa game varsayılanı 1 gün
  (`game/questmanager.cpp:141`), bu yüzden aynı karakterler 1 gün davet edilemez.
- `/set` hedefi yalnız aynı çekirdekte arar; önce `/warp <ad>`.
- Windows'tan `git archive` için `-c core.autocrlf=false` şart (`docs/build-and-run.md`), yoksa kaynaklar CRLF çıkar.
