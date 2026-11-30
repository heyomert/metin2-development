# Item ID blokları için kalıcı defter (A-51) ve VM kabulü

- **Tarih:** 2026-10-20 / 2026-11-30
- **Tür:** düzeltme / karar
- **Alan:** server-src, db, runtime
- **Durum:** Aktif
- **PR / commit:** [PR #48](https://github.com/heyomert/metin2-development/pull/48) (kod head `92a02cdba`)

## Problem / hedef
Game çekirdekleri item ID'lerini db'nin BOOT'ta verdiği 10M'lik bloklardan (ana + yedek) yerel olarak üretiyor. Blokların kime
ait olduğu yalnız db belleğindeydi:
- yeniden açılan db listeyi `MAX(id)`'den kurup çalışan çekirdeklerin bloklarını boş sayıyordu (RB-30 logu);
- kapanan peer bloğunu geri veriyordu (`Peer::OnClose` → `UpdateRange`), game süreci aynı bloğu kullanmaya devam ederken;
- çakışma kontrolü ölüydü: `CheckItemIDRangeCollision` çakışmada `false` dönüyor, `for_each_peer` functor'ı değerle alıp sonucu
  kullanılmıyordu;
- db yeniden başladıktan sonra yedek aralık isteği sıfır dönüyordu;
- BOOT süreç başına bir kez gönderiliyordu; cevabı kaybolan çekirdek açılışta takılı kalıyordu;
- aynı ID ile gelen ikinci `ITEM_SAVE` db önbelleğinde kaydı sessizce yeni sahibe taşıyordu (`PutItemCache`);
- db'nin kendi ödül aralığı (`ITEM_ID_RANGE` 2.000.000.000–2.100.000.000) blok 199 ile kesişiyordu (eski kod blok 199'u verirdi).

## Çözüm (PR #48)
- `player.item_id_range` (InnoDB): db'den çıkan her blok. Sahip = public IP + istemci dinleme portu (game bu portu db'ye
  bağlanmadan önce bağlar, bir makinede kimlik başına tek canlı süreç). Süreç = açılışta rastgele boot nonce.
- Kurallar `db/ItemIDLedger.h`'de (saf, testli): blok yazılmadan verilmez; başka kimliğe verilmez; bağlantı kapanınca geri
  alınmaz; dolan blok USED olur. Yeniden açılan çekirdek kendi bloklarından, MySQL **ve db önbelleğindeki** en yüksek ID'nin
  üstünden devam eder.
- BOOT kimlik + nonce taşır, cevap işlenene kadar yeniden gönderilir. SETUP nonce + elde tutulan aralıkları taşır; defterle
  eşleştirilir (db yeniden başladıktan sonra blokları öğrenmesinin tek yolu), kaybolan yedek aralık istekleri uzlaştırılır,
  başka kimliğe ait blok iddiası bağlantıyı kapatır.
- Bir kimlikle tek canlı bağlantı: aynı sürecin yeni bağlantısı ya da 15 sn sessiz bağlantı fenced olur; başka canlı süreç
  reddedilir.
- Yeni ID'li item'ın ilk kaydı `GD::ITEM_CREATE`: yalnız gönderenin bloğunda ve db'nin tutmadığı bir ID için kabul (bellekte,
  item yolunda SQL yok). Reddedilen ID için game'e `DG::ITEM_ID_REFUSED`; game o item'ı süreç ömrü boyunca kaydetmez ve silmez.
- db açılışta defteri `StartupSelect` kurallarıyla okur; tablo yoksa ya da satır geçersizse başlamaz. 40 boş bloğun altında uyarı.
- Migration: `server/sql/migrations/2026-10-20-a51-item-id-range.sql` (yalnız yeni tablo). game+db çift olarak kurulur (A-50
  çerçeve kuralları karışık çifti reddeder).

## Reddedilen yaklaşımlar
- Yalnız ters boolean + functor düzeltmesi: db yeniden başlamasını ve peer kapanışını çözmez.
- Yalnız SETUP'ta aralık bildirimi (kalıcı kayıt yok): db açılırken sahibi henüz bağlanmamış bloğu başka bir BOOT alabilir.
- Yalnız ileri giden sayaç: ~200 çekirdek açılışında kapasite biter.
- Zamanla sona eren kira: kesintide süre dolup blok başkasına verilirse tam önlenen çakışma olur.
- Blok karantinası: aynı kimliğin yeni süreci eski sürecin bloğundan, kaydedilen en yüksek ID'nin üstünden devam ettiği için
  gereksiz.
- 64-bit ID / her item için merkezi ID: şema + protokol + client değişikliği ya da item başına gidiş-dönüş.

## Doğrulama
- Birim: `tools/db/test-item-id-ledger.cpp` 252/252; mutasyon 19/19; çerçeve testi 39/39; `check-gd-frames.py` 0 bulgu;
  15 regresyon programı geçti.
- **VM kabulü 2026-11-30 (RB-31), exact `92a02cdba` (db `7b65fb9d…`, game `59425207…`): PASS.**
  - migration yalnız tabloyu ekledi (izlenen veri aynı); installer rollback provası kopyada geçti;
  - boş defterle açılış: 4 çekirdek, 8 satır, ayrık bloklar; SETUP deftere yazmadı;
  - GM `/item 27001`: `ITEM_CREATE` kabul edildi, ID 50000251 (core3 bloğunun başlangıcı), MySQL'e yazıldı;
  - **item henüz MySQL'de değilken core3 tek başına yeniden açıldı:** aynı bloklar, başlangıç **50000252** (önbellek dahil),
    yeni blok yok;
  - **db tek başına yeniden açıldı:** 8 blok okundu, çekirdekler yalnız SETUP ile döndü, deftere yazım yok, oyun süreçleri
    aynı, syserr boş;
  - db yeniden açıldıktan sonra core2 tek başına yeniden açıldı: yalnız kendi bloğundan devam etti;
  - satır düzeyinde karşılaştırma (kurulum anındaki tutarlı yedek, anahtar stdin ile, diske yazılmadan): admin dışında hiçbir
    satır değişmedi; admin farkları oturumdaki işlemlerden (soketler, slot değişikliği, yere atılan Fire Arrow, konum/süre).
    Test item'ı silindi.
- Kanıtlamadığı: yedek aralık isteği (blok dolmadı), iki makinede aynı PUBLIC_IP, `ITEM_ID_REFUSED` yolu (çakışma
  oluşturulmadı), yük altında davranış, production.

## Bir dahaki sefere tuzaklar
- Silinen bir test item'ının ID'si yeniden verilebilir (yalnız log tablolarında tekrar; item tablosunda çakışma yok).
- db'nin SETUP sonrası kendi peer kaydı için yazdığı `ItemIDRange: SET … start` satırı ID'si ilk açılışta blok başını gösterir;
  oyunun kullandığı değer çekirdek logundadır (A-59, kozmetik).
- VM açılışında servis kalkmayabilir: rc betiği eski `pids.json` PID'lerinin yaşayıp yaşamadığına bakıyor, sürecin ne olduğuna
  bakmıyor (A-58). Açılıştan sonra `service m2dev status`'u kontrol et.
- Worktree tam checkout ~2,6 GB (client asset'leri); yalnız doküman ya da sunucu kodu için sparse checkout yeter.
