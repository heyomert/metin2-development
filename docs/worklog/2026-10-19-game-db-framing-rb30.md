# db kesintisinden sonra game→db paket akışı bozuluyor (RB-30, A-27 A1 BEFORE sırasında bulundu; P0)

- **Tarih:** 2026-10-19
- **Tür:** karar / keşif (kod değişikliği yok)
- **Alan:** server-src (game ↔ db bağlantısı), runtime
- **Durum:** Aktif — **P0 / KRİTİK, düzeltme tasarımı onay bekliyor**; RB-30 BEFORE **durduruldu** (PASS değil)
- **PR / commit:** bu docs PR'ı (yalnız doküman); test edilen binary `25015f9b02ac` (= `main` sunucu kodu)

## Problem / hedef
A-27 A1 için RB-30 BEFORE: db kapalıyken lonca savaşı bahsi yapan oyuncunun yangı, bahis kaydı ve iade kaydı ayrı ayrı
ölçülecekti (yalnız Durum A: oyuncu kesinti boyunca oyunda). Test sırasında db yeniden başlatılınca bir game çekirdeğinin
db'ye giden paket akışının hizasını kaybettiği ve db'nin rastgele baytları paket olarak işleyip `quest` tablosuna çöp satır
yazdığı görüldü. Bu, A1'den daha geniş bir veri bütünlüğü hatası: bahise değil, her db kesintisine bağlı.

## Kök neden / kanıt
**Çerçeveleme (kod):**
- `CLIENT_DESC::DBPacket` ve `CLIENT_DESC::Packet` soket yoksa yazmadan döner (`game/desc_client.cpp:239-245`, `:253-260`);
  `CLIENT_DESC::DBPacketHeader` ise **kontrolsüz** 10 baytlık başlığı tampona yazar (`:232-237`).
- Başlığı ve gövdeyi ayrı yazan 9 çağrı (biri yorum satırı): `QUEST_SAVE` (`questpc.cpp:582-583`), `ITEM_SAVE`
  (`item_manager.cpp:465-466`, `input_db.cpp:279-280`), `ITEM_DESTROY` (3 parça, `item_manager.cpp:444-446`, `:564-566`),
  `ITEM_FLUSH` (`input_main.cpp:2250-2251`), `FLUSH_CACHE` (`cmd_gm.cpp:3655-3656`, `shopEx.cpp:224-226`),
  `REQUEST_CHARGE_CASH` (`questlua_pc.cpp:2717-2718`). Bağlantı yokken bunlar tampona **gövdesiz başlık** bırakır.
- Kopma akışı: ilk `DestroyClosed` → `Reset()` → `DESC::Destroy` + `DESC::Initialize` tamponu temizler (`desc.cpp:113`, `:52`);
  `Initialize` fazı `PHASE_CLOSE`, `m_LastTryToConnectTime=0` yapar, hemen ardından `TryConnect` → `Connect()` başarısız →
  `PHASE_CLIENT_CONNECTING` (`desc_manager.cpp:166-186`, `main.cpp:717-718`, `desc_client.cpp:73-103`). Faz artık `CLOSE`
  olmadığı için **kesinti boyunca bir daha temizlenmez**; yetim başlıklar birikir. Bağlantı başarılı olunca
  `SetPhase(PHASE_DBCLIENT)` `SETUP`'ı (ilk açılışta `BOOT`'u da) **bunların arkasına** yazar (`:116-200`). `PHASE_P2P` ise
  giriş/çıkış tamponlarını temizler (`:203-207`); db fazında bu yok.
- db çerçeveyi yalnız başlıktaki boyuta göre ayırır (`db/Peer.cpp:70-100`), başlık türü/boyut/bağlantı aşaması doğrulaması yok
  (tek istisna `SAFEBOX_ACTIVATE`, `ClientManager.cpp:2345`). `QUEST_SAVE`'in "boyut `sizeof(TQuestTable)`'ın katı mı" kontrolü
  (`ClientManager.cpp:516`) yetim başlığın doğru boyutu taşıdığı durumda koruma sağlamaz.

