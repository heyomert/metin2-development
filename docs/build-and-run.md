# Derleme ve Çalıştırma

Son doğrulama: 2026-10-04 @ 5452c50f

Kesin, test edilmiş adımlar. Gizli bilgiler buraya asla yazılmaz — sadece nerede durdukları.

## Client

### Client exe'yi derle (Windows, VS 2022 Build Tools)
```powershell
$cm = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
cd client-src
& $cm -S . -B build -G "Visual Studio 17 2022" -A x64
& $cm --build build --config Release -- /m
```
- Bu makinede `-- /m` (paralel) bellek yetmezliğiyle düşüyor (C1060 "derleyicinin yığın alanı kalmadı", "disk belleği dosyası
  çok küçük"); kodda hata yokken. `-- /m:1` ile derle (2026-10-05'te bu şekilde 0 hatayla geçti).
- Çıktılar: `client-src/build/bin/Release/Metin2_Release.exe`, `config.exe`, `PackMaker.exe`, `DumpProto.exe`.
- `config.exe` → `client/config.exe` olarak kopyala (ayar programı, kaynağı `client-src/src/Config`; `config/metin2.cfg`'yi yazar).
- `Metin2_Release.exe` → `client/Metin2.exe` olarak kopyala (2026-10-04'te bu şekilde derlenip test edildi, ~5 dk).
- **Kural:** dağıtılan exe her zaman `client-src`'den derlenir. Upstream'in hazır exe'si kaynaktan eski kaldı
  (`docs/worklog/2026-10-04-login-input-secret-mode.md`).
- `client-src/build/` commit'lenmez (`client-src/.gitignore`).

### Asset'leri paketle
- Giriş `client/assets/<klasör>` → çıkış `client/pack/<klasör>.pck` (`client/assets/pack.py:8`).
- **Tuzak 1:** `python pack.py --all` klasörleri paralel paketliyor ve PackMaker sessizce hiçbir şey üretmiyor
  (2026-10-04'te 91 klasörden 1'i üretildi). Klasörleri **sırayla** paketle.
- **Tuzak 2:** PackMaker Git Bash'ten çalıştırılınca çıktı üretmiyor; **PowerShell**'den çalıştır.
- Tek klasör: `cd client/assets; .\PackMaker.exe --input root --output ..\pack`
- Hepsi, sırayla: `C:\Users\mertw\.m2dev\vm-scripts\pack-client-assets-serial.ps1` (`client/assets` içinden çalıştır).
- `client/pack/` commit'lenmez (`.gitignore`).

### Client'ı bir sunucuya yönlendir
- `client/assets/root/serverinfo.py` → `SERVER_IP`. Test için `192.168.56.20`. **Commit'lenmez.**
- Değiştirdikten sonra `root` klasörünü yeniden paketle.
- Server seç ekranında **"01. Metin2"** seçilir. "02. Test" `127.0.0.1`'e gider, kullanılmıyor.

## Server (test VM)

Sunucu dizini: `/usr/local/m2dev-acceptance/server` (repo `server/` + derlenmiş binary'ler).

### Başlat / durdur / durum
```sh
service m2dev status
service m2dev stop
service m2dev start
```
- Servis dosyası: kaynağı repoda `deploy/freebsd/rc.d/m2dev`, VM'de `/usr/local/etc/rc.d/m2dev`. Kurulum:
  `install -o root -g wheel -m 0555 deploy/freebsd/rc.d/m2dev /usr/local/etc/rc.d/m2dev` (eski kopya repo dışında
  `C:\Users\mertw\.m2dev\vm-scripts\m2dev.rc`). A-61 sürümünü tek başına kurma.
- Bakımda önce eski sürümle tam duruşu ve yedeği doğrula. Önce `deploy/freebsd/backup/m2dev-backup.sh`,
  ardından aynı sürümden `server/{service_state.py,channels.py,start.py,stop.py}` ve en son rc betiğini kur.
  Geri dönüş sırası tersidir. 15 Aralık kabul VM’sinde değişen dört eski dosya `/root/a58-20261215/prev` altında. `channels.py` aynıydı, `service_state.py` yeniydi.
- A-61 sürümünde `service m2dev status` yalnız beklenen tam kümede başarılıdır. Tek kanal için db, auth,
  üç CH1 ve bir CH99 çekirdeği beklenir. `service m2dev stopped` yalnız tüm süreçler durduğunda başarılıdır.
  Eksik kümede ikisi de başarısızdır. PID, program adı ve kurulumun `share/bin` yolu birlikte denetlenir.
  Kısmi başlatmada kaydedilmiş süreçler PID dosyasında kalır. Yazılamayan son çocuk için duruş istenir.
  Bozuk PID dosyası, kayıtsız süreç veya okunamayan süreç bilgisi varsa önce nedeni araştır. PID dosyasını
  silerek ya da db'yi tek başına başlatarak müdahale etme. Beklenen küme `channels.py` ile belirlenir (0 = tümü).
- FreeBSD'de başlatma ve `consistent` yedek `/var/run/m2dev-consistent.lock` için yazma izni gerektirir.
  Çakışmada ikinci komut reddedilir. Kilit dosyasının varlığı kilidin tutulduğunu göstermez. Dosyayı silme.
- rc başlatıcıyı bekler. `start.py` alt süreçleri ayrı oturumda başlatarak konsol SIGHUP riskini ele alır.
  Kapanış sırası çekirdekler, auth, db. Ortak 30 saniyelik bekleme süresi dolduğunda yeni sinyal gönderilmez.
  `restart` başarısız duruşun ardından başlatmaya geçmez. Durum kontrolü dinlenen portları veya oyunun hazır
  olduğunu kanıtlamaz. rc çıktısında sıfır başarıyı gösterir. Hata ayrıntısı için komut çıktısını ve logu oku.
- Yerel test `python -B tools/acceptance/test_service.py`. FreeBSD testi `sh deploy/freebsd/test-m2dev-pids.sh <repo kökü>`
  veya varsayılan kabul VM'sinde `sh deploy/freebsd/test-m2dev-pids.sh --installed`. İkincisi kurulu
  betikleri kaynak olarak okur. Her iki yöntem geçici dizinde kısa ömürlü test süreçleri çalıştırır,
  30 saniyelik süre aşımını bekler. Çalışan oyunun PID dosyasını değiştirmez. [VM sonuçları ve kapsam](worklog/2026-12-15-a58-a61-servis-kabulu.md).
- `/etc/rc.conf`: `m2dev_enable="YES"`, `m2dev_channels="1"`. Açılışta otomatik başlar (2026-10-04'te yeniden başlatmayla doğrulandı).
- `start.py` çıktısı: `/var/log/m2dev.log`. Süreç PID'leri: `/usr/local/m2dev-acceptance/server/pids.json` (VM'de, `start.py` yazar).
- Süreç log'ları: `channels/<süreç>/syserr.log` (sadece bu çalışma), önceki çalışmalar `log/syserr_<son yazma>.log` (son 30;
  `docs/monitoring.md` → "Hata kaydı ve önceki çalışmalar"), `syslog.log`. T-1'den önce derlenmiş binary'lerde `syserr.log` her
  açılışta **sıfırlanır**; kapanma kanıtı gerekiyorsa yeniden başlatmadan önce kopyala.
- Durdurmadan önce oyunda kimse olmadığını kontrol et:
  `sockstat -4c | grep -E ":(1101[1-3]|11991|11000) " | grep -v 127.0.0.1`

### Güvenlik duvarı (`pf`)
- Kural dosyası repoda: `deploy/freebsd/pf.conf` (LF satır sonu şart: `.gitattributes` → `deploy/** text eol=lf`). VM'de `/etc/pf.conf`.
- Ne yapar: çekirdekler arası **P2P portlarına** (12000–12999) sunucu dışından gelen TCP'yi düşürür. Kodda P2P'nin kimlik
  doğrulaması yok (`docs/roadmap.md` K-1). Geri kalan trafik (SSH, oyun portları, db) etkilenmez.
- `/etc/rc.conf`: `pf_enable="YES"`, `pf_rules="/etc/pf.conf"`. Açılışta kendiliğinden yüklenir (2026-10-05'te yeniden başlatmayla doğrulandı).
- Durum / kural / sayaç: `pfctl -s info`, `pfctl -vsr` (sayaçta engellenen paket sayısı görünür).
- Kuralı değiştirirken: önce `pfctl -nf /etc/pf.conf` (sözdizimi), sonra otomatik geri alma zamanlayıcısı kur
  (`daemon -f -p /var/run/pf-rollback.pid sh -c 'sleep 300; pfctl -d'`), yeni SSH bağlantısı çalışınca iptal et.
- Doğrulama (dışarıdan, host'tan): `Test-NetConnection 192.168.56.20 -Port 12011` → `False`, `-Port 11011` ve `-Port 22` → `True`.
- **Production'da aynı kural gerekli:** `docs/production-checklist.md` K-1. Ayrıntı: `docs/worklog/2026-10-05-p2p-firewall.md`.

### Config dosyaları ve yönetim kanalı
- VM'de `server/share/conf/` (çekirdeklerin `conf` symlink'i buraya bakar) dosyaları `640`, klasör `750` (2026-10-05). Bütün süreçler `root`.
  `server/perms.py` her şeyi `0o777` yapar; **yeniden çalıştırma**, çalıştırırsan izinleri geri düzelt (`docs/roadmap.md` A-12).
- `game.txt` → `ADMINPAGE_PASSWORD`: VM'de rastgele değer; kopyası VM'de `/root/.m2dev-admin-channel-password`, host'ta
  `C:\Users\mertw\.m2dev\secrets\admin-channel-password`. Repodaki `game.txt`'de yer tutucu var — repodan kopyalarsan değeri yeniden ayarla.
- `ADMINPAGE_IP: 127.0.0.1` — boş bırakma (boşsa şifreyi bilen herkes yönetici olur).
- Config değişikliği için `service m2dev` yeniden başlatılmalı (çekirdekler config'i açılışta okur).
- Şifreyi değiştirirken ya da kontrol ederken değeri ekrana basma; özet (`sha256`) ve sayım kullan. Ayrıntı: `docs/worklog/2026-10-05-admin-channel-config.md`.

### Veritabanı (MariaDB 11.8)
- **Zorunlu ayar:** `sql_mode=NO_ENGINE_SUBSTITUTION` (upstream şartı: `server-src/README.md:1078`).
  VM'de `/usr/local/etc/mysql/conf.d/zz-acceptance.cnf` içinde.
- Bu dosya **644** olmalı. MariaDB `mysql` kullanıcısıyla çalışır, `600` izinli dosyayı sessizce atlar
  (`docs/worklog/2026-10-04-mariadb-sql-mode.md`).
- Doğrulama: `mysql -e "SELECT GLOBAL_VALUE, GLOBAL_VALUE_ORIGIN FROM information_schema.SYSTEM_VARIABLES WHERE VARIABLE_NAME='SQL_MODE'"`
  → `NO_ENGINE_SUBSTITUTION | CONFIG`.
- `bind-address=127.0.0.1` bilinçli olarak böyle (upstream `0.0.0.0` diyor; burada sadece VM içinden erişim).
- **Giriş artık `PASSWORD()` kullanmıyor (K-2 B, 2026-10-05):** şifre özeti `game` içinde hesaplanıyor
  (`server-src/src/game/utils.cpp` → `mysql_native_password_hash`, saklanan `*SHA1(SHA1)` biçimiyle aynı). SQL'e şifre gitmiyor,
  `old_passwords` ayarı girişi etkilemiyor. Boş şifre sunucuda reddediliyor. Ayrıntı: `docs/worklog/2026-10-05-k2-password-review.md`.
- Şemalar: `server/sql/*.sql`. Şema değişikliği = `server/sql` dosyası + mevcut DB için migration SQL (PR açıklamasında).
- **Yedek:** saatlik sıcak yedek (cron), bakım öncesi `m2dev-backup consistent`, günlük çekme + geri yükleme testi. Kurulum,
  felakette geri yükleme ve durum dosyaları: `docs/backup.md`. Veritabanına elle dokunmadan önce bakım yedeği al.

### Quest derleme
- `server/share/locale/english/quest/make.py` sadece `locale_list`'teki quest'leri `qc` ile `object/`'e derler (`make.py:71`).
- VM'de nasıl çalıştırıldığı kayıtlı değil (Unverified). VM'de `/root/m2dev-acceptance-quest-build.log` var.
- Tek bir quest'i derlemek: quest dosyasının bulunduğu klasörde `./qc <ad>.quest`; `qc`, çağrılan her fonksiyonu
  `quest_functions`'a karşı doğrular ve `object/` altına yazar (A-19 ve bahis quest'i düzeltmesinde böyle kuruldu).

### Quest metinleri ve dil dosyaları
- Quest metinleri `gameforge.*` anahtarları. game Avrupa locale'inde **yalnız** `locale/english/translate.lua`'yı yükler
  (`server-src/src/game/questlua.cpp:555-566`, sabit dosya adı). `translate_<dil>.lua` dosyaları çalışma anında okunmaz ve
  **otomatik geri düşme değildir**: dil değiştirmek o dosyayı `translate.lua` yerine koymak demektir.
- Eksik anahtar `nil` olur ve quest Lua hatasıyla durur; geri düşme yoktur. Bu yüzden yeni ya da biçimi değişen bir anahtar
  **bütün** `translate*.lua` dosyalarında aynı yer tutucu dizisiyle (`%s`/`%d` sayısı, sırası, tipi) bulunmalı. Güvenilir
  çeviri yoksa o dilde İngilizce metin konur ve çeviri kalitesi borcu olarak kaydedilir (roadmap A-36).
- Quest'te biçimlendirilecek metin `string.format(anahtar, …)` ile kullanılır; şablon anahtarını `..` ile birleştirmek
  `%s`'yi oyuncuya ham gösterir (A-31). Bilinen açıklar: A-35 (Türkçe paritesi), A-36 (otomatik kontrol, `locale.gold`).

### Server binary'lerini derleme (VM)
Doğrulandı 2026-10-05: sıfırdan yapılandırma 12 sn, derleme 116 sn (`-j4`), 0 hata, 372 uyarı.
```sh
cmake -S /usr/local/m2dev-acceptance/server-src -B /root/build-verify -DCMAKE_BUILD_TYPE=Release
cmake --build /root/build-verify -j4
```
- Çıktı: `<build>/bin/{game,db,qc}`. Derleme çalışan sunucuya **dokunmaz** (çıktı sadece `bin/`'e gider, `server-src/CMakeLists.txt:46`;
  kopyalama/install adımı yok).
- Çalışan binary'ler: `/usr/local/m2dev-acceptance/server/share/bin/{game,db,qc}` — kanal klasörlerindeki `channelN_coreM` ve `db`
  bunlara symlink. Devreye almak = `service m2dev stop` → **`m2dev-backup consistent`** (kayıpsız DB yedeği; servis çalışırken
  reddeder, `docs/backup.md`) → **`m2dev-install-binaries.sh`** (game + db birlikte, aşağıda) → servisi başlat → test.
- VM kaynak ağacı `/usr/local/m2dev-acceptance/server-src`, repodaki `server-src` ile aynı (460 dosyanın içerik özeti eşleşti).
  Kod değiştirirken önce repodaki değişikliği VM'e taşı, sonra derle.
- **İki derleme dizini var, farkı bil:**
  - `/usr/local/m2dev-acceptance/build/server-freebsd`: 4 Ekim derlemesi. Sunucu kodu `-O3`, ama vendor MariaDB kütüphanesi
    `-O2 -g` ile derlenmiş (`libmariadbclient.a` 3,5 MB, debug bilgili). Sebebi kayıtlı değil. **Artık kullanılmıyor.**
  - `/root/build-verify`: yukarıdaki komutla sıfırdan; her şey `-O3`, MariaDB kütüphanesi debug bilgisiz (0,9 MB). **Bundan sonra burada derle.**
- **Şu an çalışan binary'ler (2026-10-06):** `game` ve `db` → `f62f10833` (PR #20 merge; `src=archive`, `/root/build-f62f10833b44`),
  installer ile kuruldu; kimlik `share/bin/BUILD` ve `/var/db/m2dev/deploy.log`'da. Önceki çift (1c, PR #17, gömülü kimliksiz)
  `share/bin/.prev.20261006T202254Z.51584/`'de; ondan önceki çift `/root/pre-1c-2026-10-06/`'da (sha256 ile). `qc` → 4 Ekim
  derlemesi.
- VM kaynak dosyaları: değiştirdiğin dosyayı VM'e LF olarak kopyala (`tr -d '\r' < dosya | ssh bsd "cat > hedef"`), sonra özetleri
  karşılaştır. VM'deki diğer kaynak dosyalar CRLF (Windows checkout'tan); derleyici için fark etmez.
- Debug bilgisi kararı: çökme analizinde (roadmap 1.7) debug bilgili binary işe yarar. `Release` debug bilgisi içermiyor;
  `RelWithDebInfo` ya da ayrı sembol dosyası değerlendirilmeli — henüz karar verilmedi.
- Yedekler (VM): 4 Ekim binary'leri ve özetleri `/root/build-baseline-2026-10-05/`; K-3 öncesi kaynak dosyaları `/root/k3-code-backup/`.
  Geri dönüş: servisi durdur → `cp /root/build-baseline-2026-10-05/game /usr/local/m2dev-acceptance/server/share/bin/game` → başlat.

### Derleme kimliği ve kurulum (roadmap 1.9 / T-2)
Her game ve db binary'si hangi kaynaktan derlendiğini kendi içinde taşır; kurulum bu kimliği ve dosyanın SHA-256'sını
kaydeder. Kod: `server-src/cmake/BuildIdentity.cmake`, `src/common/build_identity*.h`, `deploy/freebsd/m2dev-install-binaries.sh`.

**Kimlik her derlemede hesaplanır** (configure anında değil); değişmediyse başlık yazılmaz, hiçbir şey yeniden derlenmez;
değiştiyse sadece iki `version.cpp` derlenir (ölçüldü). Kaynak, ilk uyan:

| `src` | Ne zaman | `commit` / `dirty` |
|---|---|---|
| `git` | `server-src` bir git çalışma ağacında | `HEAD` / `server-src` altında git'in gördüğü her şey: değişmiş, izlenmeyen **ve yok sayılan** dosyalar (`GLOB_RECURSE` yok sayılan `old_BK/*.cpp`'yi de derler), bu derlemenin kendi derleme dizini hariç. `client/` sayılmaz |
| `archive` | `server-src/SOURCE_COMMIT` 40 hex (`git archive` + `export-subst`) | dışa aktarılan commit / `0` (açıldıktan sonraki değişikliği **göremez**) |
| `injected` | `-DM2_BUILD_COMMIT=<40 hex> -DM2_BUILD_DIRTY=0\|1` | verilen değer (doğrulanmamış beyan) |
| `none` | hiçbiri | `unknown` + derlemede görünür CMake uyarısı; derleme sürer |

Çalışırken: açılışta `version.txt` (game) / `VERSION.txt` (db) `component=… commit=… dirty=… src=… describe=…` ve syslog'da
`BUILD:` satırı; sağlık ve SQL `sum` satırlarında `build= build_dirty= build_src=` (`docs/monitoring.md`).

**Kurulum politikası** (`m2dev-install-binaries.sh`, varsayılan `production`, fail-closed):

| Kimlik | Geliştirme (installer yok) | `--policy test-vm` | `--policy production` |
|---|---|---|---|
| `git`, `dirty=0` | ✓ | ✓ | ✓ (**sadece bu**) |
| `git`, `dirty=1` | ✓ + uyarı | sadece `--policy dev` | ✗ |
| `archive` | ✓ | ✓ | ✗ |
| `injected` | ✓ + uyarı | sadece `--policy dev` | ✗ |
| `none` / `unknown` | ✓ + CMake uyarısı | sadece `--policy dev` | ✗ |
| işaret yok/bozuk/çift, alanları `src` ile tutarsız, game ≠ db (commit/dirty/src), hedeften çalışan game/db süreci | — | ✗ (`dev` dahil) | ✗ |

İşaretin alanları kaynak türüyle tutarlı olmalı, `BuildIdentity.cmake`'in ürettiği gibi: `git` → 40 hex commit, `dirty`
`0|1`; `archive` → 40 hex, `dirty=0`; `injected` → 40 hex; `none` → `commit=unknown dirty=unknown`. Sözdizimi tek başına
yetmez (ör. `src=git commit=unknown` biçimce geçerli ama tutarsız; her politikada reddedilir). `test-vm` ve `production`
`commit=unknown`'ı ayrıca, tutarlılık kontrolünden bağımsız olarak da reddeder.

Her politikada: iki binary önce tamamen doğrulanır (hiçbir dosyaya dokunmadan), sonra aşama → mevcut çifti yedekle
(`share/bin/.prev.<zaman>.<pid>`) → `rename` → SHA-256 doğrula → `share/bin/BUILD` + `/var/db/m2dev/deploy.log`. İkinci dosya,
doğrulama ya da kayıt adımı başarısız olursa önceki çift (ve `BUILD`) geri konur ve doğrulanır; `result=installed` sadece
hepsi başarılıysa yazılır (`result=failed rolled_back=1` denetim için). Süreç kontrolü `procstat -b -a` ile gerçek binary
yolundan yapılır (A-61 ile de kurulum bu bağımsız doğrulamayı korur). Modlar: binary `0755`, `BUILD` `0644`, `deploy.log` `0640`,
dizinler `0750`/`0700`; herkese yazılabilir bir şey oluşturulmaz. Testler: `deploy/freebsd/test-install-binaries.sh`.

**Deployment sözleşmesi: game ve db her zaman aynı build'den birlikte kurulur ve birlikte geri alınır; tek binary
yükseltme/geri alma desteklenmez.** Aralarındaki iç paketler (`common/packet_headers.h` `DG`/`GD`) birlikte değişebilir: A-17
(`docs/worklog/2026-10-11-player-load-guards.md`) `DG::ITEM_LOAD`/`DG::QUEST_LOAD` düzenini değiştirdi. Eski db + yeni game
fail-fast (eski düzen reddedilir, oturum kapanır); yeni db + eski game bellek yanlış ayrıştırması yapmaz ama yeni paketleri
tanımadığı için karakter item/quest yüklenmeden girebilir. Bu kombinasyonu installer'ın çift kontrolü (game ≠ db → ✗,
yukarıdaki tablo) ve `.prev` çiftinin birlikte geri konması engeller; elle tek dosya kopyalanmaz.

**Gömülü kimliği olmayan bir çifte elle geri dönüş.** Kimlikten önce derlenen binary'lerde (1c ve öncesi) işaret yoktur;
installer onları her politikada reddeder (beklenen sınır). Geri dönmek gerekirse önceki durumun **tamamı** geri getirilir:
1. `service m2dev stop`; `procstat -b -a` ile `share/bin`'den çalışan game/db kalmadığını doğrula.
2. `.prev.<zaman>.<pid>/{game,db}`'yi `share/bin`'e kopyala (`cp -p`, sonra `mv -f` ile yerine), iki SHA-256'yı `deploy.log`
   satırındaki `prev_game_sha256` / `prev_db_sha256` ile doğrula.
3. `share/bin/BUILD`: kurulumdan önce vardıysa `.prev`'deki kopyayı geri koy; **yoktuysa sil** (eski binary'yi yeni kimlikle
   etiketli bırakma).
