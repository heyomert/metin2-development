# Lonca kurma paketinde sunucu yetkisi: tek kullanımlık niyet (A-29)

- **Tarih:** 2026-10-11
- **Tür:** düzeltme / karar
- **Alan:** server-src / tools
- **Durum:** Aktif
- **PR / commit:** draft PR, `fix/a29-guild-create-intent` (merge edilmedi; AFTER kabulü bekliyor)

## Problem / hedef
`CG::ANSWER_MAKE_GUILD` sunucuda yalnız yang ≥ 200.000, ayrılma/dağıtma bekleme süresi, loncasızlık ve ad kontrolünden
geçiyordu. 40. seviye şartı ve lonca NPC'si yalnız quest'teydi (`guild_manage.quest:139-142`); sunucu
`GC::REQUEST_MAKE_GUILD`'i gönderdiğini hatırlamıyordu (`game/questlua_game.cpp`, düzeltme öncesi 40-52). Değiştirilmiş
client NPC'siz ve seviye şartsız lonca kurabiliyordu.

## Kök neden / kanıt
- **Test VM, düzeltme öncesi** (binary `main` `f151dd2da` runtime'ı; hesap `a29test`, normal oyuncular; yang için
  `[SA]Admin` `/set`; kanıt `/root/acceptance/a29-before/`; geçici `root.pck` reproducer, orijinali SHA-256 ile geri
  kondu, `reproducer/pack-hashes.txt`). Reproducer: client konsoluna `gwbmake <ad>` → `net.SendAnswerMakeGuildPacket`.
  - **R1** seviye 1 `A29Low`, NPC'siz: lonca 6 `A29Low1` kuruldu, yang 300.000 → 100.000; `guild` + 15 `guild_grade` +
    `guild_member (15, 6, 1)` + `mark_index` `6 1`; core3 `AllocMark`, `Guild created: guildID=6`; db `GuildCreate 6`.
  - **R2** seviye 40 `A29High`, NPC 11004'ten ~13.600 birim uzakta: lonca 7 kuruldu. (Yangsız ilk deneme sessizce reddedildi:
    yang kontrolü sunucuda zaten var.)
  - **R3** kontrol, normal NPC akışı: lonca 8 kuruldu.
  - Önbellek yazıldıktan sonra DB'de yang her üçünde 100.000. `money_log`'da satır görülmedi (Unverified: o yol loglanıyor mu).
- `CInputMain::OnClick` NPC tıklamasında mesafe kontrol etmiyor (`game/char.cpp` `OnClick`) → quest uzaktan tetiklenebilir;
  niyet verilirken mesafe bu yüzden sunucuda ölçülüyor. Genel `OnClick` mesafesi ayrı madde (A-38).

## Reddedilen yaklaşımlar
- **Harita indeksini niyete bağlamak:** somut bypass yok. Haritalar arası her geçiş (warp, relog, çekirdek değişimi) CHARACTER
  nesnesini yeniden kuruyor, `Initialize()` niyeti sıfırlıyor (pool'un placement new'i dahil, `game/pool.h:248-253`);
  yerinde `Show()` yalnız aynı haritada (`game/dungeon.cpp:283-286`). NPC VID'i çekirdek başına artan sayaç, tekrar
  kullanılmıyor (`game/char_manager.cpp:67-71`). Eklenmedi.
