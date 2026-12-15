# Admin Panel / Server Health / Database & Persistence Observability

Durum: **gereksinim / backlog** (kod yok). Faz 3'ün parçası (`docs/roadmap.md` 3.1, 3.2, 3.6); mimari ve kalıcı ilkeler
`docs/architecture.md` → "Admin Panel mimari kararı", "Kontrol katmanı ilkeleri". Bugünkü telemetri ve okuma sırası:
`docs/monitoring.md`.

**Amaç:** oyuncular aktifken oluşan bir sorunun kaynağını (MariaDB, db önbellek süreci, game çekirdeği, disk) panelden
hızlıca ayırt edebilmek. İlk sürüm **yalnız gözlem ve teşhis**: panel hiçbir şeyi değiştirmez.

## Kapsam dışı (ilk sürümde planlanmaz)

Serbest SQL, shell, DB satırını elle değiştirme, kuyruğu zorla temizleme, rastgele süreç kill/restart. Kontrollü yönetim
aksiyonları sonra, tanımlı işlem kataloğu olarak ayrıca tasarlanır (`docs/roadmap.md` 3.3; `architecture.md` ilke 3–4).

## Gösterilecek sinyaller

Kaynak sütunu: bugün okunabilen makinece okunur kaynak; **yok** = yeni ölçüm gerekir (Faz 3 tasarımında).

| Sinyal | Bugünkü kaynak | Not |
|---|---|---|
| MariaDB bağlantı durumu | dbstat `kind=db up=`; `sql_*.log` `reconnect_seen`, `e2006/e2013`, `stuck_conns` | `docs/monitoring.md` → "MariaDB / OS (dbstat)", "SQL" |
| db önbellek süreci durumu | dbstat `kind=proc` (pid değişimi, `first=1`); db `sql_*.log` `kind=sum` akışı | A-61 ile `service m2dev status` tam kümeyi denetler. Tek başına SQL sağlığını göstermez. |
| game çekirdeği durumları | game sağlık satırı (`late_pulses`, `iter_gap_max_us`, `work_max_us`, `uptime_s`, oyuncu sayısı); dbstat `kind=proc` | |
| Son DB/SQL hata zamanı ve sınıfı | `log/sql_failures_*.log` (bağlantı, aile, sonuç, politika; değer yok); `syserr` AsyncSQL satırları | defter `0600`; salt-okuma grubu Faz 3.1 |
| `eResult` / `ePolicy` sayaçları | `sql_*.log` `res_*`, `pol_*` (Δ ve `_total`) | transient, ambiguous, permanent/query/config ayrı |
| Retry / recovery | `retry`, `stuck_ms`; syserr "recovered" | |
| db açılışında zorunlu tablo okuması (d23, d28, d24) | db `syserr` `GUILD_BOOT:`, `WAR_BET_BOOT:` (rezervasyon bahisleri) ve `WAR_RESERVE_BOOT:` (rezervasyon listeleri) satırları: bekliyor (`not read … waiting`), deneme sayısı ve süre (`still waiting … N attempts, S s`), okundu (`read after N attempts, S s`), fatal (`cannot be read`), vazgeçti (`still not read after 3 client/protocol failures`), durdu (`stop requested`); normal açılışta syslog `GUILD_BOOT: N guild(s) loaded` | gelecekteki yönetim servisinin okuyacağı teşhis sinyali; bugün yalnız log satırı (makinece okunur alan **yok**). Bekleyen db = oyuncu giremez |
| Bekleyen yazma / kuyruk büyüklüğü | `q`, `cq`, `rq`, `q_bytes` | |
| En eski bekleyen yazmanın yaşı | `oldest_ms` / `oldest_ms_max` | |
| Sorgu gecikmesi / yavaş sorgu | `exec_max_us`, `direct_max_ms`; syserr `[SLOW-DB]` (db, `db/DBManager.cpp:125`) ve `[SLOW-GAME]` (game, `game/db.cpp:75`) | |
| Takılan sorgu / kilit bekleme / deadlock | `stuck_conns`, `e1205`, `e1213`; dbstat `row_lock_waits`, `deadlocks`, `table_locks_waited`, `threads_running` | |
| DB bağlantı sayısı / limit | dbstat `threads_connected`, `conn_errors_max`, `aborted_connects`; `sql_*.log` `pol_resource_limit` | `max_connections`'a oran: **yok** |
| Disk kullanımı ve kritik doluluk uyarısı | doluluk oranı **yok** (T-3 açık; `docs/production-checklist.md`); dbstat `kind=os` yalnız datadir diskinin I/O'su (`ms_w`, `qlen`, `busy_pct`) | datadir, log, yedek dizinleri |
| Süreç yeniden başlatma / çökme sayısı | dbstat `kind=proc` pid değişimleri; core dump (1.7 açık) | |
| Son başarılı DB recovery zamanı | syserr "recovered" satırı zamanı | ayrı alan **yok** |
| Servislerin son health-check durumu | game sağlık satırı zamanı, dbstat zamanı, yedek `status-*` dosyaları | yaş = şimdi − son satır |
| db önbelleğinde tutulan kayıtlar | `cache_write_failed`, `cache_held`; syserr `CACHE_HOLD` | db yeniden başlarsa kaybolur (aşağıda) |

