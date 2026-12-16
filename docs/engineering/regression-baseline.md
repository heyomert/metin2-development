# Regresyon tabanı (gerçek client ile kabul senaryoları)

**Ne için:** oyuncu verisini, ekonomiyi, çekirdek/harita geçişini ya da SQL/önbellek katmanını etkileyen bir değişiklikten sonra
"eski garantiler hâlâ geçerli mi" sorusunu aynı yöntemle cevaplamak. Senaryolar ilk kez PR #22 (AsyncSQL 2a) kabulünde,
FreeBSD test VM'de gerçek client'larla koşuldu (2026-10-07; ayrıntı `docs/worklog/2026-10-07-pr22-acceptance.md`).

**Ne zaman:** her PR'da hepsi değil. `docs/engineering/change-impact.md` §7, değişikliğin dokunduğu garantilere göre gerekli
senaryo ailesini seçer. Seçilmeyen senaryo için PR'da `Etkilenmiyor — <neden>` yazılır.

**Sayılar eşik değildir.** Aşağıda "ölçülen" diye geçen süreler, bayt ve deneme sayıları o günün tek bir koşusunun
değerleridir; ürün sınırı ya da geçme ölçütü olarak kullanılmaz. Geçme ölçütleri niteldir: kayıp yok, çift yok, sahiplik
doğru, kuyruk boşaldı, süreç düşmedi.

## Ortak kurallar
- **Ortam:** yalnız test VM (`ssh bsd`). Kurulum `m2dev-install-binaries.sh --policy test-vm`; öncesinde servis durmuşken
  `m2dev-backup consistent`; rollback çifti `share/bin/.prev.*` SHA-256 ile doğrulanır (`docs/build-and-run.md`).
- **Kimlik:** test edilen binary'nin `BUILD`, `deploy.log`, `version.txt` ve telemetri `build=` alanları aynı commit'i gösterir.
- **Önce/sonra:** mümkün olan her senaryo, kabul edilmiş önceki binary ile de koşulur (`change-impact.md` §6 madde 3).
- **Kesinti:** yalnız `tools/acceptance/outage.sh` ile; MariaDB'yi süre sonunda kendisi geri başlatır, kanıtı toplar.
  Client'a "şimdi" sinyali, MariaDB kapandıktan **sonra** ve agent mesajını bitirerek verilir (çalışan bir komutun
  ortasında yazılan metin kullanıcıya ulaşmayabilir).
- **Kanıt kaynakları:** `log/syserr.log`, `log/metrics_*.log` (`late_pulses`, `work_max_us`, `iter_gap_max_us`, `hb_us`,
  `io_us`), `log/sql_*.log` (`q`, `cq`, `q_bytes`, `oldest_ms_max`, `retry`, `res_*`, SAVE sayaçları),
  `log/sql_failures_*.log`, db `syslog.log` (`[PLAYER_LOAD] … gold`), `log.log` tablosu (oyun olayları), `player`/`item`/
  `player_index` tabloları. Okuma: `tools/metrics/m2metrics.py` (`--sql`, `--failures`).
- **Gizlilik:** raporlarda SQL metni, parola/özet, IP yazılmaz; DB kullanıcı yetkileri `IDENTIFIED BY` filtrelenerek okunur.
- **Temizlik sonrası admin kontrolü veri değiştirmez:** yalnız giriş + çıkış; item kullanma, ticaret, hareket dışı eylem yok. Değişirse
  (`log.log`, `loginlog2`, core `USE_ITEM`) kanıtıyla kaydedilir ve sonraki taban karşılaştırmasında açıklanır (RB-29 BEFORE: admin
  "Critical Strike" kullandı, fixture dışı `item`/`affect`/`player` parmak izleri değişti; `docs/worklog/2026-10-19-guild-war-reservation-read-d24.md`).

## Senaryolar
Her senaryo: **Amaç · Ön koşul · Adımlar · Client gözlemi · Sunucu/DB kanıtı · PASS · Kanıtlamadığı.**

### RB-01 Giriş / karakter seçimi / haritaya giriş
- **Amaç:** temel oturum akışı. **Ön koşul:** 6/6 süreç, kimlik doğrulandı.
- **Adımlar:** giriş → karakter seç → haritaya gir.
- **Client:** oyuna giriş, takılma yok. **Kanıt:** `ENTERGAME … map_index`, çekirdekte `users_local` artar, syserr'de yeni hata yok.
- **PASS:** giriş tamamlanır; syserr'de açıklanmamış yeni satır yok. **Kanıtlamadığı:** yük altında giriş.

### RB-02 Karakter oluşturma (başarı)
- **Amaç:** yeni karakterin doğru id ve hesap slotuna bağlanması. **Ön koşul:** hesapta boş slot.
- **Adımlar:** karakter oluştur (benzersiz ad), oyuna gir.
- **Kanıt:** `player` yeni satır, id önceki en yüksekten büyük; `player_index` ilgili `pidN` = bu id; diğer slotlar değişmedi.
- **PASS:** id ve slot doğru, başka hesabın/karakterin id'si yok. **Kanıtlamadığı:** eşzamanlı oluşturma.

### RB-03 MariaDB kapalıyken karakter oluşturma (güvenli başarısızlık)
- **Amaç:** başarısız oluşturmanın başarı ya da yanlış id üretmemesi (A-17). **Ön koşul:** RB-02 geçti.
- **Adımlar:** oluşturma formunu hazırla (onaylama) → MariaDB'yi durdur → "şimdi" → onayla → MariaDB'yi başlat.
- **Client:** "oluşturulamaz" mesajı. **Kanıt:** db syslog `GD::PLAYER_CREATE`; defterde `select.player_index … not_delivered`;
  `player`'da o ad yok; en yüksek id ve `player_index` değişmedi.
- **PASS:** satır yok, stale id yok, slot değişmedi. **Kanıtlamadığı:** INSERT anında düşen DB (ilk okuma önce düşer; bu yol
  `tools/sql-reliability` D4/D5 ile kanıtlı).

### RB-04 Normal ticaret (iki client)
- **Amaç:** item sahipliği ve yang korunumu. **Ön koşul:** iki hesap, iki karakter yan yana.
- **Adımlar:** A → B bir item (yığını bölmeden) + yang; iki taraf onaylar; ikisi de çıkıp girer.
- **Kanıt:** `log.log` `EXCHANGE_GIVE`/`EXCHANGE_TAKE` her ticaret için birer kez (yang yalnız > 1000 ise loglanır,
  `game/exchange.cpp:477`); `item` satırı tek ve `owner_id` = B; toplam item sayısı değişmedi; çift kimlik yok
  (`GROUP BY id HAVING COUNT(*) > 1` boş); yang: db `[PLAYER_LOAD] … gold` önce/sonra ve önbellek yazıldıktan sonra `player.gold`.
- **PASS:** item yalnız B'de, kayıp/çift yok, A'nın eksiği = B'nin artışı. **Kanıtlamadığı:** yığın bölme, iptal edilen ticaret.

### RB-05 Depo (safebox)
- **Amaç:** depo üzerinden aynı hesabın karakterleri arasında item aktarımı. **Adımlar:** karakter 1 koyar, karakter 2 alır.
- **Kanıt:** `SAFEBOX PUT/GET` logları; `save_safebox_err=0`; item'ın son sahibi ve penceresi doğru.
- **PASS:** item kaybı/çifti yok. A-19 (PR-2) sonrası aynı hesabın yeni karakteri ücret ödemez ve `insert.safebox` 1062
  **görülmez**; görülürse regresyondur (öncesinde beklenen bir satırdı). Hesap aktivasyonu senaryoları:
  `docs/engineering/safebox-activation.md` bölüm 8.

### RB-06 Kayıt ve tekrar giriş kalıcılığı
- **Amaç:** önbellekteki verinin MariaDB'ye yazılması. **Adımlar:** işlemlerden sonra çık → gir → aynı karakteri yükle.
- **Kanıt:** SAVE sayaçlarında `_err=0`; db `[PLAYER_LOAD]` yang; önbellek yazıldıktan sonra (`save_player_ok` artar)
  `player.gold`/konum/seviye aynı.
- **PASS:** client'taki değerler = yükleme kaydı = DB satırı. **Kanıtlamadığı:** db çökmesinden sonra (önbellekteki son
  dakikalar, `docs/backup.md`).

### RB-07 MariaDB kesintisi, oyuncu bağlıyken (boşta / yükleme)
- **Amaç:** geçici bağlantı hatasında kayıpsız, sıralı tekrar. **Adımlar:** `outage.sh --seconds <n>`; istenirse kesinti
  anında karakter seç ("Başla").
- **Kanıt:** 6/6 süreç ve PID'ler aynı; syserr'de bağlantı başına durum değişiminde birer satır (değer yok); `retry` artar,
  `stuck_conns`/`oldest_ms_max` büyür, DB dönünce `ok` artar ve `q`/`cq`/`q_bytes` kesinti öncesi düzeyine iner;
  `res_*` ve defter artışı yok.
- **PASS:** kayıp yok, kalıcı hata yok, kuyruk boşaldı, süreç düşmedi. **Kanıtlamadığı:** çok uzun kesinti (A-18 RST sınırı).

### RB-08 Aktif savaş sırasında kesinti
- **Amaç:** oyun döngüsünün DB'yi beklememesi. **Adımlar:** kesinti boyunca mob/Metin'e vur, skill/iksir kullan, hareket et.
- **Kanıt:** oyuncunun çekirdeğinde `work_max_us`/`iter_gap_max_us`/`late_pulses` kesinti öncesiyle aynı düzey; bütün
  çekirdeklerde aynı anda büyüyen aralık + küçük iş = VM, döngü değil (`docs/monitoring.md`).
- **PASS:** client'ta kesinti hissedilmez; döngü ölçümleri kesintisiz pencerelerle aynı düzey. **Kanıtlamadığı:** yoğun yük.

### RB-09 Mob ölümü / drop / toplama (kesinti sırasında)
- **Kanıt:** `GET`/`GET_GOLD` logları DB dönünce yazılır (zamanı yazıldığı an, `NOW()`); toplanan item kimlikleri
  `item`'da, sahibi doğru; çift kimlik yok.
- **PASS:** toplanan her item tek satır ve doğru sahipte.

### RB-10 Item / EXP / yang kalıcılığı (kesinti sonrası)
- **Adımlar:** DB dönünce envanter/EXP/yang kontrol → çık → gir.
- **Kanıt:** RB-06 ile aynı; bilinçli GM işlemleri (ör. `advance`) komut kaydıyla ayrılır.
- **PASS:** değerler korunur.

### RB-11 Kesinti sırasında çekirdekler arası warp
- **Amaç:** çekirdek değişiminin kesintide kontrollü davranması. **Ön koşul:** hedef haritanın başka çekirdekte olduğu
  `CONFIG`'teki `MAP_ALLOW` ile doğrulanır.
