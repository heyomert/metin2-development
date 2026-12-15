# VM açılışında m2dev servisinin kalkmaması: eski pids.json PID'leri (A-58)

- **Tarih:** 2026-11-30
- **Tür:** düzeltme
- **Alan:** runtime, server
- **Durum:** Taşındı → [A-58/A-61 güncel yöntem ve kabul sınırı](2026-12-15-a58-a61-servis-kabulu.md). Aşağıdaki sonuçlar ilk sürüme aittir.
- **PR / commit:** [A-58/A-61 PR kaydı](https://github.com/heyomert/metin2-development/pulls?q=is%3Apr+head%3Afix%2Fa58-stale-pids)

## Problem / hedef
2026-11-30'da test VM açıldıktan sonra oyun sunucusu çalışmıyordu; `service m2dev status` "running" diyordu, `m2dev.log` ve
`pids.json` 20 Ekim'den beri değişmemişti. Servis elle (`service m2dev start`) başlatılmak zorunda kaldı.

## Kök neden / kanıt
- VM'deki `/usr/local/etc/rc.d/m2dev` (repoda değildi) `m2dev_running`'de `pids.json`'daki her PID için yalnız `kill -0`
  yapıyordu: PID'e ait **herhangi** bir süreç yaşıyorsa sunucu "çalışıyor" sayılıyordu.
- `pids.json` son çalışmadan kalmıştı (kapanışta silinmez). Eski PID'ler 1814–1824; açılışta sshd 1791, cron 1800, dbstat 1830
  aynı aralıktan PID aldı. `m2dev_start` "already running" deyip çıktı.
- `server/stop.py` aynı listeye körlemesine SIGTERM gönderiyordu: eski bir `pids.json` ile `service m2dev stop` ilgisiz bir
  süreci (sshd, cron…) öldürebilirdi.
- T-4 (bir süreç yaşıyorsa "çalışıyor") ile aynı fonksiyon; T-4'ün süreç bazında durum sorunu bu düzeltmeyle çözülmüyor.

## Reddedilen yaklaşımlar
- Açılışta `pids.json`'ı koşulsuz silmek: `start` zaten siliyordu; sorun "çalışıyor mu" kararında, elle `status`/`stop` da
  aynı yanlış karara bakıyor.
- PID dosyasının değişim zamanını açılış zamanıyla karşılaştırmak: dolaylı; açılış dışındaki yeniden kullanımı (uzun süre kapalı
  kalan sunucu) yakalamaz.
- `pgrep` ile ada göre aramak: `pids.json`'daki süreçleri değil, aynı adlı herhangi bir süreci bulur (başka bir kurulum dizini).

## Çözüm
- Betik repoya alındı: `deploy/freebsd/rc.d/m2dev` (VM kopyasıyla birebir, üstüne düzeltme). `m2dev_live_pids`: bir PID yalnız
  `ps -o args=` çıktısının ilk sözcüğü `start.py`'nin o adla başlattığı program ise sayılır (`db` → `./db`, `auth` →
  `./game_auth`, `channelN_coreM` → `./channelN_coreM`; `server/start.py:63-117` bunları bu yollarla çalıştırır, game süreci
  adın arkasına ` (game)` ekler). `running`, `stop` beklemesi ve `status` listesi bu fonksiyonu kullanır.
- `server/stop.py`: aynı kontrol (`is_ours`); başka programa ait ya da ölü PID'e sinyal göndermez ve "skipping" yazar. Windows'ta
  davranış değişmedi (`taskkill`).

## Doğrulama
- `deploy/freebsd/test-m2dev-pids.sh` (VM'de root, geçici dizinde, sunucuya dokunmadan): sahte `./db` (sleep kopyası), ilgisiz
  bir sleep süreci ve ölü bir PID ile.
  - Eski betik + eski `stop.py`: **FAIL** — ilgisiz süreç "m2dev is running" sayıldı; `stop.py` ilgisiz süreci öldürdü.
  - Yeni dosyalar: **PASS** (6/6) — yabancı/ölü PID'ler "not running"; kendi PID'i listelendi, yabancı listelenmedi; `stop.py`
    yabancıyı bıraktı, kendininkini durdurdu, "skipping" yazdı; durdurmadan sonra "not running".
- Yeni betiğin `status`'u çalışan gerçek sunucuya karşı (salt okuma): 6 sürecin hepsi listelendi (`./db`, `./game_auth (game)`,
  `./channel1_core1..3 (game)`, `./channel99_core1 (game)`), rc=0.
- **Bekliyor:** VM'e kurulum, gerçek `service m2dev stop/start` ve eski `pids.json` ile VM yeniden açılışı.
- Kanıtlamadığı: T-4 (tek çekirdek çökse de "çalışıyor" görünür), PID'in aynı adlı başka bir kurulumun sürecine denk gelmesi
  (aynı makinede ikinci kurulum yok).
