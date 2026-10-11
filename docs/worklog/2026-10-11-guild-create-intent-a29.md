# Lonca kurma paketinde sunucu yetkisi: tek kullanımlık niyet (A-29)

- **Tarih:** 2026-10-11
- **Tür:** düzeltme / karar
- **Alan:** server-src / tools
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#30](https://github.com/heyomert/metin2-development/pull/30) (merge `45f98140c`; RB-18 ve RB-16 g11 PASS)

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
| g11 INSERT hatası | niyet `CreateGuild`'den önce tüketiliyor; g11'in yan etkisiz dönüşü değişmedi; NPC'de yeniden niyet (runtime PASS, aşağıda) |

## Doğrulama
- `tools/guild/test-guild-create-intent.cpp`: 24/24 (VM, FreeBSD clang), 144 kombinasyonluk tarama dahil; 7 mutant (mesafe
  sınırında bir fazla, verilişte/tüketimde seviye kontrolü yok, vnum eşleşmesi yok, niyet bayrağı yok sayılır, TTL ×10, vnum
  aralığı) hepsi yakalandı.
- game derlemesi temiz; değişen dosyalarda uyarı yok.
- **Ucuz ret (kod):** `NO_INTENT` yolunda bool okuma + sıfırlama; `Find`, saat, mesafe yok; erken `return`. Paket başına genel
  iş girdi döngüsünde zaten var: `LogRecvPacket` RAM halka tamponu, `CPacketInfo::Start/End` iki saat okuması,
  `DESC::Log` (`m_pLogFile` hiç açılmıyor) (`game/input.cpp:130-152`).
