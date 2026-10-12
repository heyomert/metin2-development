# Karakter seçiminde isim değiştirme UPDATE sonucunu okumadan başarı gönderiyordu (A-17 d16)

- **Tarih:** 2026-10-13
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#35](https://github.com/heyomert/metin2-development/pull/35) (merge `e80cebd2f`,
  2026-10-13; runtime'da test edilen kod `1a10c04c4`; RB-22 runtime **PASS**, 2026-10-12/13)

## Problem / hedef
`player.change_name=1` olan karakter, seçim ekranında yeni ad seçmeden oynanamıyor (`introselect.py:376-382`,
`game/input_login.cpp:203-208`). Bu yol ileride sunucu birleştirme ya da zorunlu yeniden adlandırma için kullanılabilecek kalıcı
bir mekanizma; kaldırılmadı, doğru hâle getirildi. Bugün `change_name=1`'i yazan normal bir yol yok (yalnız liste sorguları okuyor,
`db/ClientManagerLogin.cpp:183, 189, 371, 377`); bayrak operatör tarafından elle verilir.

## Kök neden / kanıt
- Zincir: client `CG::CHANGE_NAME {index, name}` → game `CInputLogin::ChangeName` (sunucu tarafı `bChangeName` kapısı,
  `check_name`; İngilizcede yalnız harf/rakam; pid sunucunun slotundan) → `GD::CHANGE_NAME` → db `QUERY_CHANGE_NAME` → başarıda
  `DG::CHANGE_NAME` → game hesap tablosu kopyası + `GC::CHANGE_NAME`; hatada `DG::PLAYER_CREATE_FAILED/ALREADY` →
  `GC::PLAYER_CREATE_FAILURE` → client seçim ekranında `OnCreateFailure`.
- db `UPDATE player SET name, change_name=0 WHERE id` sonucunu okumuyor, her durumda `DG::CHANGE_NAME` gönderiyordu. Game kapısı
  cevap gelene kadar açık kaldığından değiştirilmiş client'ın ikinci isteği adı tekrar değiştirebiliyordu.
- RB-22 BEFORE: UPDATE başarısız oldu, client sahte başarı gösterdi, karakter seçilince yükleme ekranında takıldı (aşağıda).

## Reddedilen yaklaşımlar
- **Ayrı önbellek işi:** önbelleği canlı karakterde liste adı önbellekten alıyor ve `bChangeName`'i 0'a zorluyor
  (`ClientManagerLogin.cpp:264-284`); isim penceresi yalnız önbellek yokken açılıyor, bayrak 1 kaldıkça yükleme engelleniyor. Normal
  akışta önbellek bu pid'i tutamıyor; yalnız savunma kontrolü eklendi. (Analizdeki ilk "d16-c" iddiası bu kanıtla düzeltildi.)
- **g19 ile ortak kod:** kural tek satır; `game/change_name_result.h` game'e ait, paylaşmak g19 kodunu taşımayı gerektirirdi.
- **Messenger temizliği ve `log.change_name`:** ad anahtarlı yan etkiler (g19 yapıyor) ayrı iş (d16-b, roadmap A-46).
- **Hata enjeksiyonu için `KILL QUERY`:** UPDATE'i AMBIGUOUS bırakır; ada özel `BEFORE UPDATE` trigger'ı daha kesin ve dar.

