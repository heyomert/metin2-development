# Karakter yükleme sonuçları karaktere ve hesaba bağlanıyor (A-17 `QUERY_PLAYER_LOAD`, PR-A)

- **Tarih:** 2026-10-11
- **Tür:** düzeltme / karar
- **Alan:** server-src (game, db)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#31](https://github.com/heyomert/metin2-development/pull/31) (merged; test edilen kod `b83e1ad53cfe9835a481a2a749963bcc2dd64c7b`; runtime'da test edilen dal `6a3f361aaae5686a3032659cdecccd8778e0db72`; son PR head `489a5ced18258ca0b341f154d1550c0a82f36485`; merge `67a9f0d81b6c6fbab1fef01971c66a3654e176c9`; head ile merge tree'si aynı). RB-19 PASS, `PLAYER_LOAD_FAILED` runtime UNVERIFIED

## Problem / hedef
`QUERY_PLAYER_LOAD`'da sahiplik ve sonuç doğrulaması eksikti (A-17 kalanı, salt okunur keşif 2026-10-11):
- db, game'in istediği pid'i hesaba ait olup olmadığına bakmadan yüklüyordu: cache yolunda kontrol yoktu, DB yolunda
  `SELECT … FROM player WHERE id=` sorgusunda hesap koşulu yoktu (`db/ClientManagerPlayer.cpp` `QUERY_PLAYER_LOAD`).
- `DG::QUEST_LOAD` boş geldiğinde game pid kontrolünü atlıyor ve o an bağlı karakterin quest'lerini "yüklendi" işaretliyordu
  (`game/input_db.cpp` `QuestLoad`, eski `if (dwCount != 0)`). `DG::ITEM_LOAD`'da hiç pid kontrolü yoktu, yalnız
  `IsItemLoaded` (`ItemLoad`). Boş sonuç pid taşımıyordu.
- PLAYER sorgusu başarısız olunca db cevap göndermiyordu (`RESULT_COMPOSITE_PLAYER` sessiz `return`).
- Game çekirdeği düşerken yükleme sorgularının `ClientHandleInfo`'su free edilmiyordu (`AnalyzeQueryResult` `!peer`).

## Kök neden / kanıt
- PLAYER, ITEM, QUEST, AFFECT dört ayrı asenkron sorgu; sonuçlar yalnız oturum handle'ı ile eşleşiyor, karakterle
  eşleşmesi game tarafındaki kontrollere kalmış ve bu kontroller tutarsız (affect pid kontrol ediyor, quest yalnız
  dolu sonuçta, item hiç).
- `LoginData` hesap tablosu yalnız girişte doluyor (`db/ClientManagerLogin.cpp:413`, `LOGIN_BY_KEY` dahil); karakter
  oluşturma ve silme güncellemiyordu. Sahiplik kontrolü olduğu gibi buna bağlansa yeni karakter relog'a kadar reddedilirdi.
- Kanıt seviyesi: kod. Bir değiştirilmiş client senaryosu runtime'da denenmedi; düzeltme koddan kanıtlanan eksik
  korumaları kapatıyor.

## Reddedilen yaklaşımlar
- **Sahipliği SQL ile doğrulamak (cache yolunda ek sorgu):** hot path'e sorgu. `LoginData` slotları bellekte ve oluşturma/
  silmede güncel tutuluyor; DB yolunda yalnız mevcut sorguya koşul eklendi.
- **Pid'i paketsiz, game'de "beklenen pid" ile doğrulamak:** boş sonucun hangi karaktere ait olduğu yine bilinmez.
- **Eski opcode'larla yeni düzen:** eski game yeni düzeni sessizce yanlış ayrıştırırdı. Yeni opcode + kesin boyut kontrolü.
- **Pending/loading state machine (PR-B):** ayrı karar; client davranışı (FAILED sonrası faz) Unverified.
- **Cache quest yolundaki başlatılmamış `account_id`:** gerçek, ama A1 için gerekli değil → ayrı madde (A-42).

## Çözüm
- `common/player_load_guard.h`: saf kararlar (`IsAccountPlayer`, `SetSlot`, `ClearSlot`, `IsForCharacter`,
  `AllRowsOwnedBy`, `IsLoadResultSize`); db ve game aynı fonksiyonları çağırıyor.
- db: `QUERY_PLAYER_LOAD` başında pid ∉ `LoginData.players[]` → `PLAYER_LOAD_FAILED`; DB yolunda `AND account_id=`.
  Oluşturma başarısında `players[account_index] = pid`, silme başarısında slot yalnız hâlâ o pid'i tutuyorsa sıfır.
- İç paket: `DG::ITEM_LOAD` `0x915D`, `DG::QUEST_LOAD` `0x915E`, düzen `[pid][count][rows]` (boş sonuç dahil, 8 bayt).
  Eski `0x910D`/`0x910F` `*_LEGACY`: game ayrıştırmaz, `syserr` + oturumu kapatır. Game boyutu, başlık pid'ini ve her
  satır sahibini kontrol eder; uyuşmazlıkta hiçbir satır uygulanmaz, hiçbir "loaded" bayrağı set edilmez.
- PLAYER sorgu hatasında `PLAYER_LOAD_FAILED` (isteyen çekirdek + handle); peer yoksa yükleme sorgusunun
  `ClientHandleInfo`'su free edilir (`db/QID.h` `IsPlayerLoadQuery`).
- **Deployment sözleşmesi:** game ve db aynı build'den birlikte kurulur ve birlikte geri alınır; tek binary yükseltme/geri
  alma desteklenmez (`docs/build-and-run.md`). Yeni db + eski game bellek yanlış ayrıştırması yapmaz (framing boyutuyla
  atlar) ama item/quest yüklenmeden karakter girebilir; bunu installer'ın çift kontrolü engelliyor
  (`deploy/freebsd/m2dev-install-binaries.sh:73`).

