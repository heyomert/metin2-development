# Bağlantı başına tek karakter yüklemesi (A-17 PR-B-lite)

- **Tarih:** 2026-10-12
- **Tür:** düzeltme / karar
- **Alan:** server-src (game)
- **Durum:** Aktif
- **PR / commit:** draft PR, `fix/a17-player-load-pending` (kod `d4c918a28`; runtime regresyonu bekliyor)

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
- Runtime regresyonu: bekliyor (RB-01, RB-02, RB-06, RB-11, 6/6 süreç + 5/5 port). FAILED yolu ve değiştirilmiş client ile
  seçim seli runtime'da zorlanmayacak; kanıt kod + 17/17 birim testi (residual).