**RB-30 runtime kanıtı** (kanıt `/root/acceptance/rb30/`, özet `SUMMARY.txt`):
- 14:07:24 yalnız db `SIGTERM` ile durdu; çekirdekler 3 sn arayla yeniden bağlanmayı denedi.
- 14:08:33 bahis: core3 `GUILD_WAR_BET: SbB1 … gold 10000` + aynı ms'de `trying DBPacket() while not connected`.
- 14:10:03 db tek başına açıldı; 5/5 süreç ~3 sn'de bağlandı. db `SETUP`'ı core1/core2/ch99 için işledi, **core3 için hiç
  işlemedi**: core3 bağlantısında (handle 1) önce 858 baytlık bir çerçeve bekledi (14:10:04), 14:10:48'de onu işledi, sonra
  36.882 baytlık bir çerçeveye takıldı (`PeekPacket: not enough buffer size`, her saniye +14 bayt = çekirdeğin saniyelik
  `PLAYER_COUNT` paketi). 14:28'de 31.811 baytı gelmişti; db o anda durduruldu (önlem).
- **Veri:** 14:10:48'de `quest` tablosuna 6 çöp satır yazıldı (pid 0 ×2, pid 1 = admin, pid 4, var olmayan pid 36872 ve
  262144; `36872 = 0x9008` = beklenen sahte çerçevenin gövde boyutu). Bu 6 satır hariç fixture dışı `quest` parmak izi baseline
  ile aynı (`341 ea2065ed…`): **mevcut satır üzerine yazılmadı**; diğer izlenen tabloların hepsi aynı.
- Kesinti sonrası core3'ün `SAVE` paketleri hiç işlenmedi (`save_player_ok=0`, 13 dk): A1'in "düşüş DB'ye yazılıyor mu"
  sorusu bu yüzden cevaplanamadı.

**Item ID aralıkları (kod + runtime):** aralıklar yalnız `QUERY_BOOT`'ta peer'a kaydedilir (`ClientManager.cpp:449-457`); game
`BOOT`'u süreç başına bir kez gönderir (`desc_client.cpp:131-143`). Yeniden açılan db listeyi `MAX(id)`'den kurar
(`ItemIDRangeManager.cpp:13-35`, `:87-142`) ve RB-30'da çalışan çekirdeklerin aralıklarını (`10000001~`, `30000001~`,
`50000001~`, `70000001~`) **boş** listeye koydu. `GetRange`'in çakışma kontrolü (`:60-80`) peer'ların `m_itemRange`'ine bakar;
yeniden bağlanan peer'larda bu 0 → koruma yok. Ayrıca `CPeer::OnClose` kapanan peer'ın aralığını listeye geri koyar
(`Peer.cpp:41-53`): db yeniden başlamasa da kısa bir bağlantı kopmasında çalışmaya devam eden çekirdeğin aralığı başka bir
çekirdeğe verilebilir. Yeniden açılan db'de yedek aralık isteği sıfır aralık döner (`Peer.cpp:138-160`). RB-30'da hiçbir
çekirdek `BOOT` göndermediği için çakışma **oluşmadı** (Unverified: çift item ID'nin sonuçları).

## A1 sonucu (RB-30 BEFORE, durduruldu)
Yang game tarafında düştü (client 25.000 → 15.000), bahis paketi kayboldu; bahis kaydı 0, iade kaydı 0; db açılınca NPC yeni
bahis ekranı açtı (game bahsi bilmiyor). **Düşüşün DB'ye kalıcı yazıldığı kanıtlanmadı** (kayıtlar desync yüzünden db'ye
ulaşmadı). A1 açık.

## Kesinti sırasında kaybolan yazımlar (çerçeveleme düzelse de kalıcılık garanti değil)
Kesinti boyunca ve kopma anında tamponda kalan bütün db paketleri sessizce düşer (`DBPacket` erken dönüş, `Reset` temizliği):
- **`PLAYER_SAVE`:** tam durum; oyuncu kesintiden sonra oyunda kalırsa bir sonraki kayıt (≤3 dk, `save_event`) durumu düzeltir;
  kesinti sırasında çıkarsa son kayıt düşer → son başarılı kayda **geri dönüş** (oyuncular arası alışverişte dupe olasılığı).