## Kalıcılık (persistence) durumları

Panel ileride bir yazmanın hangi aşamada olduğunu ayırabilmeli. Bugün aşamaların bir kısmı yalnız **toplam sayaç** olarak
görünür; işlem bazında izleme (hangi oyuncunun hangi işlemi) **yok** (işlem korelasyonu: `docs/roadmap.md` A-43 Plan).

| # | Aşama | Bugün görünür mü |
|---|---|---|
| 1 | İşlem game belleğinde gerçekleşti | Hayır (sadece oyun log'ları: `log.log`) |
| 2 | DB'ye gönderildi (kuyruğa girdi) | Toplam: `pushed`; game→db paket kaybı görünmez (S6, A-44) |
| 3 | DB tarafından kesin uygulandı | Toplam: `ok`; db SAVE: `save_*_ok` |
| 4 | Retry bekliyor | `retry`/`stuck_ms` (transient); `cache_held` (2b-1), quest tekrarları (2b-2) |
| 5 | Ambiguous (uygulanmış olabilir) | `res_ambiguous`, `pol_ambiguous`; defterde aile |
| 6 | Kalıcı hata | `res_permanent`, `pol_query_permanent`, `pol_config_fatal`; defterde aile |

## Operasyon senaryoları

Etiketler: **Kanıtlı** (runtime RB / test), **Kod** (yalnız kod okuması), **Unverified**.

### S1 — MariaDB 5 saniye ulaşılamıyor
- **Oyuncu:** savaş, hareket, ticaret sürer (RB-08, RB-12 Kanıtlı); çekirdek değişimi DB dönene kadar bekler (RB-11,
  ~26 sn'de tamamlandı); karakter oluşturma "oluşturulamaz" der (RB-03). Kesinti anında bir çekirdekte ~1 sn takılma
  olabilir (A-18).
- **Panel:** `stuck_conns` > 0, `retry` artışı, `oldest_ms_max` büyür, `e2006/e2013`, syserr'de bağlantı başına bir durum
  satırı; dönünce `ok` artışı ve `q`/`q_bytes` eski düzeyine iner.
- **Veri riski:** transient yazmalar sırayla tekrar edilir, kayıp yok (RB-07 Kanıtlı). Kesinti tam bir yazmanın cevabı
  sırasında olursa o yazma `ambiguous` olabilir.
- **Operatör:** bekle; süreçleri yeniden başlatma (kuyruktaki yazmalar süreç belleğindedir). Kuyruk boşalınca
  `res_*`/defter artışı var mı bak.
- **db bu sırada açılıyorsa (A-17 d23, `docs/worklog/2026-10-18-guild-startup-read-d23.md`):** lonca okuması başarısızsa db ana
  döngüye girmez, bekler ve okumayı tekrarlar; bu sürede oyuncu giriş yapamaz. Kanıt seviyeleri ayrı:
  - **VM runtime (RB-27 AFTER, Kanıtlı):** db'nin tam tablo lonca SELECT'i bir kez 1317 ile kesildi (`AMBIGUOUS` /
    `AMBIGUOUS_NO_RETRY`); db ana döngüye geçmedi, 1 sn bekledi, ikinci denemede loncaları doğru yükledi, ardından ana döngü
    başladı; lonca kasası doğru kaldı (7.654.321 → 7.654.621 → 7.654.921).
  - **Yalnız entegrasyon testi (Kanıtlı, oyun dışı):** MariaDB'nin 20 sn tamamen kapalı kalıp geri gelmesinde açılış okuması
    kendiliğinden toparlandı (2002, geçici MariaDB + gerçek libsql).
  - **Unverified:** game çekirdekleri çalışırken uzun süreli açılış beklemesi (bağlantı, zaman aşımı); client zaman aşımı ve
    yeniden bağlanma etkileri. Kalıcı hata (tablo/yetki/ayar) ve client/protokol hatasında db açılmaz (birim testi; VM'de denenmedi).
  - **Panel:** `GUILD_BOOT:` bekliyor / deneme ve süre / okundu / fatal-vazgeçti sinyalleri (yukarıdaki tablo).

### S2 — db önbellek süreci düşüyor
- **Oyuncu:** **Unverified.** Kod: game çekirdekleri çalışmaya devam eder ve db'ye yeniden bağlanmayı dener
  (`game/main.cpp:560`, retry); giriş/karakter seçimi ve çekirdek değişimi db olmadan tamamlanamaz.
- **Panel:** db pid'i kaybolur ya da değişir (dbstat `kind=proc`); db `sql_*.log` akışı durur; game tarafında db
  bağlantısının kopması.
- **Veri riski:** **yüksek.** db önbelleğindeki henüz yazılmamış oyuncu/item verisi (player ~7 dk, item ~5 dk aralık,
  D-8) ve tutulan başarısız yazımlar (`cache_held`) kaybolur, oyuncular son yazılan duruma geri döner (2b-1 worklog: "db
  çöker ya da yeniden başlarsa yazılmamış veri için kalıcı kurtarma yok"). db yokken game'in gönderdiği kayıt paketleri
  düşer (`game/desc_client.cpp:232-256`, A-44 Unverified).
- **Operatör:** core dump ve son `syserr`'i koru (yeniden başlatmadan önce; T-1), kök nedeni bul; geri dönüşte oyunculara
  geri alma duyurusu gerekebilir. Otomatik sessiz yeniden başlatma yok (1.7).

### S3 — game çekirdeği bir DB sorgusunda bekliyor
- **Oyuncu:** o çekirdekteki herkes donma/lag görür; diğer çekirdekler etkilenmez. `DirectQuery` çağıranın thread'inde
  (game ana döngüsü) çalışır (`docs/monitoring.md` SQL, `mode=direct`).
- **Panel:** o çekirdekte `late_pulses`, yüksek `work_max_us`, `direct_max_ms`; `[SLOW-GAME]` satırı; MariaDB'de
  `row_lock_waits`/`table_locks_waited`/`threads_running` (kilit mi, disk mi ayrımı: `docs/monitoring.md` → "Olay teşhisi").
- **Veri riski:** düşük; uzarsa client zaman aşımları (A-22 Unverified).
- **Operatör:** kilit tutan oturumu ve yedeğin aynı dakikada çalışıp çalışmadığını (`lock_ms`, :17) kontrol et; çekirdeği
  körlemesine öldürme.

### S4 — yazma kuyruğu büyüyor
- **Oyuncu:** çoğu zaman bir şey görmez (yazma asenkron); uzarsa kayıt gecikir.
- **Panel:** `q`/`cq`/`q_bytes` ve `oldest_ms_max` sürekli artış; `stuck_conns`; worker yoksa `workers_down`.
- **Veri riski:** kuyruktakiler süreç belleğindedir: süreç bu sırada düşerse kaybolur; kapanışta hiç denenmeyenler
  `unexecuted_at_quit` olarak sayılır ve deftere yazılır (RB-13).
- **Operatör:** nedeni bul (bağlantı mı, kilit mi, disk mi); kuyruk boşalmadan süreç yeniden başlatma.

### S5 — SQL kalıcı hata veriyor
- **Oyuncu:** ilgili işlem başarısız ya da güvenli şekilde reddedilir (A-17 düzeltmeleri, ör. RB-25/26); bazı eski
  yollarda sessiz başarısızlık hâlâ mümkün (A-17 kalan çağıranlar, A-47 önbelleksiz yazmalar).
- **Panel:** `res_permanent` / `pol_query_permanent`, defterde aile adı; oyuncu kaydıysa `save_*_err`, `cache_held`,
  `CACHE_HOLD`.
- **Veri riski:** o yazma uygulanmadı. Önbellekli oyuncu/item verisi db belleğinde tutulur ve tekrar yazılır, ama **db
  yeniden başlarsa kaybolur**. Önbelleksiz yazmalar (depo, affect, önbelleksiz item silme) kaybolabilir (A-47).
- **Operatör:** `cache_held` > 0 iken db'yi yeniden başlatma; aileye göre kök neden (şema farkı, yetki, kısıt); şema
  düzeltmesi yedek ve onayla.

### S6 — disk dolmaya yaklaşıyor
- **Oyuncu:** dolana kadar etki yok; dolunca MariaDB yazmaları başarısız olur ya da bekler (**Unverified**: motor/sürüm
  davranışı test VM'de denenmedi), log/telemetri yazılamaz.
- **Panel:** disk doluluk oranı ve eşik uyarısı (**bugün yok**, T-3); yedek boyut/yaş (`status-backup-*`); `ms_w`, `qlen`,
  `busy_pct`.
- **Veri riski:** yeni yazmalar başarısız olur (S5 gibi); yedek alınamayabilir.
- **Operatör:** büyüyen dizini bul (log arşivleri, yedekler, datadir); eski log/yedeği sadece saklama politikasına göre
  ve onayla sil; oyuncu varken MariaDB'yi zorla durdurma.

## Açık sorular (Faz 3 tasarımında)

- Disk doluluk ölçümü ve eşikleri (T-3); `max_connections` oranı.
- İşlem bazında kalıcılık izlemesi (aşama 1–6 için işlem kimliği) — korelasyon tasarımı (A-43 Plan).
- db önbellek süreci düştüğünde game'in davranışının runtime kanıtı (S2) ve client zaman aşımları (A-22).
