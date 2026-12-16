# Değişiklik Etki Analizi

Bu bir MMORPG: bir değişiklik sadece dokunduğu yeri değil, bütün oyunu etkileyebilir. Amaç "çalışan kod"
değil; stabilite, performans, güvenlik ve veri bütünlüğünü koruyan değişiklik.

**Kural:** Anlamlı her değişiklikten önce bu analiz yapılır ve sonucu PR açıklamasına eklenir.
Yüksek riskli işlerde sıra: **analiz → kullanıcı onayı → kod → doğrulama (§6).**

Analizin cevapları kanıta dayanır (`yol:satır`, log, test). Bilinmeyen cevap "bilinmiyor" yazılır, tahmin edilmez.

---

## 1. Risk seviyesi

| Seviye | Örnekler | Gereken derinlik |
|---|---|---|
| **Düşük** | UI metni, yazım, görsel ayar, sadece doküman | 2–3 satır özet: ne değişti, neyi etkileyebilir |
| **Orta** | Quest mantığı, denge değerleri, UI davranışı, yeni bağımsız komut | §2'deki ilgili sorular + test planı |
| **Yüksek** | Paket/packet yapısı, DB şeması, item/yang akışı (ticaret, depo, drop, craft, mağaza), çekirdekler arası (P2P, warp), db önbelleği, auth/hesap, güvenlik, performans kritik döngüler | §2'deki **bütün** sorular + rollback planı + test planı + onay **kod yazılmadan önce** |

Emin değilsen bir üst seviyeyi seç.

---

## 2. Sorular