## Doğrulama
- `tools/player-load/test-player-load-guard.cpp`: 30/30 (VM, FreeBSD clang, `-Wall -Wextra`): sahiplik, slot set/clear,
  oluştur → seç, sil → oluştur → seç, pid eşitliği, satır sahibi, boyut (boş/1/N, ±1 bayt, taşma), eski düzen 0–200
  satırda reddedildi, `IsPlayerLoadQuery`. Mutant testi yapılmadı.
- game + db izole dizinde derlendi: 0 hata, 372 uyarı (önceki derlemeyle aynı), değişen dosyalarda uyarı yok.
- Opcode: DG/GD/GC/CG/GG içinde tekrarlanan değer yok.
- **RB-19 runtime kabulü (test VM, 2026-10-11):** exact commit `6a3f361aa` (kod = `b83e1ad53`), `src=archive`, `dirty=0`;
  game `2cc057eb41805321457b9e1b138f2bd5f315016378360761c7ff034fe3709ec3`, db
  `61429e4317f9a23ce6a65b60b1defe659f8ee66d2124de0be117c3943bcd7dea`; önceki çift `5158906f9`
  `.prev.20261011T185859Z.17710`; yedek `m2dev-20261011T185857Z-consistent`. Tek kullanımlık normal oyuncu `rb19test`
  (GM değil). Kanıt `/root/acceptance/player-load-rb19/` (`s0`…`s9`, `final-checks.txt`, `outage/`).

  | Senaryo | Sonuç | Kanıt |
  |---|---|---|
  | RB-01 giriş → seçim → oyun | **PASS** | `ENTERGAME`, syserr'de yeni satır yok |
  | RB-02 oluştur → hemen seç (Rb19A pid 22, Rb19B pid 23) | **PASS** | slot doldu, `[PLAYER_LOAD] Load from PlayerDB`, `DENIED` yok |
  | Sil → aynı slota oluştur → hemen seç (23 → Rb19C pid 24) | **PASS** | `PLAYER_DELETE SUCCESS 23`, pid 23 satırları 0, slot 2 = 24, yükleme normal |
  | RB-06 relog / cache yolu | **PASS** | cache `[PLAYER_LOAD] ID Rb19A`, `ITEM_LOAD: COUNT 6`, `QUEST_LOAD: count 6 PID 22`, affect; client'ta aynı |
  | RB-11 warp core3 → core1 | **PASS** | core3 `DISCONNECT`/`SAVE`, core1 `LOGIN_BY_KEY` → item 6, quest 6, affect, `map_index 43` |
  | Normal ITEM/QUEST | **PASS** | Rb19A 6/6; admin 98 item / 90 quest iki çekirdek değişiminde |
  | Boş ITEM/QUEST | **PASS** | girişten önce DB'de item/quest/affect 0 doğrulandı (pid 22–25); `COUNT 0`/`count 0` uygulandı, `Login pc N by event` |
  | Kesinti sonrası toparlanma / süreç sağlığı | **PASS** | MariaDB açık, 6/6 süreç, 5/5 port, pid'ler aynı, normal giriş |
  | `PLAYER_LOAD_FAILED` | **runtime UNVERIFIED** | 63 sn `outage.sh`: `LOGIN_BY_KEY` ve sorgular 2a geçici hata yolunda yerinde tekrar edildi (db 584, core1 304 deneme, `recovered`); PLAYER sorgusu DB dönünce **başarıyla** tamamlandı, hiçbir QID hata vermedi. A4 = kod + birim/inceleme kanıtı |

  **DB önce/sonra (Rb19A):** item 6 (Çırak Sandığı II, 4 iksir yığını, kılıç `EQUIPMENT/4`) = `ITEM_LOAD: COUNT 6`; quest 6
  satır, md5 `dc298508…` relog ve warp sonrası aynı; affect `200/19/+10` korundu (`201/17` warp öncesi kullanılan iksirden).
  **Olumsuz kontroller** (bütün çekirdekler + db, kurulumdan beri): `PLAYER_LOAD_DENIED` 0, `PLAYER_LOAD_ERROR` 0, legacy
  paket 0, paket boyutu uyuşmazlığı 0, PID uyuşmazlığı ("dropped"/`PID differs`) 0, `null MYSQL_RES` 0.
  **Not:** client her karakter seçiminde (aynı çekirdekte de) yeniden bağlanıyor (`LOGIN_BY_KEY`); bu `LoginData`'yı
  `player_index`'ten yeniliyor, bu yüzden `SetSlot`/`ClearSlot`'un etkisi normal akışta runtime'da ayırt edilemedi (birim
  testiyle kanıtlı, akışta zararsız savunma katmanı).

## Kalan riskler
- Game `PLAYER_LOAD_FAILED` cevabını hâlâ işlemiyor, client bekliyor (PR-B). Bu dal runtime'da tetiklenmedi.
- Karışık game/db sürümü yalnız installer sözleşmesiyle engelleniyor.
- Değiştirilmiş client ile çift seçim runtime reproducer'ı yapılmadı.
- ITEM/QUEST/AFFECT sorgu hataları cevapsız (önceden var).
- Reddedilen yükleme sonuçları yalnız `sys_log(1)` (client'ın tetikleyebildiği yolda paket başına log yok; sayaç A-40).
- Boyut kontrolü yalnız karakter yüklenmemişken çalışıyor; fail-fast ilk yüklemede.
- Silme isteğinin SELECT'i hesabı doğrulamıyor (pid'i game kendi tablosundan veriyor; savunma eksiği, ayrı aday).
- Cache quest yolundaki başlatılmamış `account_id` (A-42).
