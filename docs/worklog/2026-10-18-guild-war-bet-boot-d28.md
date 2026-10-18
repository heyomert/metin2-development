# Lonca savaşı bahisleri açılışta (A-17 d28): okunamayan bahis listesiyle rezervasyon kapatılmıyor

- **Tarih:** 2026-10-18
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif
- **PR / commit:** [PR #41](https://github.com/heyomert/metin2-development/pull/41), merge `c2d432f9e9cbd8a1f041380d6fa7062e0be78bfd`; kod `e9538824037acdaa667e3226a7ad97cfab439bb9` (runtime'da test edilen, sonrası yalnız docs)

## Problem / hedef
db açılışta her lonca savaşı rezervasyonunun bahislerini tek bir SELECT ile okuyor (`CGuildWarReserve::Initialize`). Okuma başarısız
olunca liste boş kalıyor ve rezervasyon zamanı geçmişse ya da savaş sürerken db düşmüşse berabere kapatılıyordu: kalıcı kapanma
(`started=1, winner=0`) ve yalnız okunan bahislere iade, yani hiç iade yok. Oyuncunun bahis yangı kalıcı olarak kayboluyordu.

## Kök neden / kanıt
- `Initialize` yalnız `if (uiNumRows)` bakıyordu; başarısız `DirectQuery` = sonuç seti yok, 0 satır, `eResult` okunmuyor.
- `BootReserveWar`: `started=1, winner=-1` (sürerken db düştü ya da savaş `WarEnd` ile rezervasyon kapatılmadan bitti) ve zamanı geçmiş
  `started=0` satırları `Draw()`; `Draw` önce kapatma UPDATE'i, sonra yalnız bellekteki listeye `item_award` iadesi. Kapalı satır
  açılışta bir daha seçilmiyor; `guild_war_bet`'i başka okuyan kod yok. `mapBet` yalnız kurucuda okunuyordu (sonradan yeniden yüklenmez).
- İleri tarihli rezervasyon boş listeyle tutuluyordu: aynı çalışmada çözülürse `End`/`Draw` yalnız açılış sonrası bahisçilere öder ya da
  iade eder; payda rezervasyon satırındaki toplamlar (kod). Çift bahis yok: `guild_war_bet` PK `(war_id, login)` 1062 → `Bet` iade.
- Game `guild_war_bet`'e hiç dokunmuyor; bahis kontrolü (`IsBet`) db'nin gönderdiği listeyle.
- **RB-28 BEFORE** (kurulu `d74d5f055702`, gerçek client): iki rezervasyon, ikisinde 10.000 bahis, ikisi de geçmişe çekildi; açılışta
  yalnız R1'in bahis SELECT'i bir kez öldürüldü (1317). R1: `will be canceled`, `WAR_REWARD: Draw` **yok**, `winner=0`, iade yok; R2
  (kontrol, aynı açılış): iade yazıldı. Probe'suz yeniden açılışta R1 için hiçbir satır yok → **kayıp kalıcı**.

## Reddedilen yaklaşımlar
- **Rezervasyon başına erteleme** (okunamazsa belleğe alma, DB'ye dokunma): "DB'de var, bellekte yok" durumu game'in tekrar ilan engelini
  (`m_EnemyGuild`) doldurmaz; mükerrer rezervasyon riski (d24'te de çıkarım) d28'e taşınırdı.
- **d24 ve A-27 ile birlikte düzeltmek:** ayrı sebep-sonuç, ayrı kanıt; bu PR'ın dışında.
- **`StartupRead`'i genel SQL tekrarına çevirmek:** yalnız açılıştaki read-only sorgular.

## Çözüm
Kod `e9538824`: `db/GuildWarBoot.h` açılış sırasını tutuyor: her rezervasyonda **önce bahisler**, sonra draw/keep (kural aynı); okunamayan
ilk rezervasyonda o ve sonrakiler için hiçbir şey yapılmadan db açılmıyor (DB'de olduğu gibi kalırlar). Bahis okuması d23'ün
`StartupRead` kuralıyla (WAIT / 3 deneme / FATAL); `syserr` etiketi `WAR_BET_BOOT: bets of war N …`. Kurucu artık okumuyor: runtime'da
`ReserveWar`'ın açtığı yeni rezervasyonun id'si az önce INSERT'ten geldi, bahsi olamaz (eskiden bu SELECT her zaman 0 satır dönüyordu).
d23'ün okuma ve log kodu ortak bir yardımcıya taşındı; `GUILD_BOOT` metinleri bayt bayt aynı. d24'ün sorguları değişmedi.

## Doğrulama
- `tools/guild/test-guild-war-boot.cpp` 26/26 (RB-28 senaryosu, eski kodun modeli, kalıcı/protokol hatası, durdurma, okunamayan ve
  sonrakilere dokunulmaması, başarısız denemenin satırlarının listeye girmemesi); mutasyon 8/8; `test-startup-read` 147/147; diğer 13 test.
- Exact build `e9538824`, dirty=0; db `56c4375b…`, game `cb750ee5…`; uyarı seti `298bba8fb` ile aynı.
- **RB-28 AFTER** (exact `e9538824`): R1'in okuması öldürüldü → `WAR_BET_BOOT … waiting` → 1 sn sonra `read after 2 attempts` → R1 ve R2
  **iade edildi**; R3 (açılış öncesi bahisli, ileri tarihli) listesiyle tutuldu, aynı hesap tekrar deneyince "already bought a betting
  slip"; R4'e açılış sonrası bahis kabul edildi; probe'suz yeniden açılışta beklemesiz yükleme, çift iade yok. Kanıt `/root/acceptance/rb28/`.

## Açık kalanlar (d28 dışı)
- **A-27/D-8:** `Draw` kapatma UPDATE'i ve iade INSERT'i ayrı async ifadeler. Açılışta (sonraki bir okuma kalıcı hatayla durup db
  çıkarken kuyruk ifade başına bir denemeyle işlenir) ya da normal çalışmada UPDATE uygulanıp INSERT'ten önce DB koparsa rezervasyon
  iadesiz kapanır. Bu değişiklikten önce de vardı, değişiklik büyütmüyor. Toplamların (`bet_from/bet_to`) async yazımı kaybolursa `End`
  fazla ödeyebilir; AMBIGUOUS bahis INSERT'i; `End` uçtan uca denenmedi.
- **d24:** rezervasyon SELECT hatası "rezervasyon yok" sayılıyor (yazım yok, iade gecikir); ikinci sorgu düşerse mükerrer rezervasyon
  (çıkarım, Unverified).
- Runtime'da yeni rezervasyon yalnız kod kanıtlı (gerçek savaş ilanı gerekir); bahis okumasının BOUNDED/FATAL sınıfları VM'de
  denenmedi; game çekirdekleri çalışırken uzun bekleme Unverified.
- Yan gözlem (Unverified): bellekteki rezervasyon süresi `GetGuildWarReserveSeconds` (euckr → 10 sn), DB'ye yazılan `NOW()+180 sn`.

## Bir dahaki sefere tuzaklar
- Bahis enjeksiyonunda kilit `guild_war_bet`'te; game bu tabloya dokunmaz. Bahis SELECT'leri sırayla çalışır: hedef dışı biri önce
  bekliyorsa hiçbir şey öldürmeden kilidi bırak (aksi hâlde açılış kilit süresince takılır).
- `Draw` iadesi async: DB'de `item_award` satırı log'dan birkaç saniye sonra görünür.
- Bahis listesi yalnız `type=1` (battle) rezervasyonları gösterir; bahis en az 10.000 yang.