- **Adımlar:** MariaDB kapalıyken `goto`.
- **Client:** warp bekler, DB dönünce tamamlanır. **Kanıt:** `WarpSet … current map A target map B`, eski çekirdekte
  `P2P: Logout`, yeni çekirdekte `LOGIN_BY_KEY` → DB dönünce `LoginSuccess` → `player_load` → `ENTERGAME … map_index B`
  hedef koordinatla.
- **PASS:** doğru harita ve konum, kopma/geri atma yok, tekrar girişte aynı. **Kanıtlamadığı:** client'ın bekleme sınırı
  (uzun kesinti, roadmap A-22).

### RB-12 MariaDB kapalıyken iki client ticaret
- **Adımlar:** RB-04, MariaDB kapalıyken; ticaret penceresi "şimdi"den sonra açılır.
- **Kanıt:** core syslog `Exchange … ACCEPT` zamanları kesinti içinde; RB-04'ün bütün kanıtları DB dönünce ve önbellek
  yazıldıktan sonra.
- **PASS:** RB-04 ile aynı.

### RB-13 Kapanış (shutdown) boşaltması
- **Adımlar:** oyuncu yokken `service m2dev stop`.
- **Kanıt:** db `reason=final` satırlarında `q=0 cq=0 unexecuted_at_quit=0 q_bytes=0`; game çekirdeklerinde "End of pid";
  db syserr'de yalnız bilinen satırlar.
- **PASS:** çalıştırılmayan mesaj yok ya da her biri sayaç + defterde. **Kanıtlamadığı:** game'in kapanış özeti (log
  kapandıktan sonra yazılır; sayaç/defter yeterli).

### RB-14 Log güvenliği ve hata defteri
- **Kanıt:** kurulumdan sonraki bütün AsyncSQL/`[SLOW-*]` satırlarında SQL metni, tırnak, test karakter/hesap/lonca adları ve
  IP sayısı 0; defter dosyası `0600`; defter satırı sayısı = `res_*` artışı; `ledger_dropped`/`ledger_write_errors` 0
  (değilse açıklanır).
- **PASS:** sızıntı 0, defter sayaçlarla tutarlı. **Kanıtlamadığı:** defterin yük altındaki kapasitesi.

### RB-15 İsim değiştirme (Tincture of the Name, 71055)
- **Amaç:** item ve bekleme süresi yalnız ad gerçekten değiştiğinde tüketilir; ad listede, oyunda ve DB'de tutarlı (A-17 g19,
  `docs/worklog/2026-10-10-change-name-a17.md`).
- **Ön koşul:** seviye ≥ 35, loncasız, partisiz, evli değil, `chagne_name.next_time` dolmamış bir test karakteri; item GM
  `/item 71055` ile (test karakterine geçici `common.gmlist` satırı; testten sonra kaldırılır). Messenger etkisini görmek
  için karaktere iki yönlü bir `messenger_list` fixture'ı.
- **Adımlar:** (a) DB açıkken yeni adla kullan; (b) kullanılan bir adla kullan; (c) isim kutusu açıkken `outage.sh`, MariaDB
  kapandıktan sonra adı yaz; (d) UPDATE hatası yolu için (tam kesintide ad kontrolü önce düşer) test VM'de yalnız bir ada
  özel geçici `BEFORE UPDATE` trigger'ı (`SIGNAL`), test sonrası kaldırılıp `information_schema.TRIGGERS` ile doğrulanır.
  Her birinden sonra **tam giriş** (giriş ekranına dön → gir): "Karakter değiştir" ekranı ilk girişteki listeyi gösterir,
  kanıt değildir (`game/cmd_general.cpp:303-310`). (c)'de ayrıca çıkıştan 10 dk sonra (`g_iLogoutSeconds`, `db/Main.cpp:34`,
  önbellek boşalır) tekrar gir.
- **Kanıt:** `player.name`, `player.item` (vnum 71055), `messenger_list`, `log.change_name`, `log.log` (`CHANGE_NAME`),
  `player.quest` (`chagne_name.next_time`), syserr `CHANGE_NAME: failed pid=… step=… result=…`, hata defteri
  (`select.player`/`update.player`).
- **PASS:** (a) ad listede ve oyunda yeni, DB yeni, item gitti, messenger temizlendi, log ve bekleme süresi yazıldı.
  (b) "name is not available", hiçbir şey değişmedi. (c) ve (d) "could not be changed" mesajı, item ve messenger duruyor,
  bekleme süresi ve `change_name` log satırı yok, ad listede, oyunda ve DB'de eski; syserr `step=check` (c) / `step=update` (d).
- **Kanıtlamadığı:** AMBIGUOUS (sorgu gönderildi, cevap okunamadı) uçtan uca üretilemiyor; karar mantığı
  `tools/change-name/test-change-name-logic.cpp` ile. Aynı anda aynı adı seçen iki oyuncu (g18 yarışı, ayrı iş).

### RB-16 Lonca kurma (NPC, 200.000 yang)
- **Amaç:** ücret yalnız gerçekten kurulan loncada alınır; başarısız kurmada DB'de ve işaret dosyasında iz kalmaz; lider
  loncasına eklenir (A-17 g11, `docs/worklog/2026-10-11-guild-create-a17.md`).
- **Ön koşul:** seviye ≥ 40, loncasız, ≥ 200.000 yang ayrı bir test karakteri (GM `/level`, `/set <ad> gold <eklenecek>`
  için geçici `common.gmlist` satırı). Başlamadan önce `share/mark/` dosyalarının kopyası ve lonca tablolarının durumu
  kaydedilir (yedek yalnız SQL içerir, işaret dosyalarını içermez).
- **Adımlar:** (a) yalnız bir ada özel geçici `BEFORE INSERT ON guild` trigger'ı (`SIGNAL`) ile o adla kur; (b) aynı oturumda,
  trigger kaldırıldıktan sonra başka adla kur; (c) tam giriş ve servis yeniden başlatma sonrası tekrar gir. Trigger testten
  sonra kaldırılıp `information_schema.TRIGGERS` ile doğrulanır.
- **Kanıt:** client mesajı, yang (önbellek yazıldıktan sonra DB'de de), lonca paneli; `guild`, `guild_member`, `guild_grade`,
  `share/mark/mark_index`; game syslog `Guild created`, `AllocMark`, `GUILD: AddMember`; db syslog `GuildCreate`,
  `GuildAddMember`; syserr `GUILD_CREATE: failed master_pid=…`; hata defteri `insert.guild`.
- **PASS:** (a) "Creation of the guild has failed.", yang değişmez, lonca paneli boş, tablolarda ve `mark_index`'te değişiklik
  yok, NPC'de isim kutusu tekrar açılıyor. (b) "guild has been created", −200.000 yang, lonca satırı + 15 derece +
  `guild_member (pid, id, 1)` + işaret yuvası, panelde lider. (c) lonca ve üyelik kalıcı.
- **Kanıtlamadığı:** AMBIGUOUS (INSERT uygulandı, id okunamadı) uçtan uca üretilemiyor; db'nin `guild_id = 0` reddi normal
  client ile tetiklenemiyor (kod + birim testi). Üyelik INSERT'inin normal kurulumda başarısız olması (A-27).

### RB-17 Lonca savaşı bahsi (gözlemci NPC, iade)
- **Amaç:** bahis kabulü, her ret yolunda iade (`item_award` → depoda Coins → yang) ve yeniden başlatma/beraberlik sonrası
  kalıcılık (A-17 d29, A-31; `docs/worklog/2026-10-11-guild-war-bet-quest.md`).
- **Ön koşul:** deposu aktif ayrı bir test hesabı; yang için geçici `common.gmlist` satırı; **senaryo başına ayrı**
  `guild_war_reservation` (`type=1` battle, `started=0`, gelecek zaman; lonca adları yalnız harf+rakam, A-37). Bahis
  kaydı savaş id'si başına olduğu için senaryolar birbirini kirletmez.
- **Adımlar:** (T1) başarı; (T2) yalnız o savaş+hesap için geçici `BEFORE INSERT ON guild_war_bet` trigger'ı (kalıcı INSERT
  hatası); (T3) `outage.sh` sırasında bahis; (T4) iadeler teslim edilmeden yeniden başlatma; (T6) bir rezervasyonun zamanı
  geçmişe çekilip yeniden başlatma (`BootReserveWar` → beraberlik iadesi). Trigger sonra kaldırılıp doğrulanır.
