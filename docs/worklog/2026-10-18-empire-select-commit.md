# İmparatorluk seçimi, DB yazılmadan oturumda başarı sayılıyordu (A-17 d2)

- **Tarih:** 2026-10-18
- **Tür:** düzeltme / karar
- **Alan:** server-src (db, game)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#39](https://github.com/heyomert/metin2-development/pull/39) (merge `aa7f6f182`, 2026-10-18; kod `298bba8fb`;
  RB-26 BEFORE/AFTER, b2 ve NOOP regresyonu runtime **PASS**, 2026-10-18)

## Problem / hedef
Yeni bir hesap imparatorluk seçtiğinde `player_index.empire` UPDATE'i başarısız olursa oyuncu bunu görmüyordu: oturum seçilen
imparatorlukla devam ediyor, karakter o imparatorluğun başlangıcında oluşuyor, ama DB eski değerde (yeni hesapta 0) kalıyordu.
Sonraki girişte normal client, karakteri olan hesapta karakter listesi yerine yeniden imparatorluk seçimi açıyordu. Ana sorun
oturum ile DB'nin ayrışması (state desync).

## Kök neden / kanıt
- **db** (`QUERY_EMPIRE_SELECT`, `main` `2df90a227`): UPDATE'in sonucu okunmuyor, game'e her durumda istenen imparatorluk dönüyordu;
  ardından hesabın karakterleri (`SELECT pid…` + karakter başına `UPDATE player`) yeni köye taşınıyordu.
