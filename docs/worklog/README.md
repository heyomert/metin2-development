# Worklog

Açık olmayan bir şeyin öğrenildiği düzeltme ve özelliklerin indeksi. Kayıt başına bir satır.
Ayrıntı dosyasını sadece mevcut işle ilgiliyse aç.

Kurallar: bkz. `AGENTS.md` → Worklog. Yeni kayıt: `_TEMPLATE.md`'yi `YYYY-MM-DD-kisa-konu.md`
olarak kopyala (aynı gün isim çakışırsa `-2`).

| Tarih | Kayıt | Tür | Alan | Durum | PR |
|---|---|---|---|---|---|
| 2026-10-04 | [Login kutularına yazı yazılamıyor (eski hazır exe)](2026-10-04-login-input-secret-mode.md) | düzeltme | client | Taşındı → AGENTS.md | #1 |
| 2026-10-04 | ["Oyunu başlat" sonrası login'e geri atma](2026-10-04-channel-cores-map41.md) | ortam | runtime | Aktif | — |
| 2026-10-04 | [VM açılışında sunucu kalkmıyor (SIGHUP)](2026-10-04-vm-autostart-sighup.md) | ortam | runtime | Taşındı → build-and-run.md | — |
| 2026-10-04 | [db proto kopyalama hataları (sql_mode + izin)](2026-10-04-mariadb-sql-mode.md) | ortam | db | Taşındı → build-and-run.md | — |
| 2026-10-04 | [loginlog2.is_gm 'Y'/'N' vs int](2026-10-04-loginlog2-is-gm.md) | düzeltme / karar | db | Aktif | #2 |
| 2026-10-04 | [loginlog2.playtime TIME vs int](2026-10-04-loginlog2-playtime.md) | düzeltme / karar | db | Aktif | #3 |
| 2026-10-05 | [P2P portları kimlik doğrulamasız: pf ile dışarıya kapatma](2026-10-05-p2p-firewall.md) | düzeltme / karar | runtime | Aktif | #5 |
| 2026-10-05 | [Yönetim kanalı şifresi ve conf izinleri (K-3, config)](2026-10-05-admin-channel-config.md) | düzeltme / ortam | runtime | Aktif | #6 |
| 2026-10-05 | [Server derleme doğrulandı; MariaDB kütüphanesi farklı ayarla derlenmiş](2026-10-05-server-build-verify.md) | ortam | build | Taşındı → build-and-run.md | — |
| 2026-10-05 | [Yönetim kanalı: port güvenliği geri getirildi, şifre log'larda maskelendi (K-3, kod)](2026-10-05-admin-channel-code.md) | düzeltme / karar | server | Aktif | #7 |
| 2026-10-05 | [Hesap şifreleri (K-2): durum doğrulandı, A ve B uygulandı](2026-10-05-k2-password-review.md) | karar / düzeltme | server / db | Aktif | — |
| 2026-10-05 | [Yazı çizimi: FreeType LCD yerine orijinal GDI + 1-bit eşik (Anka2 görünümü)](2026-10-05-font-gdi-render.md) | düzeltme / karar | client-src | Aktif | #9 |
| 2026-10-05 | [config.exe kaynaktan yeniden yazıldı; tam ekranda frekans seçimi MSAA'yı kapatıyordu](2026-10-05-config-tool.md) | düzeltme / karar | client-src / client | Aktif | #10 |
| 2026-10-05 | [Zemin dokuları bulanıktı: DX9 geçişinde anizotropi ayarı kaybolmuş](2026-10-05-anisotropic-filtering.md) | düzeltme | client-src | Aktif | #11 |
| 2026-10-05 | [Sunucu sağlık kaydı (metrics); VM askıya alınınca Aria kaydı bozuldu](2026-10-05-server-metrics.md) | özellik / karar / ortam | server-src / runtime | Aktif | #12 |
| 2026-10-05 | [DB yedeği: mantıksal döküm, şifreli, dışarıdan çekme, geri yükleme testi; `mariadb-backup` Aria'da geri yüklenemedi](2026-10-05-db-backup.md) | özellik / karar / ortam | runtime / db | Aktif | #13 |
| 2026-10-06 | [AsyncSQL davranış baseline'ı: hata enjeksiyonu testleri (DB adım 1a)](2026-10-06-asyncsql-baseline.md) | karar / ortam | server-src / tools | Aktif | #14 |
| 2026-10-06 | [MariaDB + OS toplayıcısı `m2dev-dbstat` (DB adım 1b); süreç CPU'su ms'ye kesilince kayboluyordu](2026-10-06-dbstat-collector.md) | özellik / karar / ortam | runtime / tools | Aktif | #15 |
| 2026-10-06 | [AsyncSQL kuyruk/bekleme/hata sayaçları (DB adım 1c); cache flush SAVE'leri peer'siz erken dönüşe düşüyor; `uiSQLErrno` tekrar sonrası temizlenmiyor](2026-10-06-sql-counters.md) | özellik / karar / ortam | server-src / runtime / tools | Aktif | #17 |
| 2026-10-06 | [Derleme kimliği ve game+db kurulumu (T-2); yanlış pathspec, yok sayılan-derlenen kaynak, FreeBSD make saniye çözünürlüğü](2026-10-06-build-identity.md) | özellik / karar / ortam | server-src / build / runtime / tools | Aktif | #20 |
| 2026-10-07 | [`syserr.log` yeniden başlatmada korunuyor (T-1); libc++ `symlink_status` tuzağı, çökmede satır kaybı](2026-10-07-syserr-archive.md) | özellik / karar | server-src / runtime / tools | Aktif | #21 |
| 2026-10-07 | [AsyncSQL düzeltmesi (DB adım 2a): sonuç/politika ayrımı, kör tekrar kaldırıldı, üst veri logları; `mysql_real_query` `-1` okuma evresinde de dönüyor, çoklu ifade hatası görünmüyor](2026-10-07-asyncsql-2a.md) | düzeltme / karar / ortam | server-src / runtime / tools | Aktif | #22 |
| 2026-10-07 | [PR #22 test VM kabul testi ve regresyon tabanı; "şimdi" sinyali ve önbellek/kalıcılık tuzakları](2026-10-07-pr22-acceptance.md) | karar / ortam | server-src / runtime / tools | Aktif | #22 |
| 2026-10-07 | [Depo ödeme kapısı sunucuda yok (A-23); mall depo kapısını açıyordu; karakter silme ve aktivasyon probe'ları](2026-10-07-safebox-a23.md) | düzeltme / karar | server-src / server / db | Aktif | — |
| 2026-10-08 | [Depo hesap aktivasyonu (A-19): idempotent satır, blokajlı ücret, UNKNOWN/INACTIVE/ACTIVE; `money_log` quest ücretini yazmıyor; test VM kabulü PASS, UNKNOWN için tablo kilidi](2026-10-08-safebox-a19.md) | özellik / düzeltme / karar | server-src / server / tools | Aktif | — |
| 2026-10-10 | [İsim değiştirme DB hatasında item'ı siliyordu (A-17 g19, g18 kontrolü): senkron UPDATE düşerken asenkron yan etkiler DB dönünce uygulanıyordu; "Karakter değiştir" listesi ve oyundaki ad kanıt değil; test VM önce/sonra PASS](2026-10-10-change-name-a17.md) | düzeltme / karar | server-src / server / tools | Aktif | #27 |
| 2026-10-11 | [Lonca kurma INSERT'i başarısız olunca hayalet lonca 0 ve `UNIQUE pid` ile kalıcı üyelik kilidi; sonraki kurulumda ücret alınıp lider eklenmiyordu (A-17 g11); yedek işaret dosyalarını içermiyor](2026-10-11-guild-create-a17.md) | düzeltme / karar | server-src / db / tools | Aktif | #28 |
| 2026-10-11 | [Lonca savaşı bahsi: d29 "telafi yok" yanlıştı (iade `item_award` ile var); İngilizce bahis quest'i `_80_say` biçim hatasıyla her denemede çöküyordu; yalnız `translate.lua` yükleniyor, geri düşme yok](2026-10-11-guild-war-bet-quest.md) | düzeltme / karar | server / db | Aktif | #29 |
| 2026-10-11 | [Değiştirilmiş client NPC'siz ve seviye şartsız lonca kurabiliyordu (A-29); tek kullanımlık niyet: NPC VID+vnum, mesafe, seviye, `steady_clock` TTL; harita bağlama ve pulse TTL'i reddedildi; ret logsuz ve yan etkisiz, g11 regresyonu PASS; tek bağlantı seli 10000 pakette ≈100 ms main thread (ölçülen, kaynak hipotez; A-41)](2026-10-11-guild-create-intent-a29.md) | düzeltme / karar | server-src / tools | Aktif | #30 |
| 2026-10-11 | [Karakter yükleme sonuçları karaktere/hesaba bağlı değildi: boş quest sonucu pid kontrolünü atlıyordu, item sonucu hiç kontrol edilmiyordu, db pid'in hesaba ait olduğuna bakmıyordu (A-17); `LoginData` oluşturma/silmede güncellenmiyordu; yeni iç paket düzeni → game+db aynı build](2026-10-11-player-load-guards.md) | düzeltme / karar | server-src | Aktif | — |
| 2026-10-12 | [Bağlantı başına tek karakter yüklemesi (A-17 PR-B-lite): yükleme sürerken ek `CHARACTER_SELECT` db'ye yeni yükleme gönderiyordu; `PLAYER_LOAD_FAILED` yok sayılıp client askıda kalıyordu → FAILED'da `PHASE_CLOSE` (db `IsPlay`'i FAILED'dan önce set etmiyor)](2026-10-12-player-load-pending.md) | düzeltme / karar | server-src | Aktif | — |
| 2026-10-12 | [Lonca liderliği devri (A-17 d27 SHRINK): yüzük iki kez siliniyordu; bayat ikinci devir lideri yeniden değiştiriyordu → compare-and-set; derece UPDATE'lerinde 0 satır hata değil (`client_flag=0`); ACK'te `Load()` lonca verisini sıfırlıyordu → tek SELECT ile doğrulanmış yenileme; AMBIGUOUS sonrası düz SELECT eski commit'i okuyabilir (R5); d27 final değil, açıklar A-43](2026-10-12-guild-master-change.md) | düzeltme / karar | server-src / server | Aktif | — |
| 2026-10-12 | [İmparatorluk değiştirmede lonca kontrolü (A-17 g6): başarısız `guild_member` SELECT'i "lonca yok" sayılıyordu, hesap başka karakteri loncadayken imparatorluk değiştirebiliyordu → fail-closed 0; RB-21 enjeksiyonu `LOCK TABLES` + hedef `KILL QUERY` (yetki kaldırma uygulanamadı); `next_use_time` DB'de görülmedi](2026-10-12-change-empire-g6.md) | düzeltme / karar | server-src | Aktif | — |
| 2026-10-13 | [Karakter seçiminde isim değiştirme (A-17 d16): UPDATE sonucu okunmadan başarı gönderiliyordu; başarısız UPDATE'te client sahte yeni ad gösterip seçimde yükleme ekranında takılıyordu → `AND change_name=1` + yalnız APPLIED+1; önbelleği canlı karakterde `change_name=1` yok sayılıyor](2026-10-13-select-rename-d16.md) | düzeltme / karar | server-src | Aktif | — |
| 2026-10-16 | [db player/item önbelleği (2b-1): başarısız yazımdan sonra önbellek yine bırakılıyor, relog eski durumu yüklüyordu (RB-23 BEFORE) → yazım sonucu token ile izleniyor, player+item seti yalnız onaylanınca birlikte bırakılıyor; AMBIGUOUS sonradan uygulanabiliyor (probe); seçim ekranı reconnect'i çıkış kaydını yeniden kuruyor](2026-10-16-db-cache-save-ack-2b1.md) | düzeltme / karar | server-src | Aktif | — |
| 2026-10-16 | [Quest bayrakları (2b-2, A-47'nin quest kısmı): reddedilen `QUEST_SAVE` relog'da oyuncuyu eski quest adımına döndürüyordu (RB-24 BEFORE) → onaylanmamış yazım anahtar başına tutulup yüklemede DB satırlarının üstüne konuyor, mevcut aralıkla tekrar yazılıyor; test VM derleme sırasında beklenmedik sıfırlandı, çökme dökümü açıldı](2026-10-16-quest-save-ack-2b2.md) | düzeltme / karar | server-src | Aktif | — |
| 2026-10-17 | [Karakter silme (A-17 d21): slot UPDATE'i başarısızken client `DELETE_FAILED` görüyor ama commit'ten önce yapılan işler yüzünden item'lar silinmiş, kirli ilerleme atılmış ve arşiv satırı sonraki silmeyi 1062 ile engelliyordu (RB-25 BEFORE; audit yalnız commit sonrasını tarif ediyordu) → slot UPDATE'i hesaba bağlı commit noktası, arşiv kanıtlanmazsa slot geri konur; d28'in açılış SELECT'i olduğu düzeltildi](2026-10-17-player-delete-commit-point.md) | düzeltme / karar | server-src | Aktif | — |

<!-- Eski yıllar: README-<yıl>.md -->