- **`ITEM_SAVE`:** item başına; değişen item tekrar değişmezse bir daha kaydedilmez → **kalıcı eski durum** (yeni bölünen yığın
  hiç yazılmaz = kayıp; azalan sayı yazılmaz = dupe).
- **`ITEM_DESTROY`:** düşerse yok edilen item DB'de kalır → yeniden girişte geri gelir (**dupe**, ör. NPC'ye satış).
- **`QUEST_SAVE`:** `m_FlagSaveMap` gönderim denemesinden sonra temizlenir (`questpc.cpp:586`) → değişen bayrak bir daha
  gönderilmez (**ilerleme kaybı**, ödülün tekrar alınması).
- **`LOGOUT`:** db'nin oturum durumu tutarsızlığı (Unverified).
Hangi paketlerin eski bağlantıda db'ye ulaşıp işlendiği de belirsizdir (A1/D1 ile ilgili).

## Reddedilen yaklaşımlar
- **Yalnız `DBPacketHeader`'a bağlantı kontrolü eklemek:** yetim başlığı engeller ama tamponda başka kaynaktan kalmış içerik,
  çok parçalı yazımlar ve db'nin çöp işleme davranışı aynı kalır; tek savunma katmanı olur.
- **Kesinti sırasında yazımları kuyrukta tutup bağlantı dönünce tekrar oynatmak:** sıra/idempotentlik garantisi yok (önce
  işlenmiş paketler tekrar işlenir); ayrı tasarım işi.
- **db'yi tek başına yeniden başlatmak (operasyon):** düzeltme gelene kadar yasak; db düşerse bütün servis birlikte
  yeniden başlatılmalı (`docs/monitoring.md` → "Olay teşhisi").

## Önerilen düzeltme yönü (onay bekliyor, kod yok)
1. **game, çerçeve bütünlüğü:** her çerçeve tek çağrıda (başlık + gövde birlikte, bağlantı kontrolü bir kez) yazılır; 9 bölünmüş
   çağrı tek çağrıya çevrilir, `DBPacketHeader` dış kullanıma kapatılır. Bağlantı yokken çerçevenin tamamı düşer ve sayılır.
2. **game, savunma:** `SetPhase(PHASE_DBCLIENT)` `BOOT`/`SETUP` yazmadan önce giriş/çıkış tamponlarını temizler (P2P fazı gibi):
   yeni bağlantıda ilk çerçeve her durumda `SETUP`/`BOOT`.
3. **db, çerçeve doğrulaması:** bilinen başlık; türe göre boyut kuralı (sabit boyut ya da katı); üst sınır; game peer'ından
   `BOOT`/`SETUP`'tan önce başka paket gelmemesi. İhlalde çerçeve işlenmez, peer kapatılır (game temiz tamponla bağlanır).
4. **Item ID (ayrı iş, protokol değişikliği):** çekirdek `SETUP`'ta mevcut ve yedek aralığını bildirir, db bunları peer'a kaydedip
   boş listeden çıkarır; db aynı çalışma içinde kapanan peer'ın aralığını geri kullanmaz.
5. **Kaybolan yazımlar (ayrı tasarım):** kesinti sırasında kalıcı durum değiştiren eylemleri sınırlamak ya da yeniden bağlanınca
   çevrimiçi oyuncuların tam yeniden kaydı; `ITEM_DESTROY` ve quest bayrakları ayrıca.
1–3 çerçeve bozulmasını ve çöp işlemeyi kapatır; 4 ve 5'i, A1'i ve eski bağlantıda belirsiz kalan paketleri kapatmaz.