- **`thecore_pulse()` ile TTL:** pulse kayıyor (`heart_idle` her gecikmede +1, 30 sn'den uzun duraklamayı kırpıyor);
  `get_global_time()` duvar saatine bağlı. `std::chrono::steady_clock` monoton ve zaten `server_metrics.h`/`sql_metrics.h`'de
  kullanılıyor. Okuma yalnız gerçek bir niyet varken yapılıyor.
- **Her reddi syserr'e yazmak:** client tetikleyebildiği için disk/DoS yüzeyi (A-14 sınıfı). Ret sessiz ya da mevcut
  yerelleştirilmiş mesajla; sayım A-40'a bırakıldı.
- **Ölümde niyeti temizlemek:** somut bypass yok (ölü oyuncu NPC'nin 1000 birim yakınında ve TTL içinde kalmak zorunda).
  Ölü oyuncunun cevabı bilerek kabul ediliyor.
- **Paket/client/şema değişikliği, genel rate limiter:** gerekmiyor. Mevcut genel paket limiter'ı yok (yalnız login IP
  limiti `game/input_auth.cpp:51` ve chat spam skoru `game/input_main.cpp:95-160`); genel mekanizma ayrı madde (A-41).

## Çözüm
- `game/guild_create_intent.h`: saf karar fonksiyonları `CanIssue` / `CanConsume`, sonuç `EResult`
  (`OK, NO_INTENT, EXPIRED, NPC_GONE, WRONG_NPC, TOO_FAR, LOW_LEVEL`). Parametreler: seviye 40, mesafe < 1000
  (`SHOP_MAX_DISTANCE` ile aynı ölçü, `DISTANCE_APPROX`), TTL 3 dk (bilinçli tasarım değeri; quest'in isim kutusunu yazmak
  için yeterli, yeniden kullanım penceresini sınırlı tutar).
- **Niyet yaşam döngüsü (CHARACTER üzerinde):**
  1. `game.request_make_guild` → `IssueGuildCreateIntent(current NPC)`: önce eski niyeti siler; NPC 11000/11002/11004,
     mesafe < 1000, seviye ≥ 40 ise NPC VID + vnum + `steady_clock` zamanını yazar ve isim kutusu paketini gönderir. Aksi
     hâlde paket gitmez, niyet yok.
  2. `AnswerMakeGuild` ilk iş olarak `ConsumeGuildCreateIntent()`: sonuç ne olursa olsun niyeti siler; TTL, aynı VID'de aynı
     guild manager vnum'u, mesafe < 1000 ve seviye ≥ 40'ı yeniden kontrol eder. Sonra mevcut kontroller değişmeden.
  3. Yeni CHARACTER nesnesi (giriş, relog, warp, kanal/çekirdek değişimi) niyetsiz başlar.
- **Ret davranışı:** `NO_INTENT` sessiz (yalnız değiştirilmiş client gönderir); diğerleri mevcut "<길드> 길드 생성에
  실패하였습니다." mesajı. Hiçbir ret yolu yang/item/guild/mark/DB/log koduna ulaşmıyor.
- **A-40'a bağlantı:** `EResult` ileride ortak taksonomiye (`no_intent`, `expired`, `npc_gone`, `wrong_npc`, `too_far`,
  `low_level`) sayılacak; mevcut sessiz yang reddi de aynı listeye girer. Bugün sayaç yok.

## Red-team (kod; runtime AFTER kabulünde)

| Sınıf | Kapatan |
|---|---|
| Niyetsiz paket (R1/R2) | `NO_INTENT`, ilk kontrol |
| Seviye < 40 | niyet verilmez + tüketimde `LOW_LEVEL` |
| Yanlış NPC | `IsGuildManagerVnum` verilişte; tüketimde aynı VID + aynı vnum |
| Uzaktan tıklama / niyetten sonra uzaklaşma | verilişte ve tüketimde mesafe < 1000 |
| TTL sonrası | `steady_clock`, `> TTL` → `EXPIRED` (sınır dahil geçerli) |
| Replay / ikinci gönderim / hızlı kopya | tüketim her sonuçta siler; çekirdek tek thread'li, iki paket sırayla işlenir |
| Geçersiz ad sonrası eski niyet | ad kontrolünden önce tüketildi; yeniden deneme yeni NPC konuşması ister |
| Relog, warp, harita/çekirdek değişimi | yeni CHARACTER nesnesi, `Initialize()` |
| Niyetten sonra seviye düşmesi | tüketimde seviye |
| NPC despawn/reload | VID tekrar kullanılmıyor → `NPC_GONE` |
| g11 INSERT hatası | niyet `CreateGuild`'den önce tüketiliyor; g11'in yan etkisiz dönüşü değişmedi; NPC'de yeniden niyet |

## Doğrulama
- `tools/guild/test-guild-create-intent.cpp`: 24/24 (VM, FreeBSD clang), 144 kombinasyonluk tarama dahil; 7 mutant (mesafe
  sınırında bir fazla, verilişte/tüketimde seviye kontrolü yok, vnum eşleşmesi yok, niyet bayrağı yok sayılır, TTL ×10, vnum
  aralığı) hepsi yakalandı.
- game derlemesi temiz; değişen dosyalarda uyarı yok.
- **Ucuz ret (kod):** `NO_INTENT` yolunda bool okuma + sıfırlama; `Find`, saat, mesafe yok; erken `return`. Paket başına genel
  iş girdi döngüsünde zaten var: `LogRecvPacket` RAM halka tamponu, `CPacketInfo::Start/End` iki saat okuması,
  `DESC::Log` (`m_pLogFile` hiç açılmıyor) (`game/input.cpp:130-152`).
- **AFTER kabulü (test VM, exact commit, yeni `a29after` fixture'ları, sınırlı spam testi):** bekliyor → RB-18.
