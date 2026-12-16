# A-67 — Ret sonrası asıl eşyanın yeniden yüklenmesi

- **Tarih** 2026-12-16
- **Alan** game, db, ortak paketler
- **Durum** Aktif
- **PR / commit** [PR #50](https://github.com/heyomert/metin2-development/pull/50), `cb5e3f712`
- **Taban** `79f988fa8`, A-60 ile birlikte

## Kanıt ve etki analizi
A-60'taki engel db süreci boyunca çekirdek ve eşya numarasına göre karar veriyordu.
Gerçek game kayıt ve silme gövdeleri ile db dağıtım dallarını kullanan yerel deneyde, ret öncesi
kuyruğa giren yazımlar için 0/0, aynı çekirdekte modellenen meşru yeniden yüklemede de 0/0,
aynı çekirdeğin başka bağlantısında 0/0, ilgisiz çekirdekte 1/1 işlendi (SAVE/DESTROY).
Gerçek oyuncuda veri kaybı gözlenmedi.

Yüksek risk. Kullanıcı 16 Aralık'ta yalnız db'nin doğruladığı yüklemeyi yetkilendiren çözümü ve
VM'de yalnız derleme ve otomatik testi onayladı. Ret engeli bağlantı yenilenince ya da belli bir
süre geçince kaldırılamaz. Önceden kuyruğa giren istekler sonradan geçerli olmamalı.
Oyun istemcisinden yetki alınmaz. Karakterin yükleme satırları hem SQL hem önbellekten gelebilir.
Depo ve mağaza deposu hesap bazlıdır. Yeni dağıtılan ödül satırları yüklenmiş eski eşya sayılmaz.

- Etkilenen sınır, db → game yükleme ve game → db yazımdır. Normal yükleme, istemci, quest, proto,
  SQL şeması ve diskteki veriler değişmemeli. Sadece engelli satır içeren cevaplarda ek veri taşınabilir.
- Kayıt izni eşya, çekirdek, açılış kimliği ve yükleme nesli ile sınırlanmalı. Kullanılan alanlar
  sabit genişlikte olmalı. Yanlış uzunlukta, taşmada, bağlam yokluğunda izin verme.
- Sıradan yüklemeye yeni SQL veya oyuncu başına sürekli iş ekleme. Ret yoksa yeni satır taraması yapma.
  Doğrulamada eski yazım, yeni yükleme, tekrar yükleme, başka çekirdek ve eski izin, boş veri, yanlış
  sahip, istem dışı tekrar ve sayaç sınırı kontrol edilecek. Loglarda ret ve geçersiz yüklemeyi ayır.
- Tam servis duruşu ve aynı sürüm game/db çifti gerekir. Geri dönüşte aynı sırayla eski çifti kur.
  Veritabanı kesintisi ve db belleğinin kaybı A-52 kapsamındadır. Tek başına db'yi yeniden başlatma.

## Karar ve uygulama

- `db/ItemWriteFence.h` her reddedilen kimlik için çekirdekleri ayrı tutar. Ret süresizdir ve db
  belleğindedir. Süre aşımı, yeni bağlantı veya CREATE tekrarının yazma izni verme yetkisi yoktur.
  İzin üretimi yalnız db'nin yükleme yanıtında yapılır. İzin numarası bir sıra sayacıdır, kimlik
  doğrulama sırrı değildir. Güven sınırı mevcut game↔db bağlantısıdır.
- `db/ClientManagerPlayer.cpp::SendItemLoad` SQL ve önbellek sonuçları için aynı kararı verir.
  `db/ClientManager.cpp::RESULT_SAFEBOX_LOAD` hesap eşleşmesini ödül işleminden önce kontrol eder.
  Yalnız sorgudan gelen ilk satırlar kanıttır. Sonradan eklenen ödüller yetki alamaz.
- Sahiplerin tamamı yükleme sahibine uymalı. Kimlik, adet ve vnum sıfır olamaz. Pencere yükleme
  türüyle uyumlu olmalı. Ret yoksa ek tarama yok. Ret varsa sahip ve satır kontrolü bellekte yapılır.
  Yeni SQL yok. Ret kaydı sayısı ve bir kimliği reddeden çekirdek sayısı izlenmeli.
- Normal yanıt biçimi korunur. Yetkili satır varsa `DG::*_LOAD_GRANTED` yanıtında satırlardan sonra
  her satır için 32 bit izin bulunur. Sıfır, özel izin olmadığı anlamına gelir. Sayaç son değerden
  sonra eski numaraya dönmez. `common/item_load_grants.h` hizasız okumayı ve depo boyutunu,
  `game/input_db.cpp` karakter, hesap ve paket uzunluğunu denetler.
- `game/char.cpp` ve `game/input_db.cpp` izni ilgili mevcut eşyaya aktarır. `game/item_manager.cpp`
  SAVE ve her iki DESTROY yolunda başlıkta taşır. db kimlik, çekirdek, açılış kimliği ve güncel izni
  karşılaştırır. İzin yeniden yüklemede, başka çekirdeğe geçişte ve kabul edilen silmede sona erer.
  Eşya nesnesi yeniden kullanıldığında izin sıfırlanır. Başka çekirdeğin normal işlemleri korunur.
- `ITEM_ID_CREATE_REFUSED` satırında eksik veya eski izin ile ilk oluşturma reddi ayrılır.
  Beklenmeyen artışta çekirdek ve kimlik bazında kayıtları karşılaştır. Engel elle kaldırılmaz.

## 16 Aralık doğrulaması

- Önceki çözümde silme sonrası tekrar yazım, diğer çekirdeğe geçiş ve iki reddedilmiş çekirdek
  senaryoları başarısız oldu. İzin tek güncel yüklemeye bağlandı. Başka sahibin satırını da içeren
  yanıtın geçerli izni bozduğu test de önce başarısız oldu. A-17 ile aynı şekilde önce tüm sahipler
  kontrol edilince geçti.
- [RB-32](../engineering/regression-baseline.md#rb-32-eşya-kimliği-reddinden-sonraki-kayıtlar-a-60)
  Windows MSVC x64 ve FreeBSD 15.1 amd64 üzerinde **79/79**. Aynı bağımsız test FreeBSD'de
  AddressSanitizer ve UndefinedBehaviorSanitizer ile **79/79**. Test üreticisi gerçek eşya ve depo
  yapılarını, paket yazma ve ret kararlarını, depo yanıtını ve boyut denetimini kaynaktan alır.
  Bağlantı, oyun dünyası ve SQL yerine test nesneleri kullanılır. Bu test gerçek servis testi değildir.
- FreeBSD'de kimlik dağıtımı 252/252, GD çerçevesi 39/39, oyuncu yükleme 30/30.
  `check-gd-frames.py` 79 gönderici başlığı, 80 kural, 80 db dalı ve sıfır bulgu bildirdi.
- FreeBSD CMake Release x86-64 game ve db derlendi. 1448 kaynak girdisi doğrulandı.
  Kaynak listesi SHA-256 `77b2c2111f3c9ae6563b7621f95526d3258ecab633453dd73c8b523bbec0f5b5`.
  game `9211c68f2b38`, db `3b63b9bed8de` (SHA-256 başlangıçları). Derleme tabanı
  `79f988fa8`, `dirty=1`, geçici dizin `/var/tmp/a60-79f988fa8-1915`. Standart `test-vm` kurulumu için temiz sürüm derlenmeli.
- Çalışan oyun dosyaları değiştirilmedi, oyuncu verisine müdahale edilmedi. Dış bağlantı sıfırdı.
  Servis normal durdu. Saat 04:08:26'da db kapanışta tüm yazımları onayladı. VM kapalı, 4 GiB ve 4 vCPU.
- Gerçek oyuncu oturumu, SQL kalıcılığı, yük altında gecikmiş veya mükerrer yanıtlar, eşzamanlı
  çekirdek geçişleri ve kesintide kaybolan yanıtlar doğrulanmadı. Otomatik test aşaması burada sona erdi.

## Oyun testi, 16 Aralık

Kullanıcı otomatik denetimlerden sonra mevcut VM'de oyun testine onay verdi. Test sırasında kod henüz
commit edilmemişti. Bu nedenle yalnız geliştirme VM'sinde, `--policy dev` ile yukarıdaki SHA-256 değerlerine
sahip yerel çift kuruldu. Temiz sürümle dağıtım kabulü ayrı kalır.

- Dış bağlantı yokken servis durduruldu. db yazımları 04:14:12'de onayladı.
  `m2dev-20261216T011412Z-consistent` yedeği alındı ve SHA-256 doğrulandı.
  Önceki `92a02cdba` çifti `share/bin/.prev.20261216T011426Z.2245` içinde.
  Installer, çalıştırılan dosyaların özetleri ve altı sürecin sürüm kayıtları kontrol edildi.
- CH1 core3 ilk girişinde db SQL sonucu ve game yüklemesi 91'er satırdı. Kullanıcı envanter ve
  depo adımlarını tamamlayıp çıktı. İlk db sürecinin 15 SQL ölçümünde `save_item_ok=9`,
  `save_safebox_ok=2`, `save_player_ok=1` ve ilgili hata sayaçları sıfırdı.
  Sayaçlar sürecin toplamıdır, tek bir eşyaya ait değildir. db 04:16:48'de kapanışta tüm
  yazımları onayladı. Servisin tamamı yeniden başladı, altı süreç doğrulandı.
- CH1 core3 hareketinde 04:15:44 ve 04:15:51'de başlangıç ve hedefin eşit olduğu iki
  `STATE_MOVE_ZERO_DURATION` uyarısı tekrarlandı. Önceden kayıtlı A-65 ayrı izleniyor.
- İkinci giriş aynı karaktere aitti. `ClientManagerPlayer.cpp::RESULT_ITEM_LOAD` SQL sonucunda
  91 satır ve game tarafında `ITEM_LOAD: COUNT` 91 görüldü. Kullanıcı Yang, eşyanın yeri, adedi
  ve deponun doğru olduğunu bildirdi. İlk oturumda db iki depo açılışı kaydetti. İkinci oturumda
  yalnız `SAFEBOX_ACTIVATION` görüldü. Yeniden açılan depoyu sunucu kayıtlarından doğrulayamadık.
  İkinci db sürecinde 13 ölçüm, iki eşya ve bir karakter yazımı, sıfır eşya, karakter ve depo
  yazım hatası vardı. Doğrudan SQL değişikliği yapılmadı.
- Dış oyuncu bağlantısı sıfırken servis durdu. db 04:18:49'da tüm yazımları onayladı.
  VM kapatıldı, 4 GiB ve 4 vCPU ayarları korundu. Kurulan geliştirme çifti VM'de kaldı.
- **RB-32 kısmi kabul.** Normal envanter, depo gidiş dönüşü ve servis yeniden başlatıldıktan sonra
  kalıcılık geçti. Gerçek `ITEM_ID_CREATE_REFUSED` veya `ITEM_ID_REFUSED` gözlenmedi. Bu nedenle
  özel izin yolunun kanıtı otomatik testlerle sınırlı. Mağaza deposu, gerçek ret, takas, yere bırakma
  ve çekirdekler arası geçiş oyun içinde sınanmadı. Oyuncu verisinde kimlik çakışması üretilmedi.