## Doğrulama
Bu kayıt salt-okunur envanterdir. RB-30 kanıtları (desync, eksik `SETUP`, çöp satırlar, aralık listesi) çerçeveleme hatası için
BEFORE olarak yeterli görülüyor; eksik kalanlar (hangi yetim başlığın hangi türde olduğu doğrudan yakalanmadı, `ITEM_*`
yetimleri ve aralık çakışması runtime'da tetiklenmedi) düzeltme öncesi birim/model testleriyle ve AFTER'da ölçülecek.

## Temizlik ve sapmalar
- Önlem: 14:28:11 yalnız yeni db `SIGTERM`; client kapatıldıktan sonra (14:35:33) servis durduruldu. Kanıtlar
  `rb30/before/5-containment/` (loglar, `quest` dökümü, `garbage-rows.tsv`, snapshot'lar, bozuk durumun yedeği
  `m2dev-20261019T113653Z`).
- 6 çöp satır tam PK + değerle, ROLLBACK'li kuru çalıştırmadan sonra tek transaction'da silindi (her biri 1 satır; sonuç
  `341 ea2065ed…`). Fixture temizliği, SbB1 dump'tan; kurulum öncesi baseline aynı (fark yalnız AUTO_INCREMENT). Temiz
  başlangıçta 4/4 `SETUP`, desync satırı 0, ayrık aralıklar, syserr boş; player save akışı admin çıkışıyla doğrulandı
  (`save_quest_ok=90`, ~7 dk sonra `save_player_ok=1`, `save_item_ok=2`).
- **Admin kontrolünün veri etkisi:** admin'in kuşandığı Wind Shoes (item 50000063, vnum 72701, `ITEM_UNIQUE`) girişte
  `socket1` 3 → 0, 14:42:05'te `socket2` (kalan dakika) 1314 → 1313, çıkışta `socket1` → 54 (`log.log` `SET_SOCKET`:
  `who` = soket indeksi, `x` = değer; `item.cpp:1072-1080`, `:1508-1536`). Beklenen oyun davranışı; "yalnız giriş/çıkış"
  kuralı bunu engelleyemez.
- **Sapmalar:** Claude sormadan 4 geçici diff dosyasını sildi (`/tmp/rb30-a…d.txt`, VM); test sırasında iki script kapısı
  düzeltildi (mark server bağlantısı, `channel99` regex'i; orijinaller `.orig`) ve `rb30-ev.sh` `sed -i` ile `.orig`
  bırakılmadan düzeltildi (orijinali scratchpad kopyası); farklar ve SHA-256 `rb30/script-changes.txt`. Yerelde bir geçici
  karşılaştırma dosyası (`/tmp/ev-vm.txt`, Git Bash) oluştu, silinmedi.
- **B6 düzeltmesi:** `ItemAwardManager::Load` / `ClientManagerPlayer.cpp:426-430` `strcpy`'leri gerçek boyutlarla taşamaz
  (`szWhy` 51 bayt, `ITEM_AWARD_WHY_MAX_LEN=50`, `strlcpy`; `cmdStr[100]`; `GetCommand` ≤19 karakter → `command[20]`;
  paket `login[31]`, `command[20]`). Exploit kanıtlanmadı; yalnız kırılgan kalıp (düşük öncelikli sağlamlaştırma, A-53).
- Ayrı gözlem: quest diyaloğu iptalinden sonra core3 `wrong QUEST_SELECT request`, client arayüzü NPC tekrar tıklanana kadar
  gizli (neden Unverified).

## Bir dahaki sefere tuzaklar
- db'yi tek başına yeniden başlatma: çekirdekler ayaktaysa akış bozulabilir ve aralıklar yeniden dağıtılabilir.
- db kesintisi testinde `PeekPacket: not enough buffer size` sürekli artıyorsa desync var: db'yi hemen durdur.
- Test client'ı game portlarında iki bağlantı tutar: oyun oturumu + lonca işareti sunucusu (`MARK_SERVER: Login`).
- `pgrep`/regex'te `channel99` iki hanelidir (`channel[0-9]+`).
- db oyuncu önbelleğini çevrimiçi oyuncu için ~7 dk'da bir, çıkıştan ~7 dk sonra yazar (`g_iPlayerCacheFlushSeconds`).
