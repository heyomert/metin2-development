# Bağlantı başına tek karakter yüklemesi (A-17 PR-B-lite)

- **Tarih:** 2026-10-12
- **Tür:** düzeltme / karar
- **Alan:** server-src (game)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#32](https://github.com/heyomert/metin2-development/pull/32) (merged `172f1c097`; runtime'da test edilen kod `d4c918a28`, exact `c5c20caa3`, son head `202fee0e9`; RB-01/02/06/11 PASS)

## Problem / hedef
PR-A (PR #31) yükleme sonuçlarını karaktere ve hesaba bağladı; yanlış karaktere veri uygulanması kapandı. Kalan iki somut
risk (PR-B go/no-go, 2026-10-11):
- Bir yükleme sürerken aynı bağlantıdan gelen her ek `CHARACTER_SELECT` db'ye yeni bir `GD::PLAYER_LOAD` gönderiyordu;
  önbellekte olmayan karakter için her biri 4 sorgu (PLAYER/ITEM/QUEST/AFFECT) tek worker'lı db kuyruğuna girer (kod;
  büyüklük ölçülmedi). Ayrıca her seçim bir `player_select` syslog satırı yazıyordu.
- `PLAYER_LOAD_FAILED`'i game yok sayıyordu (`HandlePlayerLoadFailed` boş); client yükleme ekranında askıda kalıyordu.

## Kök neden / kanıt
- game'de bağlantı başına "yükleme istendi" durumu yoktu; faz yalnız `PLAYER_LOAD_SUCCESS`'te `PHASE_LOADING` oluyor
  (`game/input_db.cpp` `PlayerLoad`), o ana kadar `CInputLogin::CharacterSelect` her paketi kabul ediyordu.
- RB-19 runtime gözlemi: normal client her karakter seçiminde yeniden bağlanıyor (`LOGIN_BY_KEY`, yeni DESC); meşru client
  bir bağlantıda tek seçim yapıyor.