## Çözüm
- UPDATE `... WHERE id=? AND change_name=1` (compare-and-set): tekrar eden istek bayrağı 0 bulur, değiştirmez.
- Yalnız APPLIED + 1 değişen satır başarı (bayrak 1 → 0 satırı her zaman değiştirir). APPLIED + 0, NOT_DELIVERED, PERMANENT ve
  AMBIGUOUS → `PLAYER_CREATE_FAILED` (client'ta mevcut "geçersiz ad" mesajı, bayrak 1 kalır, tekrar denenebilir). PERMANENT 1062 →
  `PLAYER_CREATE_ALREADY` ("ad kullanımda"); `player.name` UNIQUE olunca (A-28) anlam kazanır, bugün UNIQUE index yok.
- db bu pid için oyuncu önbelleği tutuyorsa yeniden adlandırma reddedilir (normal akışta olmaz).
- Hata yolunda tek `sys_err` (pid, adım, sonuç, errno, etkilenen satır; ad ve SQL metni yok). Kararlar `common/select_rename_result.h`.
- Paket, enum, game, client, quest ve şema değişmedi; ad kontrolü SELECT'i (2a ile zaten güvenli) aynı.

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Orta-düşük (db tek fonksiyon; yol bugün uykuda, change_name=1'i yazan yok)
Etkilenen: db CClientManager::QUERY_CHANGE_NAME; yeni common/select_rename_result.h
Bağlı sistemler: karakter seçim ekranı (introselect.py), game ChangeName/CharacterSelect kapıları, db oyuncu önbelleği
Regresyon riski: normal yeniden adlandırma ve "ad kullanımda" aynı (RB-22 A1/A3); başarısız UPDATE artık doğru hata
Crash riski: Etkilenmiyor — DirectQuery hiç null dönmüyor, başarısız sonuçta Get() geçerli
Yük: başarı yolunda aynı; bir bellek araması (önbellek) eklendi
Güvenlik/exploit: değiştirilmiş client'ın çift isteği compare-and-set ile reddediliyor (birim testi)
Ekonomi/dupe: Etkilenmiyor — item/ücret yok
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket değişmedi
Rollback: game+db çifti birlikte .prev'e
Test: birim 24/24, ilgili birim testleri değişmedi, izole build, RB-22 runtime (aşağıda)
Monitoring/log: hata yolunda tek sys_err; 2a SQL hata defteri zaten kaydediyor
Panel/agent teşhisi: syserr kalıcı (T-1); ayrı sayaç yok (A-40)
Doküman: worklog, regression-baseline RB-22, change-impact §7, status, roadmap A-17/A-28/A-45/A-46, audit d16 satırı
Teknik borç: d16-b (A-46); dil dosyasında kırpık hata metni (A-45)
Alternatif değerlendirildi mi: evet — ayrı önbellek işi, g19 ile ortak kod (yukarıda)
Başarı yolu önce/sonra: RB-22: normal pencere ve "ad kullanımda" BEFORE ve AFTER aynı; AFTER normal yeniden adlandırma + relog
Kanıtlamadığı / kalan bilinmeyen: aşağıda "Runtime'da kanıtlanmayanlar"
Regresyon ailesi (§7): RB-01, RB-06, RB-15, RB-22
```

## Doğrulama
- **Birim:** `tools/change-name/test-select-rename-result.cpp` 24/24 (karar tablosu; düzeltme öncesi/sonrası modeli: başarısız UPDATE
  öncesi "değişti" denirken DB eski adda, sonrası başarısız ve bayrak 1; çift istek öncesi iki kez yeniden adlandırıyordu, sonrası
  yalnız ilki uygulanıyor; satır yok → başarısız; önbellek varsa ret). İlgili birim testleri değişmedi: change-name 13,
  player-load-guard 30, player-load-pending 17, change-empire-guard 30, guild-master-change 39, guild-create-logic 6,
  guild-create-intent 24.
- **İzole game+db build:** 0 hata, 372 uyarı (değişmedi), değişen dosyalarda uyarı yok. Repoda CI yok.
- **Runtime RB-22 (test VM, 2026-10-12/13): PASS.** BEFORE `06b477feb` (`server-src` = `main` `e336d6cb3`); AFTER exact
  `1a10c04c4711d5196765e180a452b41c7da379ac` (`src=archive dirty=0 policy=test-vm`, game `3c02022a…`, db `65e60046…`, önceki çift
  `.prev.20261012T205231Z.34774`). Kanıt `/root/acceptance/d16/` (`SUMMARY.txt`). Fixture: hesap 5 (`pr2c`), test için açılan
  `D16Char` (pid 32), `change_name=1` servis dururken verildi. Enjeksiyon: yalnız `D16Fail`'e geçişi reddeden `BEFORE UPDATE`
  trigger'ı (`SIGNAL 45000`, errno 1644), kullanılmadan önce fixture satırında doğrulandı (hedef ad reddedildi, başka UPDATE geçti).
  Consistent yedekler `m2dev-20261012T204312Z`, `…205215Z`, `…210051Z`.

  | Senaryo | BEFORE | AFTER |
  |---|---|---|
  | Zorunlu isim penceresi | açıldı | açıldı |
  | Kullanılan ad (`Test`) | "ad kullanımda", DB değişmedi | aynı |
  | UPDATE hatası (`D16Fail`) | UPDATE başarısız (1644); client **"ad değiştirildi"**, listede sahte `D16Fail`; DB `D16Char`, `change_name=1`; "Başla" → client yeniden bağlandı, game seçimi cevapsız reddetti (`name must be changed`) → **yükleme ekranında takıldı** | hata mesajı, liste `D16Char`; DB `D16Char`, `change_name=1`; "Başla" isim penceresini yeniden açtı; `CHANGE_NAME_SELECT: failed pid=32 step=update result=permanent errno=1644 affected=0` |
  | Hata kaldırıldıktan sonra tekrar | — | "ad değiştirildi"; DB `D16Fail`, `change_name=0`; `[PLAYER_LOAD] Load from PlayerDB pid[32]`, `ENTERGAME: D16Fail` |
  | Relog | — | liste `D16Fail`, pencere açılmadı, oyunda `D16Fail` (yükleme önbellekten, ad yeni) |

  - **Test kaynaklı diagnostikler:** db SQL hata defterinde `family=update.player errno=1644` (BEFORE 1, AFTER 1) ve AsyncSQL
    `failed` satırları yalnız trigger'dan. AFTER'daki `CHANGE_NAME_SELECT: failed` ürünün beklenen logu.
  - **Cleanup PASS:** fixture karakteri (item 1, quest 6) ve hesap 5 slotu (`0,0,0,0`, empire 3) silindi; trigger test sırasında
    kaldırıldı (0). Fixture dışı `player`/`item`/`quest`/`guild`/`guild_member`/`messenger_list`/diğer `player_index`/`account`/
    `log.change_name` parmak izleri başlangıçla aynı; hesap 5 depo kaydı değişmedi.
  - **Temizlik sonrası normal giriş PASS:** admin `LOGIN_BY_KEY` → karakter seçimi → `ENTERGAME: [SA]Admin`; syserr yalnız açılış.
  - Test VM'de PR #35 çifti (`1a10c04c4`) kurulu; merge `e80cebd2f` ile `main`'de.
- **Runtime'da kanıtlanmayanlar (yalnız birim testi):** çift istek (gerçek client göndermiyor), AMBIGUOUS, 1062 duplicate (UNIQUE index
  yok), önbellek savunması (normal akışta erişilemez).
- **Ayrı aday (d16 dışı, PR #35'i bloklamaz):** client dil dosyasında `SELECT_CHANGE_FAILURE_STRANGE_NAME` kırpık: `tr` yalnız `Bunu`,
  `en` yalnız `That` (`client/assets/locale/locale/tr/locale_game.txt:501`, `en/locale_game.txt:499`); AFTER hata mesajı bu yüzden yarım
  görünüyor (roadmap A-45).

## Bir dahaki sefere tuzaklar
- Önbelleği canlı karakterde `change_name=1` yok sayılır (liste önbellekten, bayrak 0'a zorlanır); bayrak servis dururken verilmeli.
- Seçim ekranında "Başla" client'ı yeniden bağlar; game'in hesap tablosu DB'den yeniden okunur, sahte başarıdan sonra bayrak 1 geri gelir.
- `mysql -e` ile `BEGIN…END` trigger'ı bölünür; `DELIMITER` içeren dosyadan yükle. ssh içinde tek tırnaklı komutta SQL tırnakları silinir.
