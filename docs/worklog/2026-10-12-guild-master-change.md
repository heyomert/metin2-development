# Lonca liderliği devri (A-17 d27 SHRINK): bayat ikinci devir, sonucu okunmayan UPDATE'ler, ACK'te `Load()` sıfırlaması

- **Tarih:** 2026-10-12
- **Tür:** düzeltme / karar
- **Alan:** server-src (game, db), server (quest)
- **Durum:** Aktif
- **PR / commit:** draft PR, dal `fix/d27-guild-master-shrink` (runtime kabulü RB-20 henüz koşulmadı)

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
- **Hızlı çift kullanım:** ikinci istek CAS'ta reddedilir ama ikinci yüzük tüketilmiş olur.
- **d27-b:** üç ifade tek transaction değil; yarım derece durumu (R1, R3 dahil).
- **D-8:** tüketim ile commit arasındaki pencere (`docs/engineering/db-standard.md`).
- **R5** ve R1–R4.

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
Başarı yolu önce/sonra: Bilinmiyor — runtime RB-20 (normal devir önce/sonra) henüz koşulmadı; birim testinde normal devir PASS
Kanıtlamadığı / kalan bilinmeyen: R5 ve AMBIGUOUS runtime'da üretilmedi; client'ın CHANGE_MEMBER_GRADE ile derece 1'i panelde
  göstermesi runtime'da görülecek; çekirdekler arası eşzamanlı devir runtime'da denenmedi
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
- **Runtime (RB-20): henüz koşulmadı** (kurulum ve fixture ayrı onay).

## Bir dahaki sefere tuzaklar
- `affected_rows` değişen satırdır: "değeri aynı" ile "satır yok" ayrılamaz; CAS'ta tam, derece UPDATE'inde değil.
- 71099 `ANTI_GIVE`: RB-20 fixture'ında yüzük ticaretle verilemez (GM `/i` ya da onaylı DB item satırı).
