# Lonca savaşı rezervasyonları açılışta (A-17 d24): okunamayan rezervasyon listesi boş tablo sayılmıyor

- **Tarih:** 2026-10-19
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif — **CLOSED / RUNTIME PASS / MERGED**
- **PR / commit:** [PR #43](https://github.com/heyomert/metin2-development/pull/43), merge `7de0e0c91daef4ca1248855b1e7b86ecf4f5b202`; kod `25015f9b02ac288b8984a8d7e5759d3f875f9984` (runtime'da test edilen, sonrası yalnız docs)

## Problem / hedef
db açılışta lonca savaşı rezervasyonlarını iki SELECT ile okuyor (`CGuildManager::BootReserveWar`): önce devam edenler (`started=1 AND
winner=-1`), sonra bekleyenler (`started=0`). Biri başarısız olunca (`DirectQuery`: sonuç seti yok, 0 satır) `uiNumRows == 0 → continue`
ile boş tablo sayılıyor ve db sağlıklı görünerek açılıyordu. O listedeki rezervasyonlar ne berabere kapatılıyor (iade bir sonraki temiz
açılışa kalıyor) ne de game'e gönderiliyordu (NPC'de bahse açık görünmüyor, saatinde başlamıyor).

## Kök neden / kanıt
- Eski kod (`main` `64cec9847`, `server-src/src/db/GuildManager.cpp` `BootReserveWar`): her sorgu için `DirectQuery`, ardından yalnız
  `pmsg->Get()->uiNumRows == 0` kontrolü; `eResult` okunmuyor. Her liste kendi okumasından hemen sonra işleniyordu (d28 bahis okuması +
  draw/keep), yani 1. listenin rezervasyonları 2. sorgu okunmadan kapatılıp iade ediliyordu.
