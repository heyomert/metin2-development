# A-58 ve A-61 servis denetimi ve tutarlı yedek

- **Tarih:** 2026-12-15
- **Tür:** düzeltme
- **Alan:** server / runtime / FreeBSD
- **Durum:** Aktif
- **PR / commit:** [A-58/A-61 PR kaydı](https://github.com/heyomert/metin2-development/pulls?q=is%3Apr+head%3Afix%2Fa58-stale-pids) (taban `8fd483205`)

## Problem / hedef
Eski PID dosyası açılışı engellememeli. Eksik süreç, gözlem hatası veya zaman aşımı başarı sayılmamalı.
Yedek için durmuş olduğu doğrulanan servis, tutarlı yedek bitene kadar başlatılamamalı.

## Kök neden / kanıt
[İlk inceleme ve etki analizi](2026-12-14-kayit-ve-servis-denetimi.md) geçerli.
Yerel dalda `server/service_state.py` içinde görülen adayın `procstat` çıktısında eksik olması dikkate alınmıyordu.
[FreeBSD 15.1 procstat_bin](https://github.com/freebsd/freebsd-src/blob/releng/15.1/usr.bin/procstat/procstat_bin.c#L50-L55)
yol veya sürüm okunamazsa satırı atlayabilir. `m2dev-backup.sh` tek seferlik duruş kontrolünden sonra başlatmaya açıktı.
`test-m2dev-pids.sh` ilk senaryoda aynı canlı PID'yi iki defa vererek geçerli eski PID yerine bozuk kayıt oluşturuyordu.

## Değişiklik öncesi etki analizi
Yüksek risk. Önceki servis kapsamındaki başlatma, durdurma, durum ve yedek kararı birlikte incelendi.
Kısmi gözlemde yanlış sürece sinyal ve yanlış duruş kararı önlenmeli. Geçişte yok olan bir PID normal kapanışı bozmamalı.
Başlatma ve tutarlı yedek karşılıklı dışlanmalı. Aynı anda ikinci başlatma denenirse beklemeden hata dönmeli.
Sıcak yedek ve kapanış sırası korunmalı. Kilit süreç sonunda serbest kalmalı. Yeni kontroller bakım komutlarıyla sınırlı.
Oyun döngüsü, paketler, DB şeması, karakter verisi, quest ve client değişmiyor. Çalışan sisteme kurulum yapılmıyor.
Üretimde hatayı komut dönüşü, servis logu ve yedek durum kaydıyla ayır. Süreç varlığı bağlantı hazırlığını kanıtlamaz.
Geri dönüşte bakım süresince yeni işlem açmadan eski rc, Python ve yedek dosyalarını birlikte geri yükle.
İlk planda RB-01/02/06 ve geri yükleme vardı. Uygulanan kapsam ve seçim gerekçesi son bölümde yer alıyor.

## Reddedilen yaklaşımlar
Yalnız PID eşleşmesi, eksik gözlemi durmuş sayma ve yedek başında tek kontrol veri bütünlüğü için yetersiz.
Süre sınırı aşıldığında zorla kapatma veya db'yi önce durdurma önbellek kaybına yol açabilir.

## Çözüm
- `server/service_state.py` iki kaynağı karşılaştırıyor. Bir adayın yolu eksikse yeni süreç listesiyle aradaki
  çıkışı kontrol ediyor. Süreç hâlâ görünüyorsa işlem hata veriyor. Gözlem komutlarının her birinin sınırı 5 saniye.
- `server/start.py` kanal sınırını, mevcut süreçleri ve PID kayıtlarını kontrol ediyor. Kayıt atomik olarak
  yenilenemediğinde yalnızca henüz kayda girmeyen son çocuğun durmasını istiyor. Kapanmazsa hata dönüyor.
- `server/stop.py` FreeBSD'de her sinyalden önce tüm süreçleri tekrar doğruluyor. Önceki gruptan dönen,
  kayıtsız veya süre dolduktan sonra hâlâ çalışan süreç varsa sonraki sinyal engelleniyor.
  Windows kolunda `taskkill` PID yanında program adıyla sınırlandı. FreeBSD yol doğrulaması Windows'ta yok.
- [FreeBSD rc.subr](https://github.com/freebsd/freebsd-src/blob/releng/15.1/libexec/rc/rc.subr#L1542-L1558)
  varsayılan yeniden başlatmada stop hatasından sonra start çağırabilir. Yerel rc açıkça duruş başarısını arıyor.
- [FreeBSD lockf](https://github.com/freebsd/freebsd-src/blob/releng/15.1/usr.bin/lockf/lockf.1)
  ile `consistent` komutunun açık tuttuğu 4 numaralı dosya tanıtıcısı ve başlatıcının `flock` çağrısı
  `/var/run/m2dev-consistent.lock` üzerinde dışlama sağlamak üzere tasarlandı. Kilitler beklemeden alınır.
  Bu düzen mevcut tek kurulumlu FreeBSD ortamı içindir. Elle doğrudan binary başlatmayı engellemez.

## Doğrulama
- Önceki yerel sürümün 14 testi geçti. Ek senaryolarda eksik yol bilgisinin kabulü, kapanan çekirdeğin tekrar
  görünmesi ve son kontrolde kayıtsız auth görülmesi hâlinde db'ye sinyal gönderimi yerelde yeniden üretildi.
- İlk 14 test yeni kodla aynen çalıştırılınca 13 geçti. Süre testi ilk kontrolde saati 31 saniyeye atlatıp dört
  sinyal bekliyordu. Süre artık ilk sinyalden önce de kontrol ediliyor. İki ayrı test ilk sinyal öncesi zaman
  aşımında sıfır, çekirdekler kapanırken zaman aşımında dört sinyal ve her iki durumda db'ye sıfır sinyal arıyor.
- `python -B tools/acceptance/test_service.py` 29/29. Kısmi açılış, normal sıra, işlem listesi, PID dosyası,
  sinyal hatası ve kilit kararları sınandı. Shell testleri rc işlevlerini ve yedek koşulunu gerçek dosyalardan
  alıp sahte dış komutlarla çalıştırıyor. Üç shell betiği için `dash -n` geçti.
- Kapsam dışında kalanlar gerçek FreeBSD `procstat` ve `rc.subr` çıktısı, iki farklı sürecin gerçek BSD kilidi,
  kontrol ile sinyal arasındaki PID değişimi, bağlantı hazırlığı ve DB yazımının tamamlandığına dair kanıt.
  Windows'ta gerçek süreç durdurulmadı. Yerel testler A-52 veya çökme sonrası veri kurtarma kabulü sağlamaz.

## VM kabulünde bulunan kapanış yarışı ve etki analizi
18:59:46'da dört çekirdeğe sinyal gittikten sonra `missing executable path for a running process` görüldü.
Kalan auth ve db için hem status hem stopped hem de ikinci başlatma reddedildi. Yeni duruş doğrulaması
19:00:01'de tüm yazımları tamamladı. Hangi PID'nin yolu kaybolduğunu ilk hata metni göstermiyor.
İki gözlem arasındaki geçiş sonlanma süresini aşabilir. Yüksek riskli A-61 kapsamında yalnız aynı grupta
SIGTERM gönderilmiş PID'lerin geçici yol eksikliğinde tam envanteri yeniden al. Belirsizlik sürerken sinyal
gönderme, ortak süreyi uzatma. Başlatma, yedek ve durum komutları belirsizlikte hemen hata vermeye devam etmeli.
Kalıcı eksiklik, başka PID, zaman aşımı ve başarılı sırayı yerelde ve normal duruşu VM'de tekrar kontrol et.

## Kalan testlerin seçimi ve etki analizi
Kabul betiği değişikliği yalnız test süreçlerini etkiler. Gerçek işletim dosyaları, veri ve servis ayarları
aynı kalır. VM'deki sürümü doğrudan kaynak olarak kullan. Testin rc dizinini ve logunu geçici dizine
yönlendir, gerçek PID dosyasını değiştirme. Kapanması geciken çekirdeği sınırlı süre çalışan bir test süreciyle
temsil et. Süre dolduğunda db'ye sinyal gitmemesi ve yeniden başlatmanın denenmemesi gerekir.
Önceki gerçek giriş ve kapanış sonuçlarını koru. Başarısızlığı gerçek sunucuda süreç öldürerek zorlama.

## FreeBSD 15.1 kabulü, 15 Aralık 2026
Kullanıcı mevcut VM'de normal oyun testi ve 4 GiB ayarının korunmasını istedi. Yeni ortam, snapshot, tam yedek,
migration veya elle oyuncu verisi değişikliği yapılmadı. Eski dosyalar karşılaştırıldı. Yalnız değişen dört
dosya `/root/a58-20261215/prev` altında (28 KiB). `channels.py` zaten aynıydı. Önce altı sürecin kimliği
doğrulandı, ilk kapatma yeni durdurucunun bellekte çalıştırılmasıyla yapıldı. Kurulum tam duruşta yapıldı.
Kurulu dosyaların içerikleri dal ile karşılaştırıldı. Kurulu baytların SHA-256 başlangıçları (channels.py CRLF, diğerleri LF), son sürümde sırasıyla
yedek `205dc52bdacc`, channels `64be6f04ab8f`, service_state `6c89742d01a0`, start `17e3973b4842`,
stop `992de7efd7bb`, rc `41b4435b7e49`.

- **Kapanış yarışı.** İlk uygulamada üç ek testin biri aynı hatayı verdi. Artık eksik yol hatası PID kümesini
  taşır. Yalnız o grupta sinyal gönderilmiş süreçlerin yol bilgisi eksilirse tam gözlem tekrarlanır.
  Kalıcı hata veya başka PID yeni sinyali engeller. Yerel testler 32/32. Düzeltme sonrası 19:01:35 ve
  19:04:15 kapanışları ilk komutta çekirdekler → auth → db sırasıyla tamamlandı. Gerçek geçici eksikliğin
  bu iki kapanışta tekrarladığı bilinmiyor. Yerel test aynı hatayı doğrudan üretiyor.
- **Açılış.** Eski PID dosyası (4426–4431) kapanışta değişmedi. `shutdown -r now` sonrası elle başlatmadan
  19:02'de db 1798, auth 1959, dört çekirdek 1960–1963 ve 11 dinleme soketi görüldü. Başlatma sürerken
  durum sorgusu kilit hatası verdi. Sonra 6/6, dört çekirdekte yeni ölçüm ve gerçek giriş doğrulandı.
  Bu açılışta eski PID'lerin başka bir sürece atanması kanıtlanmadı. Ayrı bir salt okunur kontrolde canlı
  Python PID'si yalnız bellekte eski kayda kondu, oyun sanılmadı. Diskteki PID listesine elle dokunulmadı.
- **Durum ve kilit.** İkinci başlatma reddedildi, PID dosyası değişmedi. Gerçek kısmi durumda hem
  `status` hem `stopped` hata verdi. Duruşta gerçek `lockf` kilidiyle başlatma engellendi, serbest
  kalınca açıldı. Ters yönde Python kilidini tutarken `lockf` 75 döndü. Çalışırken yedek ön koşulu reddedildi.
- **RB-01 ve RB-06.** Aynı oyuncu önce ve sonra CH1'de harita 41'e girdi, yürüdü, çıktı.
  18:57 ve 19:00 kapanışlarında SQL'e geçen konumlar sonraki `ENTERGAME` ile eşleşti.
  Son girişte `users_local=1`, çıkışta 0. Yeniden başlatma öncesi ve sonrasında envanterde 81 satır,
  aynı kimlik ve adetler, iki konum değişimi (0→15, 5→24). Kullanıcı son konumu, eşyaları ve değişmeyen
  Yang'ı doğruladı. SQL'de seviye ve Yang aynı. 44 SQL ölçümünde `save_*_err` toplamı 0.
  Son kapanışta `save_player_ok=1`, `save_item_ok=2`, db yazım onayı var. Soğuk girişte
  [PLAYER_LOAD](../../server-src/src/db/ClientManagerPlayer.cpp#L366) yalnız PID kaydeder.
  Yang kontrolü client ve SQL ile yapıldı. Önbellek yolundaki satır 276 ayrıca doğrulanmadı.
- **Diğer gözlemler.** Hareket uyarıları A-65, eski sürümde istemci ekran görüntüsü hatası A-66.
  Açılışta FreeBSD yavaş TSC kalibrasyonuna geçti. A-56 ile nedensel bağlantı doğrulanmadı.
  4 GiB, 4 vCPU, CH1 ve CH99 ile tek oyuncuda 1408 MiB boş, her iki açılışta swap sayaçları 0.
  2 GiB denenmedi. Son duruşun ardından `shutdown -p now`, VirtualBox `poweroff`, 4096 MiB.
## Son kabul ve kapanış (RB-34)

**A-58 ve A-61 servis kapsamı geçti.** Son test turunda oyun veya işletim kodu değişmedi.
Yerel 33/33. Altı süreçten her biri ayrı ayrı eksik gösterildiğinde durum, ikinci başlatma ve yedek
ön koşulu reddedildi. Kayıt değişmedi ve yeni çocuk açılmadı.

- FreeBSD'de kurulu altı dosya karşılaştırıldı. İlk karşılaştırma `channels.py` için yalnız yerel tarafta
  satır sonlarını dönüştürmüştü. Her iki kopya 495 bayt, aynı 18 CRLF ve aynı SHA-256 değerindeydi.
  Testte log yolundaki eğik çizgiyle çakışan `sed` ayracı düzeltildikten sonra tam test tekrarlandı.
- `test-m2dev-pids.sh --installed` sonucu `RESULT: PASS`. İki yabancı PID ve bir ölü PID oyuna ait
  sayılmadı. Kısmi küme yedeği engelledi. 40 saniyelik test çekirdeği TERM'i dikkate almayınca gerçek
  rc 30 saniye sonunda hata verdi. Test db süreci hayattaydı, başlatıcı çağrılmadı. Çekirdek kendisi
  çıkınca duruş yalnız test db sürecini kapattı. Bozuk JSON ile durum, tam duruş ve restart reddedildi.
  Gerçek oyunun altı PID'si ve PID dosyasının özeti değişmedi.
- Kurulu yedek betiğinde değişen koşul aynen alınıp gerçek `lockf` ve `service` ile çalıştırıldı.
  Oyun çalışırken `consistent` engellendi. Tam duruşta başarılı oldu ve koşul geçildikten sonra da
  başlatma kilidi tutuluyordu. Kapsam bitince kilit serbest kaldı. `hot` iki durumda da kilit almadı.
  Gerçek oyun kapanışında 19:10:31 yazım onayı görüldü. Son VM durumu `poweroff`, RAM 4096 MiB.
- [Etki seçimi](../engineering/change-impact.md#7-regresyon-ailesi-seçimi) gereği RB-02 bu değişikliğin
  kabulünden çıkarıldı. Karakter oluşturma ve hesap yuvası bağlama yolu değişmedi. RB-01 ve RB-06'nın
  gerçek giriş, konum, eşya ve Yang kanıtları yukarıda. Veritabanı dökümü, şifreleme ve geri yükleme
  değişmediğinden yeni arşiv üretilmedi, veri geri yüklenmedi. Bu işlemlerin kendi [üretim kontrolleri](../production-checklist.md)
  açık kalır. Yük ve A-52 kesinti kurtarması, son gözlem ile sinyal arasındaki PID değişimi bu kabulün dışında.