4. `deploy.log` silinmez; geri dönüş yeni bir satırla kaydedilir (`result=manual_rollback`, geri konan SHA'lar, neden).
5. `service m2dev start`; 6 süreç (`procstat -b`), giriş ve temel sağlık (`m2metrics.py`, `syserr`) doğrulanır.

**Kanıtın sınırı:** gömülü işaret = binary'nin kendi kaynak kimliği **beyanı**; SHA-256 = kurulan **tam dosya**; temiz git
derleme yolu = kaynak ağacının **doğrulanmış** durumu. Hiçbiri tek başına imzalı derleme/özgünlük kanıtı değildir; işaret
taklit edilebilir. A-12 izin/deploy bütünlüğü bu tehdidi azaltır; imzalı derleme gerekirse ayrıca değerlendirilir.

**Production yolu (henüz yok):** git'li bir FreeBSD derleme makinesinde, istenen commit'i temiz bir dizine klonlayıp ayrı
dizinde derleyen, derlemeden önce ve sonra `git status`'u yeniden kontrol eden ve işaretin `HEAD` ile aynı olduğunu
doğrulayan tek giriş noktalı release script'i. Kurulmadan ve fiilen test edilmeden production kapısı kapanmaz.

**Test VM bugün (git yok) — `archive` yolu:**
```sh
# Windows (repo kökü): commit'lenmiş içerik; tar.umask=022 -> 0644/0755, herkese yazılabilir dosya yok;
# core.autocrlf=false -> üyeler Git blob'larıyla aynı bayt (aşağıdaki tuzak 3)
git -c core.autocrlf=false -c tar.umask=022 archive --format=tar.gz -o server-src-<commit>.tar.gz <commit> server-src
# VM: her seferinde temiz dizin; -m dosyalara açılma zamanını verir (aşağıdaki saat farkı)
rm -rf /root/src-<commit> && mkdir /root/src-<commit> && tar -xzmf server-src-<commit>.tar.gz -C /root/src-<commit>
cmake -S /root/src-<commit>/server-src -B /root/build-<commit> -DCMAKE_BUILD_TYPE=Release && cmake --build /root/build-<commit> -j4
sh m2dev-install-binaries.sh --policy test-vm /root/build-<commit>/bin/game /root/build-<commit>/bin/db
```
Tuzaklar (ölçüldü 2026-10-06): (1) Windows saati VM'den ~4,7 dk ileride (VM'de `ntpd` kapalı); `git archive` dosya
zamanlarını commit zamanı yazar → `-m` olmadan açılan dosyalar VM'e göre "gelecekte" kalır ve make o süre boyunca her şeyi
yeniden derler. (2) FreeBSD `make` zamanları saniye çözünürlüğünde karşılaştırır; kimlik başlığı bu yüzden sadece
değiştiğinde ve içinde bulunulan saniye geçtikten sonra yazılır (`BuildIdentity.cmake`). (3) Git for Windows sistem
ayarı `core.autocrlf=true` (`C:/Program Files/Git/etc/gitconfig`) ve `server-src`'de `text`/`eol` özniteliği yok → `git archive`
metin dosyalarını CRLF'ye çevirir (ölçüldü 2026-10-07, `8fbec589`: 1.423 üyenin 1.422'si blob'dan farklı). `-c core.autocrlf=false`
ile farklı kalan 4 üye beklenen: `SOURCE_COMMIT` (`export-subst`) ve 3 LFS resmi (arşivde pointer değil içerik). Derlemeyi
etkilemiyordu; arşiv baytlarının commit'le aynı olması için. Kalıcı `.gitattributes` kuralı ayrı analiz (roadmap teknik borç).