**Kapsam ve bağımlılık**
1. Bu değişiklik tam olarak hangi sistemi etkiliyor? (dosyalar, katmanlar: client C++ / Python UI / game / db / quest / proto / config)
2. Bu sisteme bağlı başka hangi sistemler var? (çağıranlar, paketler, quest'ler, DB tabloları, panel/log)
3. Değişiklik başka bir sistemi bozabilir mi?
4. Yeni bir bug ya da regresyon oluşturabilir mi? Hangi mevcut davranış değişiyor?

**x64 ve sayısal alanlar (A-64)**

İşaretçi, sayısal hesap, paket veya kalıcı alan değişiyorsa değeri kaynağından son kullanımına kadar izle.
Her sınırda tür, işaret, birim ve geçerli aralığı karşılaştır. Ara işlem taşıyor mu? Hatalı değer yan etki
oluşmadan reddediliyor mu? [A-64](mmorpg-modernizasyon-rehberi.md#a-64) kararını §2a'daki akış gerekçesine ekle.

**Stabilite ve yük**
5. Client crash ya da server/core crash oluşturabilir mi? (null pointer, sınır dışı erişim, beklenmeyen paket)
6. Yüksek oyuncu sayısında davranışı değişir mi? (oyuncu başına döngü, herkese yayın, harita başına iş)
7. CPU, RAM, network ya da veritabanı yükünü artırır mı? Ne kadar, hangi sıklıkla?

**Güvenlik ve ekonomi**
8. Exploit ya da güvenlik açığı oluşturabilir mi? **Client yalan söylerse ne olur?** (her kritik kontrol sunucuda)
9. Item/yang/ekonomide dupe ya da tutarsızlık oluşturabilir mi? (warp, çekirdek değişimi, ticaret, depo, db önbelleği zamanlaması)

**Veri**
10. Veritabanı migration'ı gerekiyor mu? Migration SQL'i PR'da var mı?
11. Eski oyuncu verileriyle uyumlu mu? (mevcut item'lar, karakterler, kayıtlar)
12. Geri almak gerekirse rollback yöntemi var mı? (kod geri alma + veri geri alma + yedek)

**Doğrulama ve işletim**
13. Nasıl test edilecek? (oyun içi senaryo, log kontrolü, regresyon listesi, yük)
14. Monitoring ya da log eklemek gerekiyor mu? Sorun çıkarsa nasıl fark edeceğiz?
    Game ana döngüsünde çalışan kod sağlık kaydında kendiliğinden görünür (`docs/monitoring.md`: `event_us`,
    `chr_us`, `io_us`, `hb_us`, `work_max_us`, `iter_gap_max_us`). Sağlık kaydı şu durumlarda güncellenir:
    - `main.cpp` `idle()`/`heartbeat()` değişiyor (upstream güncellemesi dahil) → ölçüm noktaları yeniden kontrol edilir
    - iş ana döngünün dışında (yeni thread, süreç, servis) → kendi sağlığı için ayrı ölçüm
    - özelliğe özel bir sayı gerekiyor → satırın sonuna yeni alan + `docs/monitoring.md` tablosu (alanlar adıyla
      okunur, `schema` sadece mevcut bir alanın anlamı/biçimi değişirse artar)
    - `PASSES_PER_SEC` değişiyor → tur bütçesi (16,7 ms) ve `tools/metrics/m2metrics.py` `STALL_GAP_US` güncellenir
15. **Bu sistem production'da bozulursa nasıl anlaşılacak, hangi kanıt kalacak, Admin Panel/agent bunu güvenle
    görebilecek mi?** Hedef sadece "çalışmıyor" bilgisi değil, nedeni hızlı ayırabilecek kanıt: yeniden başlatmada
    silinmeyen hata kaydı, sürüm kimliği, makinece okunur durum (`docs/monitoring.md` → "Telemetri sözleşmesi"). Kontrol
    gerekiyorsa sadece önceden tanımlı ve yetkili bir işlem olarak (`docs/architecture.md` → "Kontrol katmanı ilkeleri").
    Bu soru bugünkü işi büyütme gerekçesi değildir: küçük ve doğal sözleşmeler şimdi, entegrasyon ve kontrol Faz 3'te.

**Uzun vade**
16. Dokümantasyon güncellenmeli mi? (`docs/*`, worklog)
17. Uzun vadede teknik borç oluşturuyor mu? Upstream'den ayrışmayı artırıyor mu?
18. Mevcut mimari içinde yapılması gerçekten doğru mu, yoksa farklı ya da daha güvenli bir yaklaşım var mı?

### 2a. Akışı koruma, sadeleştirme veya kökten düzeltme

§1'deki risk düzeyine göre yalnız etkilenen akışı incele. Ayrı bir genel temizlik başlatma.

1. **Mevcut yolu izle.** Aktif girişten oyuncuya dönen sonuca kadar çağrıları izle. Kayıt varsa son yazıcıyı ve kalıcı
   sonucu da bul. Başarı, ret ve ilgili kesinti yollarında hangi kontrolün nerede yapıldığını kaynakla göster.
2. **Tekrarın işlevini sınayarak karar ver.** İki adım arasında veri, sahiplik veya oturum değişebilir mi? Bir adım
   kalkarsa yetki, sıralama, önbellek tutarlılığı, kalıcılık veya kurtarma nasıl korunacak? Çağrı sayısı tek başına
   gereksizlik kanıtı sağlamaz. Performans iddiasını aynı iş yükünde önce ve sonra ölçerek doğrula.
3. **Kapsamı kanıta göre seç.** Somut bir sorun ya da değişikliğin sağlayacağı bir fayda gösterilemiyorsa akışı koru. Gereksiz iş kanıtlanırsa yalnız o işi
   kaldır ve sağladığı güvencelerin korunduğunu §6 ile doğrula. Yerel bir değişiklik sorunu başka bir yazıcıya veya
   hata yoluna taşıyorsa ortak kök nedeni sorumlu katmanda çöz. Genişleyen kapsamın riskini ve onayını §1'e göre değerlendir.
4. **Şüpheli temele bağımlılık ekleme.** Kritik bir güvence belirsizse ilgili geliştirmeyi durdur, önce kanıt topla.
   Kusur doğrulanırsa §6a'ya göre kaydet. Kusuru gösteren senaryoyu ve çalışan başarı yolunu düzeltme sonrasında
   yeniden doğrulamadan bu yola bağımlı özellik ekleme. Bağımsız ve güvenli çalışmalar sürebilir.

**Örnek.** Lonca lideri değişirken `server-src/src/game/guild_manager.cpp:956–975` içinde `FindGuild` iki kez çağrılır.
Arada asenkron SQL sorgusu vardır. Yanıt gelene kadar lonca dağılabileceği için ikinci kontrol korunur.
[RB-20](regression-baseline.md) normal devri kapsar. Sorgu sürerken loncanın dağıldığını ayrıca sınamak gerekir.

---

## 3. Metin2'ye özel kontrol noktaları

Bu projenin mimarisinden gelen, sık gözden kaçan noktalar (`docs/architecture.md` → "Çalışma modeli"):

- **Çekirdek tek thread'li.** Bir döngüde yapılan yavaş iş (büyük döngü, senkron sorgu, toplu yayın) bütün çekirdeği ve o çekirdekteki herkesi yavaşlatır.
- **db oyuncu verisini önbellekte tutar** (varsayılan ~7 dk). Oyuncu verisine veritabanından doğrudan yazmak, önbellekteki kopya tarafından ezilebilir. Oyuncu verisi oyun/db yolu üzerinden değiştirilir.
- **Çekirdekler arası işlemler** (warp, P2P mesajları, kanal değişimi) zamanlama ve tekrar riskine en açık yerdir; dupe'lar genelde burada doğar.
- **Client'a güvenilmez.** Upstream client tarafı hile korumasını kaldırdı; hız, mesafe, miktar, sahiplik kontrolleri sunucuda yapılır.
- **Client ↔ server değişiklikleri birlikte dağıtılır.** Paket yapısı değişirse eski client ile yeni server (ya da tersi) uyumsuz kalır.
- **Hazır binary'lere güvenme.** Exe ve server binary'leri kaynaktan derlenir.

---

## 4. Riskli istek kuralı

Bir istek teknik olarak yapılabilir ama stabiliteye, performansa, güvenliğe ya da veri bütünlüğüne zarar verme ihtimali
yüksekse agent kodlamaya başlamaz. Önce şunları sunar: riskler (kanıtla), alternatifler, önerisi. Karar kullanıcınındır.

---

## 5. Kaynak sırası

1. Bu projenin kodu ve verisi (asıl kanıt).
2. Upstream geçmişi, issue'ları, belgeleri.
3. Bilgisayardaki diğer Metin2 kaynakları (destekleyici).
4. Topluluk/forumlar: sadece araştırma. Bulunan çözüm bu projenin koduyla karşılaştırılmadan uygulanmaz.

Kararı etkileyen dil, kütüphane veya servis davranışını kullanılan sürümün resmî belgesinden kontrol et.
Benzer MMORPG uygulamasından yararlanıyorsan kaynak sürümünü ve burada geçerli olan varsayımları belirt.
[Modernizasyon rehberi](mmorpg-modernizasyon-rehberi.md) §8'de örnek araştırma kaydı var.

Genel Metin2 bilgisi kanıt değildir.

---

## 6. Doğrulama (değişiklikten sonra)

§2 değişiklikten **önce** düşündürür; bu bölüm değişiklik yapıldıktan **sonra** uygulanır. Derinlik §1'e göre: **Düşük**'te
bir cümle ("neyi kontrol ettim") yeter; **Orta**'da ilgili maddeler; **Yüksek**'te hepsi.

1. **Kendi çözümünü çürütmeye çalış.** Değişikliği kendin red-team et: yan etki, yeni hata yolu, davranış değişikliği, yanlış
   varsayım. Şu soruyu cevapla: "Bu değişiklik hangi durumda yanlış sonuç üretir ya da bir hatayı başarı gibi gösterir?"
   Kanıt çözümle çelişirse mevcut yaklaşımı savunma; daralt, tasarımı değiştir ya da geri çek. Commit'lenmemiş kendi
   değişikliğini geri almak serbesttir; commit'lenmiş ya da push'lanmış bir şeyi geri almak `AGENTS.md`'deki "Önce sor"a tabidir.
2. **Test hatası ile ürün hatasını ayır.** Bir test ya da reproducer başarısızsa veya tekrarlarda farklı sonuç veriyorsa, sonucu
   doğrudan ürüne yükleme. Önce testin kendisini doğrula: ölçüm sırası, fixture/harness, eşzamanlılık, ortam. Sonra aynı
   senaryoyu yeniden üret. Ürüne bağlamadan önce mümkünse aynı senaryoyu eski sürümde de koş; orada da oluyorsa sebep yeni
   değişiklik değildir.
3. **Hata yolunu düzeltirken başarı yolunu koruduğunu kanıtla.** Yüksek riskte, mümkün olan her yerde aynı ya da eşdeğer
   senaryoyu değişiklik öncesi ve sonrası koş. Etkilenmemesi gereken doğru davranışın (başarılı işlem, dönen alanlar, sıra,
   performans) aynı kaldığını göster. Hedef yalnız yeni testin PASS olması değildir.
4. **PASS tek başına yeterli değildir.** Her test için neyi kanıtladığını, neyi kanıtlamadığını ve kalan bilinmeyenleri yaz.
   Testin hedeflediği durumu gerçekten oluşturduğunu kontrol et (taşma testi taşma üretti mi, hata enjeksiyonu hatayı
   tetikledi mi). Yeni davranış baseline'dan farklıysa farkın beklenen ve gerekçeli olduğunu kanıtla; açıklanamayan fark
   varken işi bitmiş sayma.

**Örnek (PR #22, AsyncSQL 2a):**
- Red-team ikinci bir boşluk buldu: satırları okunamayan SELECT "uygulandı" görünüyordu.
- Bir sıra değişikliğinin yan etkisi görüldü ve değişiklik daraltıldı.
- Bir çökme testin kendi hatasıydı; ~1 sn'lik takılma yeni koda değil, işletim sisteminin RST sınırına aitti. Eski sürümde de
  aynı ölçüldü.
- Başarılı ifadelerin sonuçları eski kütüphaneyle bayt bayt karşılaştırıldı. Eşli A/B ölçümü, bir struct alanının üretici
  maliyetini yakaladı.
- Bir taşma testi ilk denemede PASS verdi ama taşma üretmemişti.

### 6a. İş sırasında çıkan yeni bulgu

Test, red-team ya da VM kabulü sırasında asıl işin dışında bir sorun bulunursa:

1. **Hemen kaydet.** `docs/roadmap.md` → "Açık konular"a yeni ID: ne, kanıt (`yol:satır`, log, komut çıktısı), önem, kanıt
   durumu (Kanıtlı / Kısmen / Doğrulanmadı). Hangi işte bulunduğunu ve ilişkili maddeleri ID ile yaz (ör. "A-51 kabulünde
   bulundu; T-4 ile aynı fonksiyon"). Kanıtsız şüphe de kaydedilir ama `Doğrulanmadı` olarak.
2. **Sınıflandır:**
   - **Aynı kök neden ya da mevcut düzeltmenin doğruluğunu bozuyor:** mevcut işin kapsamına girer; düzeltilmeden iş bitmiş
     sayılmaz.
   - **Bağımsız, Kritik/Yüksek** (veri kaybı, dupe, item/yang, güvenlik, sunucunun kalkmaması/çökmesi): sıranın önüne
     alınır, ayrı PR. Mevcut iş güvenli bir noktada bitirilir ya da durdurulur; geçici işletim kuralı gerekiyorsa
     (ör. "db tek başına yeniden başlatılmaz") hemen `status.md`'ye ve ilgili dokümana yazılır.
   - **Orta/Düşük/kozmetik:** kayıt + sıra; asıl işi durdurmaz.
3. **Kullanıcıya bildir.** `status.md` "Sıradaki" ve "Senden bekleyen kararlar" güncellenir; sıra değişikliği kullanıcıya
   söylenir.
4. **Kapanış.** Bulgu yalnız şu iki yoldan biriyle kapanır: (a) düzeltme + önce/sonra test kanıtı (§6), (b) kullanıcının açık
   "kabul edilen risk" ya da "ertele" kararı, gerekçesi ve yeniden bakılacak koşuluyla. Sessizce silinmez, unutulmaz;
   kapanan madde ✅ ile işaretlenir ve PR/worklog'a bağlanır.
5. **Önleme.** Bulgunun benzerini erken yakalayacak bir sinyal varsa (log, sayaç, regresyon senaryosu, kontrol betiği) yazılır:
   hemen eklenir ya da Faz 3.7'ye gereksinim olarak not edilir.

**Örnek:** A-50 (framing) düzeltilirken A-51 (item ID tekrar dağıtımı) ve A-52 (kesintide kayıp yazım) bulundu; A-51
Kritik/Yüksek olduğu için sıranın önüne alındı, A-52 için geçici işletim kuralı yazıldı. A-51 kabulünde A-58 (servis
açılışta kalkmıyor, önce) ve A-59 (kozmetik log, sırada) bulundu.

---

## 7. Regresyon ailesi seçimi

Gerçek client senaryoları `docs/engineering/regression-baseline.md`'de (RB-01…RB-34). Her PR'da hepsi koşulmaz: değişikliğin
dokunduğu **garantiler** belirlenir ve yalnız ilgili aile zorunlu olur. Aile seçilmezse PR'da `Etkilenmiyor — <neden>` yazılır.

| Değişiklik türü (örnek) | Etkilenebilecek garanti | Zorunlu senaryolar |
|---|---|---|
| Ticaret, offline shop / pazar, NPC mağazası, depo | item sahipliği, yang korunumu, çift/kayıp item, tekrar giriş kalıcılığı, kesintide davranış | RB-04, RB-05, RB-06, RB-12 (+ RB-07 DB'ye yeni yazma ekliyorsa) |
| Uzaktan NPC / yeni item veya yang işlemi | sunucu tarafı doğrulama, sahiplik, kayıt | RB-04 ya da RB-05 (hangisi aynı yolu kullanıyorsa), RB-06, RB-09/RB-10 |
| Teleport / warp, dungeon / instance | çekirdek-harita geçişi, yeniden bağlanma, tekrar giriş, yeniden başlatma, durum kalıcılığı | RB-01, RB-06, RB-11, RB-13 |
| Karakter / hesap | sahiplik, `player_index`, oluşturma/yükleme/silme, yükleme sonuçlarının karaktere bağlanması, başarısız silmede durumun korunması | RB-01, RB-02, RB-03, RB-06, RB-11, RB-19, RB-25 (silme) |
| Karakter adı (isim değiştirme, ad kontrolü) | ad tutarlılığı (liste/oyun/DB), item ve bekleme süresinin yalnız başarıda tüketilmesi, zorunlu yeniden adlandırmada yalnız gerçek yazımda başarı | RB-01, RB-06, RB-15, RB-22 |
| Lonca kurma / üyelik | ücretin yalnız gerçek loncada alınması, yetim `guild_member`/`guild_grade`/işaret yuvası yok, lider üyeliği | RB-01, RB-06, RB-10, RB-16, RB-18 |
| Lonca liderliği devri / lonca yetkisi | devrin bir kez uygulanması, item'ın bir kez tüketilmesi, çekirdekler arası lider/derece tutarlılığı, lonca verisinin korunması | RB-01, RB-06, RB-16, RB-20 |
| db açılış okumaları (lonca ve diğer zorunlu tablolar) / lonca kasası | açılış okuması başarısızken ana döngüye yanlış durumla girilmemesi, tekrar sonrası gerçek durumun yüklenmesi, lonca gelirinin kasaya eklenmesi, var olan loncanın sıfırlanmaması | RB-01, RB-06, RB-27 |
| İmparatorluk seçimi/değiştirme / hesap düzeyi durum | hesaptaki loncalı karakterin değişimi engellemesi, DB hatasında fail-closed, yang/item/bekleme süresinin yalnız başarıda alınması, imparatorluğun yalnız DB commit'iyle oturuma geçmesi, karakterli hesapta yeniden seçim olmaması | RB-01, RB-06, RB-21, RB-26 (seçim) |
| Lonca savaşı bahsi / quest metni (`translate*.lua`) | bahis ve iade yang korunumu, açılışta bahis listesi okunmadan rezervasyonun kapatılmaması, açılışta iki rezervasyon listesi okunmadan hiçbir rezervasyonun işlenmemesi, quest'in her dilde çökmeden çalışması | RB-06, RB-10, RB-17, RB-28, RB-29 + dil dosyası yer tutucu kontrolü |
| Ekonomi / item (drop, craft, kullanım) | kayıt, çift/kayıp, kalıcılık | RB-06, RB-09, RB-10 (+ ticaret/depo yolu değiştiyse RB-04/RB-05) |
| SQL katmanı / db önbelleği / AsyncSQL | kesinti ve yeniden bağlanma, sıra (FIFO), kapanış, log güvenliği, başarısız yazımda önbelleğin bırakılmaması | RB-03, RB-07…RB-14, RB-23, RB-24 (quest yazımı) + `tools/sql-reliability` (S1–S12, sqlprobe), `tools/db-cache` |
| Eşya kimliği reddi ve yeniden yükleme | Reddedilen nesnenin eski yazımları engellenir. Asıl eşya yalnız db doğrulamasıyla aynı çekirdekte kaydedilebilir. Depo, mağaza deposu ve çekirdek değişimini kontrol et. | RB-32 + RB-01 |
| game↔db bağlantısı / paket çerçeveleme / item ID aralığı | db kesintisi ve yeniden bağlanmada akış bütünlüğü (her çekirdeğin `SETUP`'ı işlenir, çöp çerçeve işlenmez), kesinti sırasında kaybolan yazımların bilinen sınıfı, aralıkların tekrar dağıtılmaması | RB-30 (kontrollü db kesintisi; desync görülünce db hemen durdurulur) + RB-01 |
| x64 uyumluluğu veya sayısal alan (A-64) | Adres, hesap, paket ve kayıtta değer korunur. Geçersiz girdi kısmi etki oluşturmaz. | [RB-33](regression-baseline.md#rb-33) ilgili sınırlar ve değişen akışın kendi senaryoları |
| Servis başlatma/duruş, PID doğrulama ve tutarlı yedek ön koşulu | Eksik süreç, yanlış sinyal, kapanış sırası ve başlatma ile yedeğin çakışması | RB-34. Oyun açılışı ve kapanışı etkileniyorsa RB-01 ve RB-06. Döküm veya geri yükleme değişiyorsa ayrıca [yedek testi](../backup.md). |
| Log / telemetri | gizlilik, defter tutarlılığı | RB-14 |

Seçim gerekçesi etki analizine yazılır ("hangi garanti, neden bu senaryolar"). Yeni bir garanti ortaya çıkarsa senaryo
`regression-baseline.md`'ye eklenir; tek bir koşudan gelen sayılar eşik olarak yazılmaz.

---

## PR'a eklenecek kısa biçim

Amaç formu doldurmak değil, **bilinmeyenleri görünür kılmak.** Analiz yapılmadan doldurulmuş form, hiç doldurulmamış formdan daha kötüdür.

**Ne kadar doldurulur (risk seviyesine göre, §1):**
- **Düşük:** sadece ilk satır (`Risk: Düşük`) ve 1–3 satır özet. Alanların hepsini doldurma.
- **Orta:** ilgili alanları doldur; ilgisizleri tek satırda `Etkilenmiyor — <neden>` yap.
- **Yüksek:** bütün alanlar.
- **Doğrulama alanları (§6):** `Başarı yolu önce/sonra` yüksek riskte zorunludur. `Kanıtlamadığı / kalan bilinmeyen` orta ve
  yüksek riskte zorunludur.
- **Regresyon ailesi (§7):** orta ve yüksek riskte zorunludur (seçilen senaryolar ya da `Etkilenmiyor — <neden>`).

**Her alan şu üç cevaptan biri olmalı. Boş bırakılmaz, tahminle doldurulmaz:**
1. **Kanıtlı cevap:** kısa cevap + kanıt (`yol:satır`, log satırı, test sonucu).
2. **`Etkilenmiyor — <neden>`:** neden zorunlu. Tek başına "yok" ya da "N/A" geçersiz, çünkü "düşünüldü mü, atlandı mı" anlaşılmaz.
3. **`Bilinmiyor — <neyi kontrol ettim; nasıl öğrenilir>`.** "Sorun olmaz" gibi kanıtsız bir cümle yazmaktan her zaman iyidir.

**`Bilinmiyor` kuralı:** Yüksek riskli işte `Akış`, `Regresyon`, `Crash`, `Yük`, `Güvenlik`, `Ekonomi/dupe`, `Migration/uyum`, `Rollback` ya da
`Test` alanlarından biri `Bilinmiyor` ise önce araştır; araştırmayla kapanmıyorsa kullanıcıya sor. **`Bilinmiyor` ile koda geçme.**
Düşük/Orta riskte kritik güvenceyi etkilemeyen bilinmeyenler PR'da açıkça kalabilir (§2a).

```text
Etki analizi — Risk: Düşük | Orta | Yüksek
Etkilenen: …            Bağlı sistemler: …
Akış (§2a): mevcut yol ve güvence → koru / sadeleştir / kökten düzelt → gerekçe ve kanıt
Regresyon riski: …      Crash riski: …
Yük (CPU/RAM/ağ/DB): …  Güvenlik/exploit: …
Ekonomi/dupe: …         Migration: … / Eski veriyle uyum: …
Rollback: …             Test: …
Monitoring/log: …       Panel/agent teşhisi: …
Doküman: …              Teknik borç: …
Alternatif değerlendirildi mi: …
Başarı yolu önce/sonra: …   Kanıtlamadığı / kalan bilinmeyen: …
Regresyon ailesi (§7): …
```

**Örnek** (PR #5, P2P firewall; üç cevap biçimi de görünüyor; §6 alanlarından önce yazıldı):

```text
Etki analizi — Risk: Yüksek
Etkilenen: runtime ağ, P2P portları 12000–12999 (deploy/freebsd/pf.conf); oyun/db kodu değişmedi
Bağlı sistemler: çekirdekler arası mesajlar (input_p2p.cpp), transfer/notice
Regresyon riski: P2P bozulabilirdi → yeniden başlatmada 4 çekirdek arası tam mesh kuruldu, /transfer log'dan doğrulandı
Crash riski: Etkilenmiyor — kod değişmedi, sadece paket filtresi
Yük (CPU/RAM/ağ/DB): Bilinmiyor — gelen her paket tek kurala karşı değerlendirilir; yük altında ölçülmedi (Faz 2 yük testi). Kullanıcı bilerek onayladı
Güvenlik/exploit: K-1 kapandı (VM); kodda kimlik doğrulaması hâlâ yok → production'da kural zorunlu
Ekonomi/dupe: Etkilenmiyor — item/yang akışına dokunulmadı
Migration: Gerekmiyor / Eski veriyle uyum: Etkilenmiyor — veri değişmedi
Rollback: `pfctl -d` (anında); kural dosyası repoda
Test: dışarıdan TCP ölçümü, VM yeniden başlatma, iki client'lı oyun testi
Monitoring/log: `pfctl -vsr` sayacı; Bilinmiyor — engellenen denemelerin log'a yazılması değerlendirilmedi (roadmap 1.5)
Panel: Etkilenmiyor — panel henüz yok (Faz 3); engellenen deneme sayısı ileride aday sinyal
Doküman: güncellendi (production-checklist, worklog, architecture)   Teknik borç: kural production'da ayrıca kurulmalı
Alternatif değerlendirildi mi: evet — iç IP'ye bağlama reddedildi (db public IP'yi dağıtıyor)
```
