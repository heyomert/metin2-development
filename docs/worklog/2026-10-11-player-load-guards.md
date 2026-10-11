# Karakter yükleme sonuçları karaktere ve hesaba bağlanıyor (A-17 `QUERY_PLAYER_LOAD`, PR-A)

- **Tarih:** 2026-10-11
- **Tür:** düzeltme / karar
- **Alan:** server-src (game, db)
- **Durum:** Aktif
- **PR / commit:** draft PR, `fix/a17-player-load-guards` (runtime kabulü bekliyor)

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
- **Runtime kabulü bekliyor** (RB-19).

## Kalan riskler
- Game `PLAYER_LOAD_FAILED`'i hâlâ yok sayıyor, client bekliyor (PR-B).
- ITEM/QUEST/AFFECT sorgu hataları cevapsız (önceden var).
- Reddedilen yükleme sonuçları yalnız `sys_log(1)` (client'ın tetikleyebildiği yolda paket başına log yok; sayaç A-40).
- Boyut kontrolü yalnız karakter yüklenmemişken çalışıyor; fail-fast ilk yüklemede.
- Silme isteğinin SELECT'i hesabı doğrulamıyor (pid'i game kendi tablosundan veriyor; savunma eksiği, ayrı aday).
- Cache quest yolundaki başlatılmamış `account_id` (A-42).