## Test ortamı

- VM: VirtualBox `M2DEV_FREEBSD151_ACCEPTANCE` (FreeBSD 15.1), host-only IP `192.168.56.20`.
- 15 Aralık ölçümü, 4 vCPU ve 4 GiB RAM ile CH1 (üç çekirdek) ve CH99, auth, db, MariaDB çalıştı.
  Tek oyuncuda `top` 1408 MiB boş bellek bildirdi, swap kullanılmadı. Bu bir alt sınır veya yük testi değildir.
  Docker gerekmiyor. Windows'ta hem kullanılabilir RAM'i hem de commit sınırına kalan payı izle (A-57).
- Erişim: `ssh bsd` (`~/.ssh/config`, anahtar tabanlı). Yedek anahtar ve VM root şifresi repo dışında
  `C:\Users\mertw\.m2dev\secrets\`.
- **Dikkat:** `ssh vm` (127.0.0.1:10022) başka bir VM'dir (MARTYSAMA), bu projeyle ilgisi yok.
- GM test hesabı: login `admin`, karakter `[SA]Admin`, `IMPLEMENTOR` (`common.gmlist`). Şifre sadece geliştirme
  amaçlı, VM'de `/root/.m2dev-acceptance-test-password` içinde. `common.gmhost` = `*.*.*.*` (production'da değişmeli).
- Diğer hesap: `test` (karakter `Test`, GM değil).
- Çökme dökümü açık (2026-10-16, beklenmedik bir sıfırlanmadan sonra): `/etc/rc.conf` `dumpdev="AUTO"` (önceki `NO`; yedek
  `/root/rc.conf.before-dumpdev-20261016`), döküm cihazı swap `ada0p3` (1 GB; minidump), panic sonrası `savecore` `/var/crash`'e yazar.
  Kapatmak: `sysrc dumpdev="NO"` ve `dumpon off`.
- 2026-10-04'te alınan yedekler (VM `/root`): `loginlog2.before-is_gm-fix.sql`, `loginlog2.before-playtime-fix.sql`,
  `zz-acceptance.cnf.bak`, `m2dev.rc.bak`.

## Hızlı sorun giderme

| Belirti | İlk kontrol | Ayrıntı |
|---|---|---|
| Login kutularına yazı yazılamıyor | `client/log/syserr.txt` → `AttributeError: module 'ime' ...` | `docs/worklog/2026-10-04-login-input-secret-mode.md` |
| "Oyunu başlat" sonrası login'e dönüş | Kanal çekirdeğinin `syserr.log`'unda `cannot find server for mapindex` | `docs/worklog/2026-10-04-channel-cores-map41.md` |
| VM açıldı, sunucu yok | `service m2dev status`, `/var/log/m2dev.log` | `docs/worklog/2026-10-04-vm-autostart-sighup.md` |
| db açılışta "Data too long / truncated" | `sql_mode`'un kaynağı `CONFIG` mı | `docs/worklog/2026-10-04-mariadb-sql-mode.md` |
| `pack/` boş ya da eksik | Paralel paketleme / Git Bash | Bu dosya → "Asset'leri paketle" |