- `PLAYER_LOAD_FAILED → PHASE_CLOSE` güvenliği (kod): db FAILED'ı 5 noktada gönderiyor (`db/ClientManagerPlayer.cpp:224,
  247, 570, 673, 682`), hepsi `SetPlay(true)`'dan önce; başarısız yükleme `IsPlay`'i set etmiyor. Kapanış `DESC::Destroy` →
  `GD::LOGOUT` → db `QUERY_LOGOUT`: pid'leri logout listesine geri ekler, `DeleteLogonAccount` logon kaydını siler — seçim
  ekranında client'ı kapatmakla aynı yol; stale `IsPlay`/`LoginData` bırakmıyor.

## Reddedilen yaklaşımlar
- **Tam pending state machine / FAILED'da `PHASE_SELECT`:** client'ın seçim fazında tekrar `PHASE_SELECT`'e tepkisi
  Unverified; gerek yok.
- **db'de hesap seviyesinde pending (`IsPlay`'i istekte set etmek):** warp/kesinti yollarında takılı kalma riski; bağlantı
  başına state kendiliğinden temizleniyor.
- **Genel bağlantı/aksiyon hız sınırı:** A-41, ayrı çalışma.

## Çözüm
- `game/player_load_pending.h`: `OnSelect`, `OnSuccess`, `OnFailed` (saf kararlar).
- `DESC::m_bPlayerLoadPending` (`Initialize`'da false; her bağlantı yeni DESC).
- `CharacterSelect`: pending ise ilk satırda sessizce döner (log yok, db isteği yok); doğrulamalar geçince `OnSelect` →
  pending + `GD::PLAYER_LOAD`.
- `PlayerLoad` (SUCCESS): pending temizlenir, mevcut akış aynen.
- `HandlePlayerLoadFailed`: yalnız pending set'liyse ve bağlı karakter yoksa pending temizlenir, bağlantı `PHASE_CLOSE`
  (client girişe döner; bağlantı başına bir syslog satırı). Bayat ya da beklenmeyen FAILED hiçbir oturumu kapatmaz.
- db, paket formatı, `IsPlay` ve hesap seviyesindeki state değişmedi.

## Etki analizi (change-impact)
| Alan | Cevap |
|---|---|
| Risk | Orta (giriş yolu, game tek dosya grubu; db/paket değişmiyor) |
| Etkilenen | game `CharacterSelect`, `PlayerLoad`, `HandlePlayerLoadFailed`, `DESC` |
| Regresyon | Normal client bağlantı başına tek seçim yaptığı için meşru akış engellenmez; warp/relog yeni DESC açar. Değişen tek görünür davranış: FAILED'da askıda kalma yerine girişe dönüş |
| Crash | Yok: pointer'lar null kontrollü, yeni bellek yok |
| Yük | Azalır: ek seçimler db'ye gitmez, log yazmaz |
| Güvenlik/ekonomi | Bağlantı başına yükleme isteği tek; veri bütünlüğü PR-A ile zaten korunuyor |
| Migration / rollback | Yok / `.prev` game+db çifti (sözleşme gereği birlikte) |
| Monitoring | FAILED kapanışı: bağlantı başına bir `sys_log(0)` satırı; düşürülen seçimler loglanmaz (sayaç A-40) |
| Regresyon ailesi | RB-01, RB-02, RB-06, RB-11 |

## Doğrulama
- `tools/player-load/test-player-load-pending.cpp`: 17/17 (idle → seçim → pending; pending'de ek seçim → düşer, yeni db isteği
  yok; pending → success; pending → failed → kapanış; bayat FAILED ve karakter bağlıyken FAILED yok sayılır; bağlantı kopunca
  yeni DESC temiz başlar). PR-A birim testi 30/30 (değişmedi).
- game + db izole derleme: 0 hata, 372 uyarı (önceki derlemeyle aynı), değişen dosyalarda uyarı yok.
- **Runtime regresyonu (test VM, 2026-10-12):** exact commit `c5c20caa3` (kod `d4c918a28`), `src=archive`, `dirty=0`, game+db
  çift olarak; game `e0ba147171ab674765dbe19c34921cc17efdf2b470e4b89b457f3e59fa2b03ab`, db
  `1258f61dbea98b4ec1667d8577ec5322452f13fd8bb1a405e51388735a26b237` (db kodu değişmedi; hash farkı gömülü build kimliği);
  önceki çift `6a3f361aa` `.prev.20261011T223550Z.6768`; yedek `m2dev-20261011T223549Z-consistent`. Tek kullanımlık normal
  oyuncu `plptest` (GM değil). Kanıt `/root/acceptance/player-load-pending/` (`s0`–`s3`).

  | Senaryo | Sonuç | Kanıt |
  |---|---|---|
  | RB-02 oluştur → hemen seç (PlpA pid 26) | **PASS** | tek `player_select` → tek db `[PLAYER_LOAD] Load from PlayerDB pid[26]`; boş ITEM/QUEST doğru |
  | RB-01 giriş → seçim → oyun | **PASS** | `ENTERGAME`, takılma/kopma yok |
  | RB-06 relog / cache | **PASS** | yeni bağlantıda tek seçim → cache `[PLAYER_LOAD] ID PlpA` → item 6, quest 6, affect; client'ta aynı |
  | RB-11 core3 → core1 warp | **PASS** | core3 `DISCONNECT`/`SAVE` → core1 tek seçim → item 6, quest 6, affect, `map_index 43`; kopma yok |
  | 6/6 süreç + 5/5 port | **PASS** | kurulumda ve her adımda; geç pulse 0 |

  Seçim başına tek `GD::PLAYER_LOAD`: 3 `player_select` = 3 db `[PLAYER_LOAD]`. Olumsuz kontroller 0:
  `PLAYER_LOAD_FAILED: closing`, `PLAYER_LOAD_DENIED`, `PLAYER_LOAD_ERROR`, `null MYSQL_RES`, yeni syserr, giriş döngüsü,
  item/quest/affect kaybı (quest md5 `dc298508…` aynı, affect `200/19/+10`), warp sonrası kopma.
- **Runtime'da zorlanmayan (residual):** FAILED → `PHASE_CLOSE` yolu ve değiştirilmiş client ile seçim seli; kanıt kod + 17/17
  birim testi. Açık kalan: ITEM/QUEST/AFFECT sorgu hata cevapları, A-42, genel hız sınırı (A-41).