- **AFTER kabulü (RB-18), test VM, exact commit `5158906f9` (`src=archive`, `dirty=0`; yedek
  `m2dev-20261011T123808Z-consistent`; kanıt `/root/acceptance/a29-after/`, adım başına `s*.txt`):** yeni hesap `a29after`
  (B29Low/B29Far/B29Act/B29Ok, normal oyuncu; seviye/yang `[SA]Admin` `/advance`, `/set`), reproducer `root.pck` v2
  (`gwbmake`, `gwbspam` 1..10000); orijinal paket sonda geri kondu, SHA-256 `6381c03b…` doğrulandı. BEFORE fixture'larına dokunulmadı.

  | Senaryo | Client | Sunucu/DB |
  |---|---|---|
  | (a) seviye 1, niyetsiz | mesaj yok, yang 300.000 | lonca/üye/derece/mark/`MAKE_GUILD` yok; DB yang 300.000 |
  | (b) seviye 40, NPC'den uzak, niyetsiz (BEFORE R2) | mesaj yok | aynı |
  | (c) niyet → İptal → uzaklaş → paket | `Creation of the guild has failed.` | aynı |
  | (d) niyet → NPC yanında ~4 dk → paket | `Creation of the guild has failed.` | aynı |
  | (e) `ab!c` → hemen eski niyetle paket | `This guild name is invalid.`, sonra mesaj yok | aynı |
  | (g) niyet → karakter seçimi → giriş (NPC'ye ~435, TTL içinde) → paket | mesaj yok | aynı; `DISCONNECT … SCMD_PHASE_SELECT` + `ENTERGAME` |
  | niyet → `/advance 39` → paket | `Creation of the guild has failed.` | aynı; DB B29Act yang 300.000 |
  | niyet + isim kutusu açıkken konsoldan paket | lonca kuruldu, 100.000 | lonca 9; geçerli niyet tek cevabı yetkilendiriyor (beklenen) |
  | hızlı kopya: niyet → `gwbspam 3` | tek "created", 100.000 | **tek** lonca 10, tek `MAKE_GUILD`/`GuildCreate`, sonraki id 11 |
  | (h) normal isim kutusu + replay | "created", 100.000; replay'de mesaj yok | tek lonca 11, sonraki id 12 |

  Önbellek yazıldıktan sonra DB yang: B29Low 300.000, B29Far 100.000, B29Act 100.000, B29Ok 100.000 (her kurulumda bir kez
  −200.000, retlerde değişiklik yok).
  Bütün retlerde syserr'de yeni satır yok (yalnız admin hareketinden `STATE_MOVE_ZERO_DURATION`, ilgisiz).
- **Sınırlı spam maliyeti (core3, niyetsiz, seviye 40 + 300.000 yang + loncasız karakter; tcpdump ile ulaşma kanıtı):**

  | | Temel | 1000 paket (17.000 bayt) | 10000 paket (170.000 bayt) |
  |---|---|---|---|
  | lonca/yang/item/DB | — | değişmedi | değişmedi |
  | core3 SQL `q`/`direct_n`/`err`; db SQL | 0; q=1 pushed=2 /10 sn | aynı | aynı |
  | syslog/syserr büyümesi (burst) | — | 0 | 0 |
  | süreç / bağlantı | 6/6 | 6/6, açık | 6/6, açık |
  | core3 CPU (burst saniyesi) | ~0,02 sn | 0,06 sn | 0,28 sn |
  | `io_us` (10 sn) | ~17.000–35.000 | 52.551 | 281.602 |
  | `work_max_us` | 1.200–6.700 | 26.204 | 99.628 |
  | `late_pulses` | 0 | 1 | 14 (yalnız core3) |

  **Ölçülen gerçek:** `gwbspam 1000/10000` (yalnız niyetsiz `ANSWER_MAKE_GUILD`, tek bağlantı) → SQL 0, log 0, ekonomik/DB
  yan etki 0; 6/6 süreç sağlıklı, bağlantı açık. 10000 burst'te core3'ün en uzun döngü turu ≈100 ms ve 14 geç pulse
  (1000'de 26 ms, 1). Fazladan `io_us` iki ölçümde paket sayısıyla yaklaşık doğrusal (~25 µs/paket). 4 çekirdekte aynı anda
  görülen 4–52 geç pulse (iş yok) VM kaynaklı, spam'e bağlanmadı.

  **Henüz hipotez (kanıt değil):** maliyetin A-29 ret mantığından değil genel paket/girdi işleminden geldiği. Dayanak: ret
  yolu bir bool okuyup dönüyor (kod); girdi döngüsü her pakette `CPacketInfo::Start/End` ile iki saat okuması yapıyor
  (`game/input.cpp:130-152`) ve bu VM'de bir okuma ~11,6 µs ölçülmüştü. Profil/karşılaştırmalı ölçüm yapılmadı; başka paket
  türleriyle aynı maliyetin oluştuğu ve gerçek donanımdaki değer ölçülmedi. → A-41 (ölçülmüş, yüksek öncelik).
- **RB-16 / g11 INSERT hatası, exact commit (kanıt `/root/acceptance/a29-after/g11/`; yedek
  `m2dev-20261011T171957Z-consistent`):** geçici `BEFORE INSERT ON player.guild` trigger'ı yalnız `AfterG11` adını
  `SIGNAL` ile reddetti. B29Low (seviye 40, 300.000 yang, loncasız) normal NPC akışıyla geçerli niyetle `AfterG11`:
  client "Creation of the guild has failed.", yang 300.000; `guild` 8 satır, sonraki id 12 (değişmedi), `guild_member`/
  `guild_grade` değişmedi, `mark_index`/`mark_0.tga` hash'i aynı, item 1 (aynı), `log.log`'da `MAKE_GUILD` yok;
  `Guild created`/`AllocMark`/`GuildCreate`/`GuildAddMember` yok; syserr `GUILD_CREATE: failed master_pid=18
  result=permanent errno=1644`, defter `insert.guild … errno=1644 result=permanent` (`build=5158906f9…`). NPC'de tekrar
  "Evet" isim kutusunu açtı (kilit yok; niyet yeniden verildi). Trigger kaldırıldı, `information_schema.TRIGGERS` 0. **PASS.**
- **Kanıtlamadığı:** NPC despawn/çekirdek değişimi (kod + birim testi); çok bağlantılı/ağ katmanı sel (A-41); maliyet
  hipotezi ve gerçek donanımda paket başına maliyet; g11 AMBIGUOUS (RB-16 ile aynı sınır).

## Bir dahaki sefere tuzaklar
- Reproducer konsolu Türkçe klavyede "ö" ile açılır; `gwbmake`/`gwbspam` yalnız geçici test paketinde var, repoya girmez.
- Quest'te "Evet" niyeti verir; isim kutusunda "İptal" sunucuya bir şey göndermez, niyet TTL boyunca kalır. Geçerli niyetle
  konsoldan giden paket Tamam düğmesiyle aynıdır (kabul edilir).
- `PackMaker.exe --output out` çıktı dizini yoksa "Failed to open output file" der; önce dizini oluştur.
- Çekirdek `syslog.log`'ları ~67 MB: her adımda bütün dosyayı grep'lemek dakikalar sürüyor ve VM'i yükleyip ölçümü bozabilir.
  Taban bayt ofsetini kaydedip `tail -c +<ofset>` ile yalnız yeni baytları oku.
- Spam ölçümünde monitörün süresi kullanıcı hazır olmadan dolabilir; ölçümden hemen önce yeniden başlat.
- Windows saati VM'den ~5 dk ileride olduğu için hareket eden her karakter ~300 ms'de bir `SPEEDHACK: slow timer` syslog
  satırı yazıyor (client'ın tetiklediği paket başına log; A-41).