- **game:** cevabı koşulsuz uyguluyordu (`input_db.cpp` `EmpireSelect`); client'tan 0'ı kabul ediyordu (`EMPIRE_MAX_NUM <= bEmpire`
  yalnız ≥4'ü reddediyor); karakter kontrolünü yalnız `r.bEmpire != 0` iken yapıyordu, yani imparatorluk 0 + karakterli hesapta yeni
  seçime izin veriyordu.
- **client:** seçimden hemen sonra (cevabı beklemeden) oluşturma ekranına geçiyor (`introempire.py:254-256`); imparatorluk 0 gelince
  karakterli hesapta da karakter listesi yerine seçim penceresi açıyor (`PythonNetworkStreamPhaseSelect.cpp:21-26`).
- **RB-26 BEFORE** (kurulu `3b1b961457b2`, `pr2c` imparatorluğu 0, yalnız hesap 5'in imparatorluk değişimini reddeden trigger, 1644):
  `empire=2` UPDATE'i tek 1644 aldı, DB 0 kaldı; game ve client başarı gibi devam etti; `RbEmp26` aynı oturumda Chunjo başlangıcında
  (`52006, 166470`) oluştu; relog'da normal client imparatorluk 0 yüzünden yeniden seçim penceresine düştü. Kanıt `/root/acceptance/rb26/`.
- **Exploit kanıtlanmadı:** bu durumda zorunlu pencereden yeni bir imparatorluk seçilseydi game karakter kontrolünü atlayıp db
  karakterleri yeni köye taşıyacaktı; bu, `change_empire` quest'inin ücretini, lonca kontrolünü ve bekleme süresini atlayan bir yol
  olabilirdi. BEFORE'da denenmedi (kapsam dışı tutuldu); önkoşulu oyuncunun tetikleyemediği bir DB hatası.

## Reddedilen yaklaşımlar
- **client'ın cevabı beklemesi / özel hata mesajı:** güvenlik ve tutarlılık sunucuda sağlanabildiği için client ve protocol değişmedi;
  client mevcut `GC::EMPIRE` ve oluşturma ret paketlerini zaten işliyor.
- **Paket yapısını değiştirmek** (eski değeri game→db'ye eklemek, ayrı AMBIGUOUS kodu): gerekmedi; `DG::EMPIRE_SELECT` yine 1 bayt.
  0 cevabı "commit edilmedi" demek, çünkü 0 artık geçerli bir istek değil.
- **Karakterli imparatorluk 0 hesabına yeniden seçim izni:** bozuk durumu onarmak yerine kural atlama yolunu açık bırakırdı; bu durum
  artık oluşamıyor, eski kayıtlar elle onarılır (VM'de 0 hesap).

## Çözüm
- **Ortak karar ve durum** `server-src/src/common/empire_select.h`: geçerli imparatorluk 1–3; db UPDATE metni; commit kararı (`APPLIED` +
  tam 1 satır); db cevabı (imparatorluk ya da 0); game oturum durumu (BOŞ / UÇUŞTA / KESİNLEŞMEDİ) ve kapılar.
- **db:** 1–3 dışında **hiç sorgu çalıştırmadan** 0 döner; tek UPDATE `WHERE id=<hesap> AND pid1=0 AND pid2=0 AND pid3=0 AND pid4=0`,
  yani karakterli hesabın imparatorluğu game kontrolü aşılsa bile değişmez; yalnız `APPLIED` + 1 satır commit, diğer her sonuç
  (AMBIGUOUS dahil) 0. Karakterleri köye taşıyan `SELECT` + `UPDATE player` döngüsü **kaldırıldı** (başarı yolunda SQL azaldı).
- **game:** 1–3 dışı → bağlantı kapanır; karakterli hesap ya da UÇUŞTA iken → ret (client'a oturum değeri); BOŞ durumda ve aynı onaylı
  değerde → db'siz no-op; aksi hâlde db'ye gider. Oturum yalnız db'nin commit cevabında değişir; UÇUŞTA değilken gelen, mükerrer ya da
  bekleyen değerle eşleşmeyen cevap yok sayılır; login'de durum sıfırlanır. `CharacterCreate` UÇUŞTA, KESİNLEŞMEDİ ya da imparatorluk
  1–3 değilken mevcut `PLAYER_CREATE_FAILURE` ile reddedilir; `CharacterSelect` imparatorluk 1–3 değilse reddedilir.
- **AMBIGUOUS:** DB eski ya da yeni değerde olabilir; game başarı varsaymaz, oturum yeni değere geçmez, karakter oluşturulamaz,
  konumlar değişmez; sonraki login DB'deki gerçek değeri yükler. AMBIGUOUS uygulanmışsa aynı oturumda aynı değeri tekrar seçmek 0 satır
  döner ve relog'a kadar kesinleşmez (bilinen dar uç).
- **Dağıtım:** game ve db bu değişiklikte birlikte dağıtılan sürüm çifti; karışık sürüm desteklenen bir kurulum değil. Client ve
  protocol yapısı değişmedi.

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Orta–Yüksek (hesap imparatorluğu, karakter oluşturma/seçme, oturum-DB tutarlılığı)
Etkilenen: db QUERY_EMPIRE_SELECT; game CInputLogin::Empire/CharacterCreate/CharacterSelect, CInputDB::EmpireSelect, DESC; yeni
  common/empire_select.h
Bağlı sistemler: login (hesap tablosu), karakter oluşturma ve yükleme, change_empire quest (dokunulmadı), client seçim akışı (değişmedi)
Regresyon riski: başarıda aynı akış; yeni hesapta oluşturma yalnız commit'ten sonra; mevcut imparatorluklu hesaplar etkilenmez
Crash riski: oturum durumu DESC içinde; cevap yalnız bulunan descriptor'a uygulanır
Yük: başarı yolunda bir SQL azaldı (SELECT pid…), yeni bekleme yok
Güvenlik/exploit: client'tan 0 ve ≥4 reddedilir; karakterli hesap game ve db tarafında imparatorluk değiştiremez
Ekonomi/dupe: change_empire ücret/lonca/bekleme atlaması yolu kapandı (BEFORE'da runtime'da denenmedi)
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket yapısı değişmedi; VM'de imparatorluk 0 + karakterli hesap yok
Rollback: game+db çifti birlikte .prev'e
Test: model 139 (9.253.764 adım dizisi, eski akış modeli) + 17/17 mutasyon; diğer birim testleri; izole build; RB-26 BEFORE/AFTER/b2
Monitoring/log: EMPIRE_SELECT / EmpireSelect / EmpireSelectFailed / PlayerCreate / player_select satırları (docs/monitoring.md)
Doküman: bu worklog, regression-baseline RB-26, change-impact §7, audit d2, monitoring, roadmap A-17, status
Teknik borç: AMBIGUOUS sonrası aynı oturumda aynı seçim; client'ın iyimser geçişi; D-8 ve diğer açık başlıklar
Alternatif değerlendirildi mi: evet — yukarıdaki "Reddedilen yaklaşımlar"
Başarı yolu önce/sonra: RB-26 AFTER trigger'sız seçim + oluşturma + relog + oyuna giriş, DB/game/client 2
Kanıtlamadığı / kalan bilinmeyen: aşağıda
Regresyon ailesi (§7): RB-01, RB-02, RB-06, RB-21, RB-26
```

## Doğrulama
- **Birim/model:** `tools/empire-select/test-empire-select.cpp` 139/139: alan (game ve db), birebir SQL, yeni hesap ve bütün karakterleri
  silinmiş hesap × her sonuç sınıfı, karakterli hesap (game reddi ve game atlansa bile db filtresi), no-op, UÇUŞTA/mükerrer/geç/eşleşmeyen/
  önceki login'e ait cevaplar, 9.253.764 adım dizisinde I1–I7, eski akış modeli (RB-26 BEFORE, köy taşıma, 0 kabulü). **Mutasyon** 17/17.
  Diğer 12 birim testi geçti. **İzole build** (exact commit arşivi): 0 hata, 372 uyarı (main koduyla aynı küme), `dirty=0`.
- **RB-26 AFTER** (exact `298bba8fb10f`; game `bee6fd26`, db `2a1d8f09`): aynı 1644 altında DB imparatorluğu 0, game oturumu 0
  (`answer 0 not committed`), client oluşturma ekranına iyimser geçse de `CharacterCreate` reddedildi; player, slot, item, quest, affect
  oluşmadı. Relog'da karaktersiz hesap yeni hesap davranışı gösterdi (boş liste, oluşturmada seçim penceresi). Trigger kalkınca seçim
  commit oldu, `RbEmp26` Chunjo başlangıcında oluştu, relog'da Chunjo yazan karakter listesi geldi, oyuna girildi; DB/game/client 2.
- **b2 güvenlik kapısı** (karakter + imparatorluk 0): normal client'ın zorunlu penceresinden yapılan seçim game'de reddedildi, DB'ye
  imparatorluk UPDATE'i ulaşmadı, karakter konumu değişmedi, yeni karakter oluşturulamadı; normal client'la `CharacterSelect`
  denendi, game imparatorluk 0 yüzünden yüklemeyi reddetti (client yükleme ekranında kaldı). Kanıt `/root/acceptance/rb26/after/`,
  `after-b2/`.
- **NOOP regresyonu** (exact `298bba8fb10f`, merge öncesi; `pr2c` karaktersiz, imparatorluk geçici 2): mevcut değerle aynı seçim
  (Chunjo) db'ye gitmedi (`EmpireSelect` UPDATE ve cevap satırı yok); `RbNoop26` normal oluştu, Chunjo başlangıcında (`52352, 166418`),
  oyuna girdi; relog'da Chunjo karakter listesi ve normal giriş; yeni SQL hatası ya da `sys_err` yok. Kanıt
  `/root/acceptance/rb26/noop-regression/`.
- **Runtime / model ayrımı:** ana 1644 hata yolu, game karakter kapısı (karakter + imparatorluk 0'da yeniden seçim), `CharacterCreate`
  kesinleşmemiş kapısı, `CharacterSelect` imparatorluk 0 kapısı ve aynı değer (NOOP) runtime'da test edildi. db slot filtresi (`pid1..pid4=0`) yalnız birim/model (game önce reddettiği için runtime'da tetiklenmedi).
  AMBIGUOUS, UÇUŞTA, geç/eski cevaplar ve değiştirilmiş client yalnız birim/model.

## Kapsam dışı ve sınır
- AMBIGUOUS uygulanmışsa aynı oturumda aynı imparatorluğu tekrar seçmek relog'a kadar kesinleşmez.
- client seçimden sonra iyimser olarak oluşturma ekranına geçiyor; ret mevcut genel "oluşturulamadı" mesajıyla görünür.
- Karakterli imparatorluk 0 eski kayıtları elle onarılır (bugün yok).
- D-8 ve roadmap'teki diğer açık başlıklar (A-47, A-24, A-25, A-46, D-5 vb.) bu işle kapanmadı.

## Bir dahaki sefere tuzaklar
- game, karakteri olmayan hesaba login'de **rastgele** bir imparatorluk gönderiyor (`input_db.cpp:153-158`); client bu yüzden önce boş
  karakter listesini, oluşturmada imparatorluk seçimini açıyor. Bu, imparatorluk 0'ın "seçim ekranı" olarak görülmemesinin nedeni.
- Fixture karakteri oluştururken client imparatorluk seçer: `pr2c`'nin imparatorluğu değişebilir; temizlikte tabana (3) dönülür.