- `BootReserveWar` db bağlantı kabul soketi açılmadan önce çalışıyor (`ClientManager.cpp:140`): yarım liste hiçbir game çekirdeğine
  gitmez, ama atlanan rezervasyonlar bu çalışma boyunca game'de yok. `guild_war_reservation`'a yalnız db yazıyor (game'de geçmiyor, grep).
- **RB-29 BEFORE** (kurulu `e9538824037a` = `main` sunucu kodu, gerçek client, 2026-10-19; kanıt `/root/acceptance/rb29/before/`):
  - boot1, **yalnız 2. SELECT** bir kez öldürüldü (1317): db syserr'de yalnız genel `AsyncSQL: failed … select.guild_war_reservation`
    satırı, bekleme yok. R1 (devam eden) aynı açılışta Draw + iade (1. sorgu çalıştı); R2 (zamanı geçmiş) **Draw yok, iade yok**; R3/R4
    game'e gitmedi (`ReserveWarAdd` her çekirdekte 0); NPC: "There is no guild war on at the moment that you can bet on."
  - boot2 (temiz): R2 iptal + Draw + iade; R3/R4 göründü, önceki bahis tanındı ("already bought").
  - boot3, **yalnız 1. SELECT** öldürüldü: devam eden R4 Draw edilmedi, iade yok, `1/-1` kaldı; 2. sorgu çalıştı (R3 yüklendi).
  - boot4 (temiz): R4 Draw + iade.
  - Kalıcı kayıp yok; gecikme ve görünmezlik. Mükerrer rezervasyon: yalnız kod zinciri (game'in `GUILD_WAR_RESERVE` kontrolü db'nin
    açılışta gönderdiği listeye dayanıyor, db `ReserveWar` aynısını kontrol etmiyor) — runtime **Unverified** (gerçek savaş ilanı gerekir).

## Reddedilen yaklaşımlar
- **Yalnız `StartupSelect`, sıra aynı:** 2. sorgu kalıcı hata verirse 1. listenin rezervasyonları Draw edilmiş, iade yazmaları kuyrukta
  iken db kapanır (kapanışta kuyruk ifade başına tek deneme; A-27/D-8 penceresi). Okunmadan hiçbir şey yapılmaması daha güvenli.
- **Tek birleşik SELECT** (`started=0 OR (started=1 AND winner=-1)`): sorgu metni ve denetim ailesi değişir, devam eden/bekleyen ayrımı
  satırdan türetilmeli; gereksiz büyük.
- **Sadece log eklemek:** kusur (gecikme, görünmezlik) kalır.
- **Mükerrer rezervasyon kontrolü ve A-27/D-8 ile birlikte düzeltmek:** ayrı sebep-sonuç ve kanıt; bu PR'ın dışında.

## Çözüm
Kod `25015f9b`: iki rezervasyon SELECT'i d23/d28'in `StartupSelect` yardımcısıyla okunuyor (`db/StartupRead.h`: toparlanabilir hatada
ana döngüden önce bekleme, client/protokol durumunda 3 deneme, aksi hâlde db açılmaz; başarılı boş sonuç = gerçekten rezervasyon yok).
`guild_war_boot::BootReservations` (`db/GuildWarBoot.h`) **önce iki listeyi okuyor, sonra** sırayla d28'in `Boot`'una veriyor: bir liste
okunamazsa hiçbir rezervasyon kapatılmıyor/tutulmuyor, iade yazılmıyor. Sorgular, satır ayrıştırma, d28 bahis okuması, draw/keep kuralı
ve `GuildWar: BootReserveWar : step N …` logları aynı. Yeni syserr etiketi `WAR_RESERVE_BOOT: reservations in progress|pending
reservations …` (`docs/monitoring.md`). Sıra değişikliği güvenli: iki küme ayrık, Draw yalnız `started=1,winner=0` yazar (2. kümeye girmez).

## Doğrulama
- `tools/guild/test-guild-war-boot.cpp` 49/49 (26 d28 + 23 d24: normal açılış, 1./2. SELECT geçici hata sonrası toparlanma, kalıcı/3
  deneme/durdurma ile hiçbir şeyin yapılmaması, 2. sorgu beklenirken 1. listede erken Draw/iade olmaması, boş ≠ başarısız, d28 korunması;
  eski kodun modeli RB-29 BEFORE durumlarını buluyor); mutasyon 16/16 (d28 8 + d24 8, "liste okunamadıysa boş say" ve "eski oku-işle
  sırası" dahil); `test-startup-read` 147/147.
- Exact build `25015f9b`: `M2BUILD … commit=25015f9b02ac288b8984a8d7e5759d3f875f9984 dirty=0 src=archive`; db `9c0a219c…`, game
  `d91dfbbb…`; `GuildManager.cpp` 0 uyarı. Kurulum `--policy test-vm`, rollback çifti `e9538824037a` (db `56c4375b…`, game `cb750ee5…`)
  `share/bin/.prev.20261019T094318Z.60583`.
- **RB-29 AFTER** (exact `25015f9b`, 2026-10-19, kanıt `/root/acceptance/rb29/after/`):
  - boot1, yalnız 2. SELECT öldürüldü (Q0 önce çalıştı): `WAR_RESERVE_BOOT: pending reservations not read … waiting` → 1 sn sonra
    `read after 2 attempts`; **ilk Draw (12:51:04.928) toparlanan okumadan (04.927) sonra**; R1 ve R2 aynı açılışta Draw + iade; R3/R4
    `OK`, `ReserveWarAdd 2`. Kullanıcı: NPC E–F ve G–H'yi listeledi, E–F "already bought", G–H bahsi kabul (15.000 → 5.000).
  - boot2, yalnız 1. SELECT öldürüldü: `reservations in progress … read after 2 attempts`; R4 aynı açılışta Draw + iade; R1/R2 yeniden
    işlenmedi.
  - boot3, d28 bahis okuması öldürüldü: `WAR_BET_BOOT … read after 2 attempts`; R3 Draw + iade (d28 korunuyor).
  - boot4, temiz yeniden açılış: rezervasyon satırı yok, bekleme yok, yeni iade yok, syserr boş.
  - **Ekonomi** (her açılıştan sonra beklenen toplamlarla karşılaştırıldı, 2/3/4/4): bahis 4 × 10.000 = 40.000, `item_award` iade
    kaydı 4 × 10.000 = 40.000 (vnum 50026), her savaş için tam bir kayıt; SbB1 elde 5.000 + bekleyen iade kayıtları 40.000 = 45.000.
  - Temizlik: fark yalnız AUTO_INCREMENT; admin girişi PASS (item kullanılmadan).
- **Kanıt düzeyi:** iade **kaydının** (`item_award`, `taken_time` NULL) oluşması doğrulandı; oyuncunun ödülü depodan **teslim alması**
  bu testte yapılmadı (fixture deposu açılmaz). Teslim yolu RB-17/d29'da ayrıca denenmişti; bu PR onu değiştirmiyor ve yeniden kanıtlamıyor.

## Açık kalanlar (d24 dışı)
- **A-27/D-8:** `Draw`'ın kapatma UPDATE'i ile iade INSERT'i ayrı async ifadeler (değişmedi). d28'in kısmi ilerlemesi de aynı: k.
  rezervasyonun bahsi kalıcı olarak okunamazsa önceki rezervasyonlar Draw edilmiş olur.
- **Mükerrer rezervasyon kontrolü** (roadmap A-49): db `ReserveWar` aynı lonca çifti için açık rezervasyonu kontrol etmiyor; d24 başarılı
  açılışta gizli rezervasyonu ortadan kaldırarak riski daraltıyor, kapatmıyor. Ayrıca ele alınacak.
- **FATAL / BOUNDED / STOP** (rezervasyon okuması için) runtime'da denenmedi: tabloyu bozmak gerekir; yalnız birim testi (D10–D13).
- Uzun kilitte db açılışı sınırsız bekler (d23/d28 politikası); bekleme sırasında dış bir yazar (elle SQL) tabloyu değiştirirse 1. liste
  bayatlayabilir (game yazmıyor).

## Bir dahaki sefere tuzaklar
- d24 sonrası iki rezervasyon SELECT'i art arda gelir (bahis okumaları ikisinden sonra). BEFORE'un Q1 probe'u (arada bekleyen bahis okuması)
  artık çalışmaz; `rb29-q1probe-after.sh` kilidi tutan oturumda `UNLOCK` yerine yeniden `LOCK TABLES` kullanır: bırakma ve yeniden
  isteme tek ifadede, Q0 (zaten bekliyor) önce alır, kilit oturumu Q0 bitmeden kuyruğa girer, Q1 gelmeden kilidi geri alır (dry run 20/20).
- `WAR_RESERVE_BOOT`/`WAR_BET_BOOT` satırları db `syserr`'de; `syslog`'da yok. Sıra kontrolünde ikisinin zaman damgaları karşılaştırılır.
- **Admin kontrolü veri değiştirmemeli:** RB-29 BEFORE sonundaki admin girişinde (12:02:44) admin karakteri envanterden "Critical Strike"
  (71044) kullandı (`log.log` `ITEM … REMOVE 71044`, core syslog `USE_ITEM Critical Strike`): fixture dışı `item` 161 → 160, `affect` 13 →
  14, admin `player` satırı değişti. AFTER kurulum öncesi taban karşılaştırması bunu fark olarak gösterdi; fixture/ekonomi verisi değil.
  Kabul testlerinde admin kontrolü yalnız giriş + çıkış (`docs/engineering/regression-baseline.md` → Ortak kurallar).