- **Kanıt:** client mesajı (`_115_say`, tekrar denemede `_70_say`), yang (önbellek yazıldıktan sonra DB'de de),
  `guild_war_bet`, `guild_war_reservation.bet_from/bet_to`, `item_award` (50026, `socket0`, `taken_time`), depoda Coins ve
  kullanınca yang; db syslog `GuildWarReserve::Bet`, `WAR_RESERVE`, `WAR_REWARD`; hata defteri `insert.guild_war_bet`.
- **PASS:** (T1) yang −tutar, bahis satırı, toplam güncel; (T2/T3) yang −tutar, bahis satırı yok, tam bir `item_award`,
  teslimde yang +tutar; (T4) iade kalır ve teslim edilir; (T6) beraberlikte bahis iade edilir. Çift iade yok.
- **Kanıtlamadığı:** kazanan ödemesi (`CGuildWarReserve::End`, gerçek savaş gerekir), AMBIGUOUS ve önbellek kaybı (A-27),
  deposu `INACTIVE` hesapta iade (A-34).
- **İlk koşu (PR #29, 2026-10-11, exact commit `10c3d7da8`; tekrar ölçüt değil):** T1, T2, T3, T4, T6 PASS; yang 599.500 →
  (3 bahis −30.000, 3 iade +30.000) → 599.500, çift iade yok. Ayrıntı worklog'da.

### RB-18 Lonca kurma yetkisi (değiştirilmiş client, A-29)
- **Amaç:** `ANSWER_MAKE_GUILD` yalnız sunucunun verdiği tek kullanımlık niyetle kabul edilir (lonca NPC'si 11000/11002/11004,
  mesafe < 1000, seviye ≥ 40, TTL 3 dk); her ret fail-closed ve ucuz (`docs/worklog/2026-10-11-guild-create-intent-a29.md`).
- **Ön koşul:** ayrı test hesabı, normal oyuncular (gmlist yok; seviye/yang GM karakterinden `/advance`, `/set`); geçici
  reproducer `root.pck` (konsol `gwbmake <ad>` → tek paket, `gwbspam <n> <ad>` → n paket); orijinal paket SHA-256 ile
  kaydedilir ve test sonunda birebir geri konup doğrulanır. Başlamadan önce `share/mark/` kopyası ve lonca tablolarının durumu.
- **Adımlar:** (a) niyetsiz paket, seviye < 40; (b) niyetsiz paket, seviye ≥ 40, NPC'den uzak; (c) niyet alıp uzaklaşınca;
  (d) niyet alıp TTL'i bekleyince; (e) geçersiz adla cevap, sonra aynı niyetle tekrar; (f) başarıdan sonra replay;
  (g) niyet sonrası relog/warp; (h) normal NPC akışı (kontrol); (i) sınırlı spam: kısa temel ölçüm, `gwbspam 1000`, temizse
  tek seferlik `gwbspam 10000`; (j) RB-16 (g11 INSERT hatası; geçici trigger için ayrı onay ve consistent yedek).
- **Kanıt:** client mesajı; yang/item (önbellek yazıldıktan sonra DB'de de); `guild`, `guild_member`, `guild_grade`,
  `share/mark/mark_index` hash'i; game syslog `Guild created`/`AllocMark`/`AddMember`, db `GuildCreate`; `log.log`
  `MAKE_GUILD`; spamde `log/metrics_*.log` (`work_max_us`, `iter_gap_max_us`, `late_pulses`), ilgili çekirdeğin CPU'su,
  `log/sql_*.log` sayaçları, `syserr`/`syslog` satır sayısı, bağlantı ve 6/6 süreç.
- **PASS:** (a)–(g) lonca yok, `guild_member`/`guild_grade` yok, işaret yuvası yok, yang/item değişmez; (a)/(b)/(f) sessiz,
  (c)/(d) mevcut "creation failed" mesajı; (e) geçersiz ad mesajı ve ardından tekrar sessiz. (h) lonca kurulur, −200.000.
  (i) SQL artışı 0, paket başına log 0, ekonomik/DB yan etki 0, bağlantı açık, 6/6 süreç; tick/CPU ölçümü olduğu gibi raporlanır
  (belirgin gecikme varsa PASS sayılmaz, A-41'e yüksek öncelikli bulgu).
- **Kanıtlamadığı:** ağ katmanı paket seli ve çok bağlantılı saldırı (A-41); NPC despawn/çekirdek değişimi yalnız kod +
  birim testi; reddin sayılması (A-40, bugün sayaç yok).
- **İlk koşu (PR #30, 2026-10-11, exact commit `5158906f9`; tekrar ölçüt değil):** (a)–(h), relog, seviye düşürme, hızlı kopya
  (`gwbspam 3` → tek lonca) PASS; (i) 1000 ve 10000 paket: SQL 0, log 0, ekonomik/DB yan etki 0, 6/6 süreç, bağlantı açık;
  core3 en uzun tur 26 ms / ≈100 ms, geç pulse 1 / 14 (ölçülen; kaynağın genel girdi işlemi olduğu hipotez → A-41).
  (j) RB-16 g11 (geçici trigger, normal NPC akışı) PASS: lonca/üye/derece/mark/item/log yan etkisi yok, yang alınmadı, trigger
  kaldırıldı. Ayrıntı worklog'da.

### RB-19 Karakter yükleme sahipliği ve sonuç bağlama (A-17 `QUERY_PLAYER_LOAD`)
- **Amaç:** yükleme yalnız hesabın kendi slotlarındaki karakteri yükler; item/quest sonuçları yalnız kendi karakterine
  uygulanır; oluşturma ve silme sonrası slotlar günceldir; game ile db aynı build'dir
  (`docs/worklog/2026-10-11-player-load-guards.md`).
- **Ön koşul:** ayrı test hesabı; item'lı ve quest'li bir karakter, hiç oyuna girmemiş (item ve quest satırı olmayan) bir
  karakter; exact commit game+db çifti (installer).
- **Adımlar:** (a) RB-01 giriş/seçim/oyun; (b) karakter oluştur → hemen seç; (c) karakter sil → aynı slota oluştur → hemen
  seç; (d) RB-06 relog (cache yolu) ve karakter seçimine dönüp tekrar giriş; (e) RB-11 çekirdek/kanal warp; (f) boş item/
  quest karakteriyle giriş; (g) yükleme sırasında `outage.sh` ile PLAYER sorgu hatası.
- **Kanıt:** client (envanter, quest durumu, affect'ler); game syslog `ITEM_LOAD: COUNT`, `QUEST_LOAD: count`,
  `PLAYER_LOAD_DENIED` (beklenmez); db syslog `[PLAYER_LOAD]`, `QID_PLAYER`; syserr `legacy ITEM/QUEST_LOAD` ve `does not
  fit` (beklenmez); DB `item`/`quest`/`affect` önce = sonra; 6/6 süreç.
- **PASS:** (a)–(f) item, quest, affect korunur, yeni karakter hemen yüklenir, silinen karakterin pid'i reddedilir,
  warp değişmez; (g) db `PLAYER_LOAD_FAILED` gönderir, veri değişmez (client'ın FAILED sonrası davranışı PR-B kapsamı).
- **Kanıtlamadığı:** değiştirilmiş client ile çift seçim (runtime denenmedi; korumalar koddan ve birim testinden);
  ITEM/QUEST/AFFECT sorgu hataları (cevapsız, önceden var).
- **İlk koşu (PR #31, 2026-10-11, exact commit `6a3f361aa`, kod `b83e1ad53`; tekrar ölçüt değil):** (a) RB-01, (b) oluştur →
  hemen seç, (c) sil → oluştur → hemen seç, (d) RB-06 cache/relog, (e) RB-11 core3 → core1 warp, normal ve (f) boş ITEM/QUEST,
  toparlanma/süreç sağlığı **PASS**; olumsuz kontroller (`DENIED`, `PLAYER_LOAD_ERROR`, legacy, boyut, PID) 0. (g) **runtime
  UNVERIFIED:** 63 sn kesintide 2a geçici hata yolu sorguları yerinde tekrar etti, PLAYER sorgusu sonunda başarılı; FAILED
  tetiklenemedi. Client her seçimde `LOGIN_BY_KEY` ile yeniden bağlanıyor (`LoginData` yenilenir). Ayrıntı worklog'da.

### RB-20 Lonca liderliği devri (Successor Ring 71099, A-17 d27)
- **Amaç:** devir bir kez uygulanır, yüzük bir kez tüketilir; ACK sonrası lonca verisi (seviye, exp, beceri) sıfırlanmaz; bütün
  çekirdeklerde lider ve iki derece DB ile aynı olur; kendine devir reddedilir (`docs/worklog/2026-10-12-guild-master-change.md`).
- **Ön koşul:** test loncası; lider ve seviye ≥ 40 bir üye aynı çekirdekte çevrimiçi; mümkünse başka çekirdekte çevrimiçi üçüncü
  bir üye. Lidere iki adet 71099 (`ANTI_GIVE`: GM `/i` ya da onaylı DB item satırı). Başlamadan önce `guild` (master, level,
  exp, skill), `guild_member` (pid, grade) ve liderin 71099 sayısı kaydedilir; `m2dev-backup consistent`.
- **Adımlar:** (a) yüzükle üyeye devir; (b) iki client'ta ve üçüncü üyede lonca paneli; (c) devirden sonra lonca seviyesi, exp ve
  beceriler; (d) eski lider kalan yüzüğü kullanır (artık lider değil); (e) yeni lider kendi adını girer; (f) relog ve servis
  yeniden başlatma sonrası kalıcılık.
- **Kanıt:** db syslog `GUILD_CHANGE_MASTER: applied guild=… from=… to=…` ve iki `grade=… changed=…`; game syslog
  `GUILD_CHANGE_MASTER: guild=… master … -> …` her çekirdekte; syserr'de `GUILD_CHANGE_MASTER: inconsistent`, `refresh failed`,
  `ACK without members` yok; DB `guild.master`, `guild_member.grade`; liderin 71099 sayısı; `guild` seviye/exp/skill önce = sonra.
- **PASS:** (a) DB master = üye, üye derece 1, eski lider 15; tam bir yüzük eksildi. (b) panellerde yeni lider ve dereceler,
  üçüncü üyenin çekirdeğinde de. (c) değişmedi. (d) "lider değil" mesajı, yüzük duruyor, DB değişmedi. (e) quest reddeder, yüzük
  duruyor. (f) lider ve dereceler kalıcı.
- **Kanıtlamadığı:** bayat ikinci istek (CAS 0 satır) gerçek client ile güvenilir üretilemez (ms penceresi; kanıt birim testi +
  kod); AMBIGUOUS ve R5; R1–R3 yarışları; yüzük iadesi ve bayrak korelasyonu (deferred, A-43).
- **İlk koşu (PR #33, 2026-10-12, BEFORE `c5c20caa3`, AFTER exact head `3f37e9608`; tekrar ölçüt değil): PASS.** Ön koşulda
  yüzük karakterin kendisine `/item 71099` ile verildi (geçici gmlist GOD; tek tek). (a) BEFORE: aynı anda iki `QUEST remove`
  satırı, 0 yüzük; AFTER: bir silme, 1 yüzük; DB master = üye, üye 1, eski lider 15; ACK anında `GUILD: loading guild id` BEFORE'da
  dört çekirdekte var, AFTER'da yok. (b) AFTER'da üye listesi ve "Savaş İlanı" düğmesi relogsuz yeni lidere geçti (BEFORE'da relog
  gerekti); dört çekirdek aynı anda `master 27 -> 28`; `/gstate` core3 ve core1'de DB ile aynı. (c) seviye 2 / exp / skill_point /
  ladder_point önce = sonra. (d) "lider değil", yüzük durdu. (e) quest reddetti, yüzük durdu. (f) relog ve R3 sonrası DB, bellek,
  client ve yüzük sayıları aynı. Ek adım (yalnız AFTER): 40 sn `SELECT … FOR UPDATE` + ROLLBACK ile bayat ikinci istek → db
  `not applied … (master is no longer from)`, üçüncü üyenin derecesi değişmedi, ikinci yüzük yine tüketildi (A-43 c, açık); kilit
  db syserr'e `[SLOW-DB] … 31857 ms family=update.guild` ve `heart_idle losing 31 seconds` yazdı: kontrollü test yan etkisi
  (timeout/bağlantı kaybı/AMBIGUOUS yok, CAS APPLIED). Fixture dışı `guild`/`guild_member`/`guild_grade` parmak izleri her adımda
  aynı; normal yolda yeni syserr ve `sql_failures` yok. Kanıtlamadığı aynen geçerli; ayrıca bayat yarışın BEFORE kontrollü
  karşılaştırması yapılmadı, gold (0) ve `skill` (harcanmadı) korunması ayırt edici değil. Ayrıntı:
  `docs/worklog/2026-10-12-guild-master-change.md`.

### RB-21 İmparatorluk değiştirme (Tincture of Kingdoms 71054, A-17 g6)
- **Amaç:** hesapta yüklü bir loncada karakter varken imparatorluk değişmez; lonca kontrolü DB hatasında atlanmaz (fail-closed); yang,
  71054 ve bekleme süresi yalnız başarıda alınır (`docs/worklog/2026-10-12-change-empire-g6.md`).
- **Ön koşul:** yalnız fixture karakterleri olan bir hesap (imparatorluk hesap düzeyinde; Claude hesap açamıyor, izole `pr2b`/`pr2c`
  kullanılır): lonca lideri bir `Alt`, loncasız bir `Ana` (500.000+ yang, 71054); geçici GOD gmlist (`/item`, `/makeguild`, quest'te
  bekleme süresi sıfırlama). Önce consistent yedek ve fixture dışı parmak izleri (`player_index`, `guild*`, `change_empire`, `player`,
  `item`, `quest`). Hata enjeksiyonu: kısa `LOCK TABLES player.guild_member WRITE` + yalnız `SELECT guild_id FROM guild_member WHERE
  pid=…` için `KILL QUERY` (kilit süresince `guild_member`'a dokunan her oturum bekler; yalnız boşta test VM, başka client yok);
  kilit tutucu süreli ve çıkışta sunucu tarafından `KILL CONNECTION`.
- **Adımlar:** (a) Alt loncadayken Ana 71054'ü kullanır; (b) aynı adım enjeksiyonla; (c) Alt loncayı dağıtır, Ana normal değişim;
  (d) relog. BEFORE'da (b) imparatorluğu değiştirirse AFTER'dan önce hesap imparatorluğu ve `change_empire` satırı geri alınır.
- **Kanıt:** client mesajı, yang, 71054; `player_index.empire`, `change_empire`; game syslog `USE_ITEM Tincture of Kingdoms`,
  `QUEST remove a item vnum 71054`; syserr `CHANGE_EMPIRE: guild check failed …`; SQL hata defteri `select.guild_member errno=1317`;
  enjeksiyon logu (kesilen oturum ve pid'ler).
- **PASS:** (a) ret 2, değişiklik yok; (b) AFTER'da 0: imparatorluk, yang, 71054 ve bekleme süresi aynı, tek `sys_err`, yalnız ilk slot
  sorgusu kesilir; (c) 999, yang ve 71054 alınır; (d) kalıcı; fixture dışı parmak izleri aynı.
- **Kanıtlamadığı:** NOT_DELIVERED ve PERMANENT sınıfları (birim testi kapsar); bekleme bayrağının DB'deki satırı (oyun içi davranışla
  doğrulanır); boş slot / pid 0.
- **İlk koşu (PR #34, 2026-10-12, BEFORE `3f37e9608`, AFTER exact `06b477feb`; tekrar ölçüt değil): PASS.** Fixture hesap 5 (`pr2c`;
  testten önceki tek karakteri `SbC1` kullanıcı tarafından silinmişti), `RB21Ana`/`RB21Alt`, lonca `RB21Guild`. (a) BEFORE ve AFTER
  ret 2. (b) BEFORE: 4 sorgu kesildi, 999, empire 3 → 1, `change_empire` satırı, 71054 alındı, yang 600.000 → 100.000; geri alındı.
  AFTER: 1 sorgu kesildi, 0, `CHANGE_EMPIRE: guild check failed pid=30 checked=0 result=ambiguous errno=1317`, diyalog mesajsız
  kapandı; empire 3, yang 600.000, 71054 yerinde. (c) AFTER 999, empire 3 → 1, 71054 alındı, yang 100.000; diyalog normal açıldı (A2
  bekleme süresi yazmamıştı; DB'de bayrak satırı görülmedi, yalnız oyun içi kanıt). (d) kalıcı. SQL 1317 satırları (4 + 1) yalnız
  enjeksiyondan; `[SLOW-GAME]` yok. Cleanup PASS, fixture dışı parmak izleri aynı, temizlik sonrası normal giriş PASS. Kanıt
  `/root/acceptance/rb21/`.

### RB-22 Karakter seçiminde zorunlu isim değiştirme (`change_name=1`, A-17 d16)
- **Amaç:** bayraklı karakter seçilmeden önce yeni ad ister; ad yalnız DB'ye gerçekten yazıldığında "değişti" denir; başarısız
  yazımda bayrak korunur ve tekrar denenebilir (`docs/worklog/2026-10-13-select-rename-d16.md`).
- **Ön koşul:** izole fixture hesabı (Claude hesap açamıyor; `pr2b`/`pr2c`), client'tan açılmış bir karakter; `change_name=1`
  **servis dururken** verilir (önbelleği canlı karakterde bayrak yok sayılır). Hata enjeksiyonu: yalnız hedef ada geçişi reddeden
  `BEFORE UPDATE ON player` trigger'ı (`DELIMITER` içeren dosyadan), kullanmadan önce fixture satırında doğrulanır. Önce consistent
  yedek ve fixture dışı parmak izleri.
- **Adımlar:** (a) karakter → Başla: isim penceresi; (b) başka karakterin adı; (c) trigger'ın reddettiği ad, ardından Başla;
  (d) trigger kaldırılır, aynı adla tekrar; (e) Başla → oyun; (f) relog.
- **Kanıt:** client mesajı, listedeki ad, oyundaki ad; `player.name`, `player.change_name`; db syserr
  `CHANGE_NAME_SELECT: failed …`; db SQL hata defteri `update.player errno=1644`; game `name must be changed`, `[PLAYER_LOAD]`,
  `ENTERGAME`.
- **PASS:** (a) pencere açılır; (b) "ad kullanımda", DB değişmez; (c) AFTER'da hata mesajı, liste ve DB eski ad, bayrak 1, Başla
  pencereyi yeniden açar; (d) "değişti", DB yeni ad ve bayrak 0; (e) oyunda yeni ad; (f) yeni ad kalıcı, pencere açılmaz;
  fixture dışı parmak izleri aynı.
- **Kanıtlamadığı:** çift istek (gerçek client göndermiyor), AMBIGUOUS, 1062 duplicate (UNIQUE index yok, A-28), önbellek savunması
  (normal akışta erişilemez) — yalnız birim testi; ad anahtarlı yan etkiler (messenger, log; A-46).
- **İlk koşu (PR #35, 2026-10-12/13, BEFORE `06b477feb`, AFTER exact `1a10c04c4`; tekrar ölçüt değil): PASS.** Fixture hesap 5
  (`pr2c`), `D16Char` (pid 32), trigger yalnız `D16Fail`. (a) ikisinde de açıldı. (b) ikisinde de "ad kullanımda". (c) BEFORE:
  UPDATE başarısız, client "ad değiştirildi", listede sahte `D16Fail`, DB `D16Char` + bayrak 1, Başla → game seçimi cevapsız
  reddetti, yükleme ekranında takıldı. AFTER: hata mesajı (dil dosyasında kırpık metin, A-45), liste `D16Char`, DB `D16Char` +
  bayrak 1, Başla pencereyi açtı, `CHANGE_NAME_SELECT: failed pid=32 … errno=1644 affected=0`. (d) AFTER "değişti", DB `D16Fail` +
  bayrak 0. (e) `ENTERGAME: D16Fail`. (f) kalıcı. SQL 1644 satırları (1 + 1) yalnız trigger'dan. Cleanup PASS, fixture dışı parmak
  izleri aynı, temizlik sonrası normal giriş PASS. Kanıt `/root/acceptance/d16/`.

### RB-23 Çıkıştan sonra başarısız kayıt: önbellek erken bırakılmaz (db 2b-1)
- **Amaç:** çıkıştan sonraki player/item yazımı başarısız olursa db önbelleği bırakmaz; relog yeni durumu görür; hata kalkınca güncel
  durum DB'ye yazılır ve önbellek ancak o zaman (player + item birlikte) bırakılır (`docs/worklog/2026-10-16-db-cache-save-ack-2b1.md`).
- **Ön koşul:** izole fixture hesabı (Claude hesap açamıyor; `pr2b`/`pr2c`), client'tan açılmış ve bir kez oyuna girilmiş karakter.
  Servis durdurulur (önbellek trigger'sız yazılır), consistent yedek, taban ve fixture dışı parmak izleri. Hata enjeksiyonu: yalnız
  fixture'ın **konum değişimini** reddeden `BEFORE UPDATE ON player` ve fixture item'ının **başka slota** `REPLACE`'ini reddeden
  `BEFORE INSERT ON item` trigger'ı (`SIGNAL 45000`, 1644; `DELIMITER` içeren dosyadan), fixture satırında doğrulanır; önce geçici
  MariaDB'de dry run. Yang, ticaret, yeni item, düşürme yok.
- **Adımlar:** (a) karakterle yürü, item'ı boş slota taşı, client'ı **tamamen** kapat (çıkış zaman aşımı hesap çıkışında başlar);
  (b) çıkış zaman aşımı (600 sn) geçene kadar bekle, girme; (c) relog (trigger aktif), konum ve slota bak, çık; (d) trigger'ları
  kaldır, tekrar denemelerin yazılmasını bekle; (e) ikinci zaman aşımından sonra relog; temizlik ve normal giriş.
- **Kanıt:** db SQL hata defteri (`replace.item`/`update.player` errno 1644, zamanları); db syserr `CACHE_HOLD …`; `sql_*.log`
  `cache_held`, `cache_write_failed`, `save_*_ok/_err`; db syslog `[PLAYER_LOAD] ID …` (önbellek yolu) ya da `Load from PlayerDB`
  + `ITEM_LOAD: count` (DB yolu); `ENTERGAME` konumu; DB'de fixture konumu ve item `pos`; kapanışta `SHUTDOWN: …`.
- **PASS (AFTER):** (b) önbellek tutulur (`CACHE_HOLD`), tekrar denemeler interval'de (item ~300 sn, player ~420 sn), sıkı döngü yok,
  DB tabanda; (c) önbellek yolu, yeni konum ve slot; (d) yazımlar interval'de APPLIED, DB güncel, sonrasında hata yok; (e) DB
  yolundan (player ve item birlikte bırakılmış) yeni durum; fixture dışı parmak izleri aynı. BEFORE'da (c) yerine relog DB'den eski
  durumu getirir (kayıp).
- **Kanıtlamadığı:** AMBIGUOUS/NOT_DELIVERED (yalnız PERMANENT enjekte ediliyor), item DESTROY/tombstone, yazım uçuştayken karakter
  silme ve depo/mall taşıması, onaylanmamış yazımla kapanış — yalnız birim/model testi (`tools/db-cache/test-cache-flush-state.cpp`);
  dupe/ticaret (Unverified); önbelleksiz yazmalar (S5, A-47) ve game→db bağlantısı (A-44).
- **İlk koşular (PR #36; tekrar ölçüt değil):** BEFORE 2026-10-13, kurulu `1a10c04c4` (`main` server-src), `RbChar23` (pid 33):
  item 01:07:09 ve player 01:12:03 yazımları reddedildi, ~01:15'te önbellek hata satırı olmadan silindi, relog `Load from PlayerDB`,
  karakter eski konumda, item eski slotta → **kayıp kanıtlandı.** AFTER 2026-10-16, exact `40638fafa5fb`, `RbAfter23` (pid 34):
  item 18:05→18:20 dört kez (~301 sn), player 18:10/18:17 (421 sn) reddedildi; 18:14:04 `CACHE_HOLD`; relog önbellekten yeni durum;
  trigger 18:26:26'da kaldırıldı, item 18:30:40 ve player 18:31:42 yazıldı; relog DB'den yeni durum; **PASS.** Telemetri düzeltmesi
  (exact `71423a5d6e6b`, `RbTele23` pid 35): seçim reconnect'i + relog boyunca `cache_write_failed=2`, `logged in again` satırı,
  trigger kalkınca 0; **PASS.** Her koşuda temizlik ve normal giriş PASS. Kanıt `/root/acceptance/rb23/`.

### RB-24 Reddedilen quest kaydı: relog son quest durumunu korur (db 2b-2)
- **Amaç:** çıkıştaki quest bayrağı yazımı reddedilirse relog oyuncuyu eski quest adımına döndürmez; hata kalkınca son değer DB'ye
  yazılır (`docs/worklog/2026-10-16-quest-save-ack-2b2.md`). Item, yang, exp ya da seviye kullanılmaz.
- **Ön koşul:** izole fixture hesabı (Claude hesap açamıyor; `pr2b`/`pr2c`); client'tan açılmış, bir kez girilmiş, mektuba
  tıklanmamış **seviye 1** karakter (`main_quest_lv1.__status` giriş mektubu adımında). Servis durdurulur, consistent yedek, taban ve
  fixture dışı parmak izleri. Enjeksiyon: yalnız fixture'ın `main_quest_lv1` / `__status` satırını **başka bir değere** çeviren
  `REPLACE`'i reddeden `BEFORE INSERT ON quest` trigger'ı (`SIGNAL 45000`, 1644; `DELIMITER` içeren dosyadan), önce geçici MariaDB'de
  dry run, sonra fixture satırında doğrulama.
- **Adımlar:** (a) gir, sol taraftaki görev mektubuna tıkla, metni **OK ile kapat** (durum `gototeacher`), client'ı tamamen kapat;
  (b) relog (trigger aktif), mektup var mı bak, OK'leme, çık; (c) trigger'ı kaldır, zamanlayıcı tekrar denemesini bekle; temizlik
  ve normal giriş.
- **Kanıt:** db SQL hata defteri `replace.quest` errno 1644 (zamanları); DB'de `main_quest_lv1.__status`; game syslog
  `QUEST_LOAD` satırındaki `main_quest_lv1.__status <değer>`; db `QUEST_LOAD: count N PID <pid>`; `sql_*.log` `save_quest_ok/_err`,
  `quest_pending`, `quest_write_failed`.
- **PASS (AFTER):** (a) reddedilir, DB taban değerde, `quest_pending=1 quest_write_failed=1`; (b) game'in yüklediği değer yeni durum
  (DB hâlâ taban), mektup görünmez; (c) tekrar denemeler son gönderimden ~421 sn arayla, trigger kalkınca APPLIED, DB yeni durumda,
  telemetri 0; fixture dışı parmak izleri aynı. BEFORE'da (b)'de mektup ve ilk metin geri gelir (kayıp).
- **Kanıtlamadığı:** AMBIGUOUS/NOT_DELIVERED (yalnız PERMANENT enjekte ediliyor), değer 0 (`DELETE`), bekleyen yazımla karakter
  silme, onaylanmamış yazımla kapanış — yalnız birim/model (`tools/db-cache/test-quest-write-set.cpp`); eski AMBIGUOUS yazımın daha
  yeni yazımdan sonra uygulanması (Unverified); A-44, D-8, event flag/`withdraw_time`, depo/mall item.
- **İlk koşular (PR #37; tekrar ölçüt değil):** BEFORE 2026-10-16, kurulu `71423a5d6e6b`, `RbQuest24` (pid 36): çıkış kaydı 21:39:16
  reddedildi, relog `QUEST_LOAD … -596781658`, mektup ve ilk metin geri geldi → **kayıp kanıtlandı.** AFTER 2026-10-16, exact
  `710f6d99c17a`, `RbQuestA24` (pid 37): 23:00:12 reddedildi; trigger aktifken relog `main_quest_lv1.__status -1147521841`
  (birleştirildi; DB `-596781658`), mektup yok; tekrar denemeler 23:09:10 (reddedildi) ve 23:16:11 (APPLIED), telemetri 0 → **PASS.**
  Her koşuda temizlik ve normal giriş PASS. Kanıt `/root/acceptance/rb24/`.

### RB-25 Başarısız karakter silme: durum korunur, sonraki silme engellenmez (A-17 d21)
- **Amaç:** `player_index` slot UPDATE'i (commit noktası) başarısız olursa client `DELETE_FAILED` görür ve karakterin item, quest
  ve player durumu hiç değişmez; gecikmeli item DELETE olmaz; hata kalkınca normal silme başarılı olur
  (`docs/worklog/2026-10-17-player-delete-commit-point.md`).
- **Ön koşul:** izole fixture hesabı (Claude hesap açamıyor; `pr2c`, silme kodu yalnız kullanıcı tarafından client'a girilir, A-25);
  client'tan açılmış, bir kez girilmiş, item'lı (başlangıç item'ı) **seviye 1** karakter. Servis durdurulur, consistent yedek, taban
  ve fixture dışı parmak izleri. Enjeksiyon: yalnız fixture hesabının satırında fixture pid'inin slottan çıkarılmasını reddeden
  `BEFORE UPDATE ON player_index` trigger'ı (`SIGNAL 45000`, 1644; `DELIMITER` içeren dosyadan), önce geçici MariaDB'de dry run
  (başka hesabın silme biçimi, fixture'ın imparatorluk ve diğer slotları serbest), sonra fixture satırında doğrulama; servis
  yeniden başlar (önbellekler trigger'dan sonra kurulur).
- **Adımlar:** (a) gir, belirgin şekilde yürü, item'a dokunma, 2–3 dk içinde seçim ekranına dön; (b) karakteri sil (kodu kullanıcı
  girer); (c) relog, envanter ve konuma bak, client'ı kapat; (d) en az item flush aralığı (300 sn) ve çıkış zaman aşımı (600 sn)
  boyunca izle; (e) trigger'ı kaldır, normal silme; temizlik (`pr2c` imparatorluğu tabana, 3) ve normal giriş.
- **Kanıt:** db syslog `PLAYER_DELETE TRY` / `SUCCESS` ve db `syserr` `PLAYER_DELETE: …`; SQL hata defteri `update.player_index`
  1644; `sql_*.log` `destroy_item_ok/_err` (önbellek tombstone'ları), `save_player_ok`; DB'de item/quest/player parmak izleri, slot,
  `player_deleted` satırları; `log.log` `LOGIN`/`LOGOUT` x/y (yalnız zaman ve konum); relog yolu (`[PLAYER_LOAD] ID` önbellek,
  `Load from PlayerDB` DB). Game syslog'u okunmaz (silme kodu, A-25).
- **PASS (AFTER):** (b) client `DELETE_FAILED`, tek 1644, `PLAYER_DELETE SUCCESS` yok, `destroy_item_ok=0` ve `_err=0`, item/quest/
  player parmak izleri ve slot aynı, `player_deleted` artığı yok; (c) relog önbellekten, yürünen son konum, item görünür; (d) önbellek
  normal flush ile son konumu yazar, gecikmeli item DELETE yok; (e) normal silme `SUCCESS`, slot 0, player/item satırları silinmiş,
  tek arşiv satırı, hata defteri boş; fixture dışı parmak izleri aynı. BEFORE'da (b) item silinir ve `player_deleted` artığı kalır,
  (c) eski konum, (e) 1062.
- **Kanıtlamadığı:** arşiv hatası ve slot geri koyma, `DELETED_KEPT`, AMBIGUOUS, commit sonrası DELETE hataları (pencere 2) — yalnız
  birim/model (`tools/player-delete/test-player-delete-flow.cpp`); commit sonrası çökme (D-8, karakter silme atomik değil); async
  silmeler (A-47); A-24, A-46.
- **İlk koşular (PR #38; tekrar ölçüt değil):** BEFORE 2026-10-17, kurulu `710f6d99c17a`, `RbDel25` (pid 38): 22:50:17 1644,
  `PLAYER_DELETE SUCCESS 38` commit'ten önce, `destroy_item_ok=1`, item 1→0, `player_deleted` satırı; relog `ITEM_LOAD: count 0`,
  ilk giriş noktası; trigger kalkınca normal silme 1062 → **kayıp kanıtlandı.** AFTER 2026-10-17/18, exact `3b1b961457b2`, `RbAft25`
  (pid 39): 23:48:10 1644, "not removed from its slot; nothing was deleted", `destroy_item` 0/0, parmak izleri aynı, artık yok; relog
  önbellekten yürünen konumda, item görüldü; 23:54:14 flush, 13 dk 22 sn gecikmeli DELETE yok; 00:04:32 normal silme `SUCCESS`, tek arşiv
  satırı → **PASS.** Her koşuda temizlik ve normal giriş PASS. Kanıt `/root/acceptance/rb25/`.

### RB-26 İmparatorluk seçimi yazılamazsa oturum ve DB ayrışmaz (A-17 d2)
- **Amaç:** `player_index.empire` UPDATE'i başarısız olursa game ve client yeni imparatorluğa geçmez, karakter oluşturulamaz, relog
  tutarlıdır; hata kalkınca seçim, oluşturma ve relog normal çalışır. Karakterli imparatorluk 0 hesap (b2) yeniden seçemez, oluşturamaz,
  karakter seçemez (`docs/worklog/2026-10-18-empire-select-commit.md`).
- **Ön koşul:** izole fixture hesabı (Claude hesap açamıyor; `pr2c`, slotları boş, imparatorluk tabanı 3). Servis durdurulur, consistent
  yedek, taban ve fixture dışı parmak izleri; `pr2c` imparatorluğu geçici olarak 0 (yeni hesap gibi). Enjeksiyon: yalnız hesap 5'in
  gerçek imparatorluk değişimini reddeden `BEFORE UPDATE ON player_index` trigger'ı (`SIGNAL 45000`, 1644; `DELIMITER` içeren
  dosyadan), önce geçici MariaDB'de dry run (aynı hesabın slot UPDATE'leri ve başka hesaplar serbest), sonra fixture satırında doğrulama.
- **Adımlar:** (a) gir, boş slot → oluştur → imparatorluk seçimi (Chunjo); (b) `RbEmp26`'yı oluşturmayı dene; (c) client'ı kapat, relog;
  (d) trigger'ı kaldır, Chunjo seç, oluştur, oyuna gir; (e) relog, karakter listesi, oyuna giriş. **b2:** karakter varken yalnız `pr2c`
  imparatorluğu 0; normal client'la gir, zorunlu pencereden seç, yeni karakter dene, mevcut karakteri seçip başlat. Temizlik
  (imparatorluk 3) ve normal giriş.
- **Kanıt:** db syslog `EmpireSelect: UPDATE …` ve db `syserr` `EMPIRE_SELECT: …`; SQL hata defteri `update.player_index` 1644; game
  `syserr` `EmpireSelect: … answer …`, `EmpireSelectFailed`, `PlayerCreate: … refused`, `player_select: … has no empire`; DB'de
  imparatorluk, slotlar, karakter satırı ve konumu, player AUTO_INCREMENT; `log.log` LOGIN x/y (yalnız zaman ve konum).
- **PASS (AFTER):** (a) tek 1644, DB 0, game `answer 0 not committed`, karakter konumuna dokunan db ifadesi yok; (b) oluşturma
  reddedilir, player/slot/item/quest/affect yok; (c) karaktersiz hesap yeni hesap davranışı (boş liste, oluşturmada seçim); (d)–(e) seçim
  commit, karakter seçilen imparatorluğun başlangıcında, relog'da karakter listesi, oyuna giriş, DB/game/client aynı; b2'de seçim reddi
  (db'ye UPDATE ulaşmaz), konum aynı, oluşturma reddi, karakter seçme reddi; fixture dışı parmak izleri aynı. BEFORE'da (a) game ve
  client başarı sayar, (b) karakter oluşur, (c) karakterli hesapta zorunlu seçim.
- **Kanıtlamadığı:** db slot filtresi (game önce reddediyor), AMBIGUOUS, UÇUŞTA, geç/eski cevaplar, değiştirilmiş client — yalnız
  birim/model (`tools/empire-select/test-empire-select.cpp`); `change_empire` atlaması BEFORE'da runtime'da denenmedi.
- **İlk koşular (PR #39; tekrar ölçüt değil):** BEFORE 2026-10-18, kurulu `3b1b961457b2`: 12:05:01 `empire=2` → 1644, DB 0, game
  `EmpireSelect` (başarı), `RbEmp26` (pid 40) Chunjo başlangıcında `52006, 166470`; relog'da zorunlu imparatorluk penceresi → **ayrışma
  kanıtlandı.** AFTER exact `298bba8fb10f`: 12:53:10 1644, `not committed`, oturum 0; 12:54:07 oluşturma reddi, AUTO_INCREMENT aynı; relog
  yeni hesap davranışı; trigger 12:57:20'de kaldırıldı, 12:58:06 commit, `RbEmp26` (pid 41) `52311, 166664`, relog karakter listesi
  (Chunjo), 13:00:13 oyuna giriş → **PASS.** b2: 13:02:00 ve 13:04:32 seçim reddi (db'de satır yok), konum aynı, 13:02:54 karakter seçme
  reddi, 13:04:45 oluşturma reddi → **PASS.** NOOP regresyonu (karaktersiz, imparatorluk 2, aynı seçim): db'ye istek gitmedi, 13:23:03
  `RbNoop26` oluştu (`52352, 166418`), oyuna giriş ve relog normal, yeni hata yok → **PASS.** Her koşuda temizlik ve normal giriş PASS.
  Kanıt `/root/acceptance/rb26/` (BEFORE, `after/`, `after-b2/`, `noop-regression/`).

### RB-27 Açılışta lonca okuması kesilirse db yanlış lonca durumuyla açılmaz (A-17 d23)
- **Amaç:** db'nin açılıştaki tam tablo lonca SELECT'i bir kez geçici hatayla kesilirse db ana döngüye girmeden bekler, okumayı
  tekrarlar, loncaları gerçek değerleriyle yükler; lonca demircisi geliri kasaya eklenir, üye ekleme var olan loncayı sıfırlamaz
  (`docs/worklog/2026-10-18-guild-startup-read-d23.md`).
- **Ön koşul:** iki fixture karakter (Claude hesap/karakter açamıyor; `pr2b` SbB1 lider, `pr2c` RbG27M üye olmayan müşteri; RbG27M
  kullanıcı tarafından client'ta açıldı, silinmez, A-25). Servis durdurulur, consistent yedek, taban ve fixture dışı parmak izleri,
  iki karakterin satır dump'ları. Fixture: lonca F (kasa G = 7.654.321, lider SbB1, grade satırları lonca 2 kalıbında), boşluğu
  doğrulanmış map 41 land 208 → F, object 2'nin yapısıyla yeni silah demircisi object'i (14013 / NPC 20044), M'ye 10.000 yang ve 3
  Sword+0, iki karakter land 208 içinde. Enjeksiyon: `player.guild` `LOCK TABLES … WRITE` + processlist'te **yalnız** db'nin tam
  tablo SELECT'ine (`SELECT id, name, ladder_point, win, draw, loss, gold, level FROM guild`) tek `KILL QUERY` (1317), kilit hemen
  bırakılır; önce geçici MariaDB'de dry run (decoy game/db sorguları öldürülmez).
- **Adımlar:** (a) probe kilidi alır, servis başlar; (b) iki client, demirci görünür, refine penceresi 3000 (lonca dalı; loncasız
  demirci 600); (c) M bir Sword+0 refine eder; (d) SbB1 M'yi davet eder, M kabul eder, SbB1 çıkarır, M relog (5 dk yatırma beklemesi);
  (e) ikinci refine; temizlik (fixture satırları, karakterler dump'tan) ve probe'suz normal açılış, admin girişi.
- **Kanıt:** db `syserr` `AsyncSQL: failed … family=select.guild … errno=1317 result=ambiguous policy=ambiguous_no_retry` ve
  `GUILD_BOOT:` satırları; db syslog `GuildWar: <ad> ladder …` (`ParseResult`), `GUILD_BOOT: N guild(s) loaded`, `Metin2DBCacheServer
  Start` sırası, `GUILD: <id> Deposit 300 Total <n>`, `GuildAddMember`/`GuildRemoveMember`; game `Refine Success 3000`, `GUILD:
  DEPOSIT`; `log.log` `GUILD_DEPOSIT`, `log.refinelog` `setType=GUILD`; DB `guild.gold`. Lonca kasası bu client düzeninde gösterilmez.
- **PASS (AFTER):** (a) tek kill, `GUILD_BOOT … waiting`, sonra `read after 2 attempts`, F dahil `ParseResult`, ana döngü bundan
  sonra; (c) `Total G+300`, DB G → G+300, `No guild` yok; (d) kasa değişmez; (e) `Total G+600`, DB → G+600; normal açılışta ilk
  denemede yükleme, `GUILD_BOOT` beklemesi yok, syserr boş; fixture dışı parmak izleri aynı. BEFORE'da (a) db boş haritayla ana
  döngüye girer, (c) `No guild by id`, kasa G kalır, (e) `Total 300`, DB G → 300.
- **Kanıtlamadığı:** game çekirdekleri çalışırken uzun DB beklemesi, client zaman aşımı/yeniden bağlanma (Unverified); BOUNDED/FATAL
  sınıfları (yalnız `tools/guild/test-startup-read.cpp` ve geçici MariaDB entegrasyonu; sunucunun 20 sn kapalı kalması da yalnız
  orada); runtime `Load(guild_id)` hatası, `QueryRanking` hatası.
- **İlk koşular (PR #40; tekrar ölçüt değil):** BEFORE 2026-10-18, kurulu `298bba8fb10f`, F=15: 17:23:50 kill (db bağlantısı 2244),
  `ParseResult` 0, game F'yi yükledi; 17:31:00 refine, `No guild by id 15`, DB 7.654.321; 17:32:47/17:33:06 üye ekle/çıkar; 17:34:38
  refine, `Total 300`, DB **7.654.321 → 300** → **kusur kanıtlandı.** AFTER exact `d74d5f055702`, F=16: 18:33:11 1317 ve `waiting`,
  18:33:12 `read after 2 attempts, 1 s`, 3 lonca, 18:33:13 ana döngü; 18:35:16 `Total 7654621`; 18:36:59/18:37:05 üye ekle/çıkar;
  18:38:27 `Total 7654921`, DB **7.654.321 → 7.654.621 → 7.654.921**, `No guild` 0 → **PASS.** Her koşuda temizlik (fark yalnız
  AUTO_INCREMENT), normal açılış ve admin girişi PASS. Kanıt `/root/acceptance/rb27/` (`dryrun/`, `before/`, `after/`, `d23-impl/`).

### RB-28 Açılışta bahis okuması kesilirse rezervasyon iadesiz kapanmaz (A-17 d28)
- **Amaç:** açılışta bir rezervasyonun bahis SELECT'i bir kez geçici hatayla kesilirse db bekleyip okumayı tekrarlar; zamanı geçmiş
  rezervasyon tam iadeyle kapanır, ileri tarihli olan bahis listesiyle tutulur; açılış sonrası bahis normal kabul edilir
  (`docs/worklog/2026-10-18-guild-war-bet-boot-d28.md`).
- **Ön koşul:** fixture bahisçi `pr2b` SbB1 (Claude hesap açamıyor), deposu açılmaz (iadeler teslim edilmez). Servis durdurulur,
  consistent yedek, taban ve fixture dışı parmak izleri, SbB1 satır dump'ları. Fixture: üyesiz test loncaları (`RbW28*`, master 0),
  `type=1` battle rezervasyonları 3 saat ileride, SbB1'e yang ve gözlemci NPC'nin (11005, map 41) yanı. Enjeksiyon: `guild_war_bet`
  `LOCK TABLES … WRITE` + yalnız hedef savaşın `SELECT login, guild, gold FROM guild_war_bet WHERE war_id=<id>` ifadesine tek
  `KILL QUERY` (1317); hedef dışı bahis SELECT'i önce gelirse hiçbir şey öldürülmeden kilit bırakılır; game bu tabloya dokunmaz.
  Önce geçici MariaDB'de dry run.
- **Adımlar:** (a) kullanıcı R1, R2 (ve AFTER'da R3) için 10.000 bahis; (b) servis durur, R1/R2 zamanı geçmişe (RB-17 T6 gibi); (c)
  probe kilidi alır, servis başlar, yalnız R1'in okuması öldürülür; (d) AFTER: R3'e tekrar bahis denemesi, R4'e yeni bahis; (e) probe'suz
  yeniden açılış; temizlik ve admin girişi.
- **Kanıt:** db `syserr` `AsyncSQL: failed … family=select.guild_war_bet … errno=1317` ve `WAR_BET_BOOT:` satırları; db syslog
  `BootReserveWar : step …`, `WAR_REWARD: Draw. war_id …` ve iade INSERT'i, `GuildWarReserve::Bet: success`; DB
  `guild_war_reservation` (`started`, `winner`), `guild_war_bet`, `item_award` (50026, `socket0`; async, log'dan birkaç sn sonra);
  NPC mesajları; game syslog'da yalnız `ReserveWarAdd` sayısı.
- **PASS (AFTER):** (c) `WAR_BET_BOOT … waiting` → `read after 2 attempts`, ana döngü sonra; R1 ve R2 `winner=0` ve **ikisine de iade**;
  ileri tarihli rezervasyonlar `OK`; (d) R3'te "already bought a betting slip", R4 bahsi kabul; (e) beklemesiz yükleme, çift iade yok;
  fixture dışı parmak izleri aynı. BEFORE'da (c) R1 iadesiz kapanır (`WAR_REWARD: Draw` yok), (e) R1 bir daha okunmaz.
- **Kanıtlamadığı:** runtime'da `ReserveWar` ile açılan yeni rezervasyon (gerçek savaş ilanı gerekir; kodda okuma yok, eskiden 0
  satır), bahis okumasının BOUNDED/FATAL sınıfları (birim testi), `End` ödemesi ve `Draw`'ın iki async yazımı arasındaki pencere (A-27/D-8),
  d24, game çekirdekleri çalışırken uzun bekleme.
- **İlk koşular (PR #41; tekrar ölçüt değil):** BEFORE 2026-10-18, kurulu `d74d5f055702`, R1=4/R2=5: 22:27/22:28 iki bahis (25.000 →
  5.000); 22:29:07 war 4 okuması öldürüldü, `WAR_REWARD: Draw. war_id 5` + `item_award` 4, war 4 için iade yok; probe'suz yeniden açılışta
  war 4 hiç okunmadı → **kayıp kanıtlandı.** AFTER exact `e9538824037a`, R1..R4=6..9: üç bahis (45.000 → 15.000); 23:15:43 war 6 okuması
  1317, 23:15:44 `read after 2 attempts, 1 s`, war 6 ve 7 `Draw` + `item_award` 5 ve 6; R3 "already bought", 23:25:35 R4 bahsi kabul;
  probe'suz yeniden açılış beklemesiz, çift iade yok → **PASS.** Her koşuda temizlik (fark yalnız AUTO_INCREMENT) ve admin girişi PASS.
  Kanıt `/root/acceptance/rb28/` (`dryrun/`, `before/`, `after/`).

### RB-29 Açılışta rezervasyon SELECT'i kesilirse rezervasyonlar eksik listeyle işlenmez (A-17 d24)
- **Amaç:** iki rezervasyon SELECT'inden (devam eden `started=1 AND winner=-1`, bekleyen `started=0`) biri bir kez geçici hatayla
  kesilirse db bekleyip tekrar okur; iki liste de okunmadan hiçbir rezervasyon kapatılmaz/tutulmaz; geciken iadeler aynı açılışta yazılır,
  bekleyen rezervasyonlar game'e gider (`docs/worklog/2026-10-19-guild-war-reservation-read-d24.md`).
- **Ön koşul:** RB-28 ile aynı fixture yöntemi (`pr2b` SbB1, `RbW29*` üyesiz loncalar, `type=1` rezervasyonlar 3 saat ileride, SbB1
  gözlemci NPC yanında; servis durur, consistent yedek, taban, SbB1 dump'ları). Enjeksiyonlar (önce geçici MariaDB'de dry run):
  1. SELECT → `guild_war_reservation` kilidi + yalnız 1. SELECT'e tek `KILL QUERY` (RB-28 probe'u). 2. SELECT → 1. SELECT çalıştıktan
  sonra yalnız 2.'ye tek `KILL QUERY`: BEFORE'da arada bekleyen bahis okuması (`guild_war_bet` ikinci kilit) zaman verir; AFTER'da iki
  SELECT art arda geldiği için kilit oturumu `UNLOCK` yerine yeniden `LOCK TABLES` ile bırakıp aynı ifadede tekrar ister (dry run 20/20).
  d28 regresyonu: RB-28 probe'u hedef savaşın bahis okumasında.
- **Adımlar:** (a) kullanıcı R1, R2, R3'e 10.000 bahis (BEFORE'da R4'e de); (b) R1 devam ediyor, R2 geçmişte, 2. SELECT kesilir; (c)
  AFTER: NPC listesi, E–F'ye tekrar deneme, G–H'ye yeni bahis; (d) R4 devam ediyor, 1. SELECT kesilir; (e) AFTER: R3 geçmişte, R3'ün
  bahis okuması kesilir; (f) probe'suz yeniden açılış; temizlik ve admin girişi (veri değiştirmeden).
- **Kanıt:** db `syserr` `AsyncSQL: failed … family=select.guild_war_reservation … errno=1317` ve `WAR_RESERVE_BOOT:` satırları (zaman
  damgası, ilk `WAR_REWARD: Draw` satırıyla karşılaştırılır); db syslog `BootReserveWar : step …`, `WAR_REWARD`; probe'un
  `processlist-at-kill.txt`'i (öldürülen ifade); DB `guild_war_reservation`, `guild_war_bet`, `item_award` (adet ve toplam her açılıştan
  sonra beklenenle); NPC listesi ve mesajları; game syslog'da `ReserveWarAdd` sayısı.
- **PASS (AFTER):** (b) `WAR_RESERVE_BOOT: pending reservations … waiting` → `read after 2 attempts`; ilk Draw toparlanan okumadan sonra;
  R1 ve R2 aynı açılışta Draw + iade kaydı; R3/R4 `OK`, `ReserveWarAdd` > 0; (c) iki savaş listede, "already bought", yeni bahis kabul;
  (d) `reservations in progress … read after 2 attempts`, R4 aynı açılışta iade kaydı, önceki rezervasyonlar yeniden işlenmez; (e)
  `WAR_BET_BOOT` toparlanması ve iade; (f) yeni Draw/iade yok; iade kaydı adedi = bahis adedi, toplamlar eşit, çift kayıt yok; fixture
  dışı parmak izleri aynı. BEFORE'da (b) R2 Draw edilmez, R3/R4 game'e gitmez, NPC "There is no guild war…"; (d) R4 Draw edilmez.
- **Kanıtlamadığı:** rezervasyon okumasının FATAL/BOUNDED/STOP sınıfları (birim testi D10–D13), oyuncunun iadeyi teslim alması (iade
  **kaydı** doğrulanır; teslim RB-17), mükerrer rezervasyon (A-49), `Draw`'ın iki async yazımı arasındaki pencere (A-27/D-8), game
  çekirdekleri çalışırken uzun bekleme.
- **İlk koşular (PR #43; tekrar ölçüt değil):** BEFORE 2026-10-19, kurulu `e9538824037a`, R1..R4=10..13: dört bahis (45.000 → 5.000); boot1
  conn 4091 Q1 1317, R1 Draw + `item_award` 7, R2/R3/R4 için satır yok, `ReserveWarAdd` 0, NPC "There is no guild war…"; boot2 R2 Draw
  + `item_award` 8, R3/R4 göründü; boot3 conn 4329 Q0 1317, R4 `1/-1` kaldı; boot4 R4 Draw + `item_award` 9 → **kusur kanıtlandı,
  kalıcı kayıp yok.** AFTER exact `25015f9b02ac`, R1..R4=14..17: üç bahis (45.000 → 15.000); boot1 conn 4975 Q1 1317, 12:51:03.925
  waiting, 04.927 read after 2 attempts, 04.928 ilk Draw, `item_award` 10/11, `ReserveWarAdd` 2; NPC E–F/G–H, "already bought", G–H
  bahsi (→ 5.000); boot2 conn 5112 Q0 1317 → R4 Draw + `item_award` 12; boot3 war 16 bahis okuması → R3 Draw + `item_award` 13; boot4
  temiz; bahis 40.000 = iade kaydı 40.000 → **PASS.** Her koşuda temizlik (fark yalnız AUTO_INCREMENT) ve admin girişi PASS. Kanıt
  `/root/acceptance/rb29/` (`dryrun/`, `dryrun-after/`, `before/`, `after/`, `SUMMARY.txt`).

### RB-30 db kesintisinde bahis ve game→db akış bütünlüğü (A-27 A1, A-50)
- **Amaç:** db kapalıyken yapılan lonca savaşı bahsinde oyuncunun yangını, bahis kaydını ve iade kaydını ayrı ayrı ölçmek (Durum
  A: oyuncu kesinti boyunca oyunda); db tek başına yeniden açıldığında her çekirdeğin akışının doğru çerçevelendiğini, kayıtların
  db'ye ulaştığını ve item ID aralıklarının tekrar dağıtılmadığını doğrulamak (`docs/worklog/2026-10-19-game-db-framing-rb30.md`).
- **Ön koşul:** yalnız fixture karakter çevrimiçi (game oturumu + lonca işareti sunucusu bağlantısı, aynı adres; tek açık oturum);
  servisi yeniden başlatan gözetmen yok; saatlik sıcak yedek (:17) dışında; consistent yedek, taban, SbB1 dump'ları; fixture:
  üyesiz `RbW30*` loncaları, 3 saat ileride `type=1` rezervasyon, SbB1'e yang ve gözlemci NPC'nin yanı.
- **Adımlar:** (1) yalnız db `SIGTERM` (SIGKILL yok), G0 (MySQL, flush sonrası) = client; (2) kullanıcı 10.000 bahis; (3) db tek
  başına açılır, yeniden bağlantı; (4) oyuncu oyundayken kaydın MySQL'e ulaşması (game kaydı ≤3 dk + db önbelleği ≤7 dk;
  yalnız 120 sn bekleme kanıt değildir); (5) temizlik, tam servis yeniden başlatma, admin yalnız giriş/çıkış.
- **Kanıt:** core syslog `GUILD_WAR_BET` + `trying DBPacket() while not connected`, `closing client socket`, `connected to
  server`, `DB_SETUP current user`; db syslog `SETUP: channel … listen …` (her çekirdek için), `PeekPacket: not enough buffer
  size` (sürekliyse desync), `ItemIDRange: Build`; `log/sql_*.log` `save_*_ok/err`; DB `player.gold`, `guild_war_bet`,
  `item_award`; fixture dışı parmak izleri.
- **PASS (AFTER, A-50 düzeltmesinden sonra):** her çekirdeğin `SETUP`'ı işlenir, sürekli `PeekPacket` yok, fixture dışı veri
  değişmez, oyuncu kayıtları kesinti sonrası db'ye ulaşır; bahis paketinin ve kesinti sırasındaki yazımların akıbeti A-52
  tasarımına göre ölçülür. **Durdurma kuralı:** desync görülür görülmez db durdurulur (sahte çerçeve dolmadan).
- **Kanıtlamadığı:** Durum B (kesinti sırasında çıkış), `SIGKILL`/çökme, eski bağlantıda işlenip işlenmediği belirsiz paketler,
  çekirdek yeniden başlatmada aralık çakışması (A-51).
- **İlk koşu (tekrar ölçüt değil):** BEFORE 2026-10-19, kurulu `25015f9b02ac`, R1=18 → **durduruldu, PASS değil.** Yang oyunda
  25.000 → 15.000, bahis paketi düştü, bahis/iade kaydı 0; db açılınca core3'ün `SETUP`'ı işlenmedi, 858 ve 36.882 baytlık sahte
  çerçeveler, `quest`'e 6 çöp satır (temizlendi; başka değişiklik yok); kayıtlar db'ye ulaşmadı → "DB'ye yazıldı mı"
  INCONCLUSIVE. Temizlik: baseline aynı (fark yalnız AUTO_INCREMENT), temiz başlangıçta 4/4 `SETUP`, desync 0, admin giriş/çıkış
  (Wind Shoes soket güncellemesi, beklenen). Kanıt `/root/acceptance/rb30/` (`SUMMARY.txt`, `before/5-containment/`,
  `script-changes.txt`).
- **AFTER Aşama 1 (A-50, yalnız framing; bahis/A1 yok):** 2026-10-19, exact `ad71c568b8a3` (PR #46 head, merge `ccbb5d624`) →
  **PASS.** Kesintide core3'te 129 çerçeve bütün olarak düştü (`PLAYER_COUNT`, `ITEM_SAVE`, `PLAYER_SAVE`; yetim başlık yok);
  yeniden bağlantıda 4 `SETUP` + auth, DB_FRAME / PeekPacket / bilinmeyen başlık 0, çöp quest 0, aralık ataması 0, PID değişimi
  yok; yeni db'nin oyuncu kaydı MySQL'e t=555 sn'de ulaştı. A-52: `ITEM_SAVE` kalıcı kayboldu (konum eski kaldı). `QUEST_SAVE`
  oluşmadı (runtime'da kanıtlanmadı). Temizlik baseline aynı; sonra admin giriş/çıkışı (Wind Shoes, Moon Elixir soketleri).
  Kanıt `/root/acceptance/rb30/after/`; ayrıntı `docs/worklog/2026-10-20-a50-after-vm-crash-recovery.md`.

### RB-31 item ID blokları: db/çekirdek yeniden başlatma (A-51)
- **Amaç:** item ID bloklarının db ya da tek çekirdek yeniden başladığında tekrar dağıtılmadığını, yeni item'ın `ITEM_CREATE` ile
  kaydedildiğini ve yeniden açılan çekirdeğin henüz MySQL'e yazılmamış ID'lerin üstünden devam ettiğini doğrulamak.
- **Ön koşul:** migration uygulanmış, game+db exact çift birlikte kurulmuş, istemci yok; tutarlı yedek; installer rollback provası.
- **Adımlar:** (1) normal açılış (boş defter); (2) GM bir item oluşturur ve çıkar; (3) item flush edilmeden o çekirdek tek başına
  yeniden açılır; (4) db tek başına yeniden açılır; (5) ardından başka bir çekirdek tek başına yeniden açılır; (6) kontrollü durdurma,
  test item'ı silinir, kurulum yedeğine karşı satır düzeyinde karşılaştırma, tam açılış.
- **Kanıt:** db syslog `ITEM_ID_LEDGER:` (BOOT/SETUP/yazım), `ItemIDRange`; çekirdek `ItemIDRange: … <başlangıç>`; `player.item_id_range`;
  `log.log` `GM` satırı (item ID); syserr; `ITEM_ID_CREATE_REFUSED` yok.
- **PASS:** her çekirdek iki ayrık blok; (3)'te aynı bloklar ve başlangıç = oluşturulan ID + 1; (4)'te defter okunur, çekirdekler
  yalnız SETUP ile döner, deftere yazım yok, oyun süreçleri aynı; (5)'te yalnız kendi blokları; satır farkı yalnız oturumun sahibi.
- **Kanıtlamadığı:** yedek aralık isteği, iki makinede aynı PUBLIC_IP, `ITEM_ID_REFUSED`, yük.
- **İlk koşu:** 2026-11-30, exact `92a02cdba` → **PASS** (ID 50000251; core3 yeniden açılınca başlangıç 50000252; db restart'ta yazım
  yok). Kanıt `/root/acceptance/a51/`; ayrıntı `docs/worklog/2026-11-30-a51-item-id-ledger.md`.

### RB-32 Eşya kimliği reddinden sonraki kayıtlar (A-60)
- Repo kökünden `python3 -B tools/db/item-refusal-test.py > /tmp/a60.cpp` ve
  `c++ -std=c++20 -I server-src/src /tmp/a60.cpp -o /tmp/a60 && /tmp/a60` çalıştır. Assertion kontrollerini açık tut.
  [Kabul kanıtı ve kapsam](../worklog/2026-12-14-a60-item-ret.md).
- Oluşturma için game eşya VID'sini başlıkta göndermeli, db reddederse aynı değeri döndürmeli. Başka nesne,
  başka kimlik, geçersiz uzunluk ve nesnesiz başlangıç eşyası diğer kayıtları durdurmamalı.
  Reddedilen nesne için kuyruk boşalmalı, zamanlayıcı ve kapanış SAVE veya DESTROY göndermemeli.
  İlk CREATE kuyruğa girmeden DESTROY gönderilmemeli. Normal takas, depo, çıkış ve yere bırakma korunmalı.
- İki çekirdeğin aynı kimlik için reddi birbirini silmemeli. Üçüncü çekirdeğin ve farklı kimliğin kayıtları
  etkilenmemeli. [A-67](../worklog/2026-12-16-a67-esya-yeniden-yukleme.md) için envanter, depo ve mağaza deposunda
  asıl eşyanın aynı çekirdeğe db tarafından yeniden yüklenmesini sına. Sadece yeni nesnenin SAVE ve DESTROY
  istekleri geçmeli. Bağlantı yenilemesi, yeni ödül satırı ve yanlış sahip izin vermemeli.
  Yeni yükleme, çekirdek değişimi ve silme ardından önceki izin geçmemeli. Eksik veri reddedilmeli.
  `tools/player-load/test-player-load-guard.cpp` ile A-17 kontrollerini tekrarla.
  `tools/db/check-gd-frames.py`, `test-gd-frame.cpp` ve `test-item-id-ledger.cpp` kontrollerini birlikte çalıştır.
- VM kabulünde yalnız izole test verisi kullan. Normal depo kapanışı, yere bırakma, ticaret, çıkış ve tekrar girişte
  sahiplik, sayı ve süre korunmalı. Ret görülen kontrollü senaryoda mevcut kayıt ve sahibi değişmemeli.
  Gerçek ret yanıtı gözlenmediyse ret senaryosunu geçti sayma. A-52 açıkken db tek başına yeniden başlatılmaz.
- Yalıtılmış test teslim edilmeyen yanıtı, tam game derlemesini, SQL kalıcılığını ve yükü kanıtlamaz.
- [16 Aralık oyun testi](../worklog/2026-12-16-a67-esya-yeniden-yukleme.md#oyun-testi-16-aralık) kısmen geçti.
  Normal envanter ve depo işlemlerinden sonra servis yeniden başladı. İki girişte SQL ve game 91 satır
  yükledi. Gerçek ret ve yetkili yeniden yükleme otomatik testlerle sınırlı kaldı.

### RB-33

**x64 ve sayısal veri bütünlüğü (A-64) · Planlandı, henüz çalıştırılmadı.** İlk kabulde
[A-64 listesinin](mmorpg-modernizasyon-rehberi.md#a-64) tümünü, sonraki değişikliklerde ilgili satırları tekrarla.

1. Aynı kaynak sürümünü ve test verisini sabitle. Windows ve FreeBSD hedeflerinde derlenen ve çalıştırılan dosyaların
   kimliğini eşleştir. Yerel, VM ve gerçek client sonuçlarını ayrı yaz.
2. Yerel testte gerçek dönüşüm ve hesap fonksiyonlarını kullan. Alanın en küçük ve en büyük geçerli değerini, bir içini
   ve bir dışını dene. Geçersiz değeri daraltmadan önce daha geniş türde oluştur. İşaret değişimi için uygun alanlarda
   −1, 0, 2³¹−1, 2³¹, 2³²−1 ve 2³² sınırlarını seç. Adres yollarında üst 32 biti dolu geçerli bir işaretçinin
   dönüşte aynı kaldığını doğrula. Bu örnek üretilemediyse kapsamı eksik belirt.
3. İzole ortamda aynı girdiyi paket, kayıt, yeniden okuma ve tekrar giriş boyunca karşılaştır. NPC mağazasında
   birim fiyat ve adet ayrı ayrı sığarken çarpımın sınırı aştığı durumu sına (`server-src/src/game/shop.cpp:178`).
   Geçerli işlem bir kez uygulanmalı. Ticaret reddinde iki oyuncunun bakiyesi ve eşyası korunmalı.
   Oyuncuya yanlış başarı bildirimi gitmemeli.
4. Etkilenen akışları önce ve sonra aynı koşullarda çalıştır. Giriş ve yeniden girişte RB-01/06, ticaret ve depoda
   RB-04/05, quest kaydında RB-24, item ID tahsisinde RB-31 kullan. Ödül aralığında başlangıç, son geçerli kimlik ve
   tükenme durumunu yerel test verisiyle oluştur. Gerçek kimlik sayacını ilerletme.

**Kabul kanıtı** her denemede beklenen ve gözlenen değer, sonuç, yan etki ve sürüm kaydıdır. Sessiz kırpılma,
işaret değişimi, kısmi yazım, yanlış log değeri veya açıklanamayan fark varken kabul verilmez. Yalnız x64 derleme
ya da yerel birim testi gerçek client ve kalıcı kayıt davranışını kanıtlamaz.

### RB-34 Servis ve tutarlı yedek ön koşulu (A-58, A-61)

- **Yerel.** `python -B -W error tools/acceptance/test_service.py`. Beklenen her sürecin tek başına kaybı,
  kısmi açılış, hatalı gözlem, PID değişimi, kapanış sırası, zaman aşımı, kilit ve komut dönüşlerini denetle.
- **FreeBSD.** [Kurulum ve test](../build-and-run.md#başlat--durdur--durum) ile önce kurulu sürümü doğrula.
  Yabancı veya ölü PID açılışı engellememeli. Yabancı süreç sinyal almamalı. Eksik veya belirsiz durumda
  hem `status` hem `stopped` reddedilmeli. Süre aşımında db korunmalı ve restart başlatmaya geçmemeli.
  Gerçek sunucunun PID dosyasını değiştirmeden bu hataları kısa ömürlü test süreçlerinde oluştur.
- **İşletim.** Oyun çalışırken ikinci başlatma ve tutarlı yedek engellenmeli. Yalnız doğrulanmış tam duruşta
  yedek ön kontrolü geçmeli. Kilit iki yönde dışlamalı ve işlem bitince bırakılmalı. Sıcak yedek bu
  kilidi almamalı. Döküm almadan yalnız değişen ön koşulu sınamak, arşivden geri yüklemeyi kanıtlamaz.
- **Gerçek oturum.** Açılış ve kapanış değiştiğinde önce ve sonra aynı karakterle giriş ve kayıt kontrolü yap.
  Duruşta yazım onayını, eski PID dosyasıyla VM açılışını, beklenen süreçleri ve tekrar girişi doğrula.
  [İlk kabul ve sınırlar](../worklog/2026-12-15-a58-a61-servis-kabulu.md).

## İlk koşu özeti (PR #22, 2026-10-07; tekrar ölçüt değil)
RB-01…RB-14 PASS. Bulunan ve 2a'dan bağımsız olanlar roadmap A-19…A-22'de.
