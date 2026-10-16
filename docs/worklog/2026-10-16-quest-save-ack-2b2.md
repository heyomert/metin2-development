# Reddedilen quest bayrağı yazımı oyuncuyu eski quest adımına döndürüyordu (2b-2, quest kısmı)

- **Tarih:** 2026-10-16
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#37](https://github.com/heyomert/metin2-development/pull/37) (merge `cb26b1734`, 2026-10-16; kod `710f6d99c`;
  RB-24 BEFORE/AFTER runtime **PASS**, 2026-10-16)

## Problem / hedef
game bir quest bayrağı değişince yalnız değişen bayrakları `QUEST_SAVE` ile gönderir ve listesini temizler
(`game/questpc.cpp:518-586`). db her bayrak için `REPLACE` (değer ≠ 0) ya da `DELETE` (değer 0) gönderiyor, sonucu hiç okumuyordu.
Nihai bir hata (AMBIGUOUS, 1205/1213, disk dolu…) bayrağı kaybettiriyordu ve game onu tekrar göndermediği için kayıp kalıcıydı:
quest ilerlemesi geri sarılır, tek seferlik ödül bayrağı kaybolursa ödül tekrar alınabilir (ödül çoğalması: kod düzeyi, runtime'da
üretilmedi). Hedef: db prosesi yaşarken nihai `QUEST_SAVE` hatası oyuncunun en son quest değerini relog'da kaybettirmesin.
A-47'nin (önbelleksiz yazmalar) yalnız **quest** kısmı.

## Kök neden / kanıt
- Quest'in db önbelleği yok; her giriş `RESULT_QUEST_LOAD` ile DB'den okur (`db/ClientManagerPlayer.cpp`), game çıkışta quest PC'yi
  siler (`game/questmanager.cpp:921-923`). Reddedilen yazım DB'de eski satırı bırakır, sonraki giriş onu yükler.
- **RB-24 BEFORE (kurulu `71423a5d6e6b`):** `RbQuest24` (pid 36) `main_quest_lv1.__status` taban `-596781658` (giriş mektubu).
  Mektuba tıklama → `set_state(gototeacher)`; çıkıştaki kayıt fixture'a özel trigger ile 1644 reddedildi (21:39:16); DB taban
  değerde kaldı; relog `QUEST_LOAD … -596781658`, oyuncu mektubu ve ilk metni yeniden gördü. Kayıp kanıtlandı.
- Quest durumu `szState='__status'` satırında, `lValue` durum adının hash'i (canlı DB'den, salt okuma).

## Reddedilen yaklaşımlar
- **Başarısız sorguyu aynen tekrar göndermek:** aynı bayrağın daha yeni yazımı kuyruktaysa eski değer onu ezer.
- **2b-1'deki gibi yalnız "bırakmamak":** quest'te bırakılacak bir önbellek yok; yükleme DB'den okuduğu için tutulan yazım yüklemede
  görünmezse game eski değeri alır ve sonra kendisi eski değeri yazar. Bu yüzden yükleme birleştirmesi gerekli.
- **Quest için tam bir db önbelleği:** game zaten her yüklemede okuyor; yalnız sonucu kesinleşmemiş yazımları tutmak daha küçük ve
  kalıcı bellek gerektirmiyor.
- **game tarafında tekrar gönderme / protokol değişikliği:** db'nin göremeyeceği kayıplar (A-44) yine kalır; game, client, paket ve
  şema değiştirilmedi.
- **Eski AMBIGUOUS yazımın geç uygulanmasına karşı fence:** kanıt yok (2b-1 probe'unda gözlenmedi); karmaşık bir koruma eklenmedi,
  Unverified kaldı.

## Çözüm
- **`common/quest_write_set.h`** (db/libsql tipi yok; birim testi aynı header'ı kullanır): `(pid, quest, durum)` anahtarlı sıralı
  map; girdi yalnız sonucu kesinleşmemiş ya da başarısız bir yazım varken yaşar, en yeni değeri ve 2b-1'in `cache_flush::State`'ini
  tutar. `Save` girdiyi günceller ve yazımı hemen gönderir (bugünkü gibi bayrak başına tek yazım). `OnResult` yalnız durumu değiştirir:
  onaylanan en yeni yazım girdiyi siler, diğer sonuçlar kirli bırakır. `DueRetries` girdinin **o anki** değerini yazar (saklanmış
  sorguyu değil). `MergeInto` yüklemede girdileri DB satırlarının üstüne koyar (değer 0 satırı çıkarır). `DropPid` karakter silmede.
- **Neden doğru:** yazımlar ve yüklemenin SELECT'i aynı ana bağlantıdan, sonuçlar sırayla gelir; yüklemeden önce gönderilen her
  yazımın sonucu yükleme sonucundan önce işlenir, sonra gönderilenler zaten girdide.
- **db entegrasyonu:** `QUERY_QUEST_SAVE` (bilet `{anahtar, token}` `ReturnQuery` udata'sı; sorgu metni aynı, ortak
  `BuildQuestSaveQuery`), `AnalyzeQueryResult` (peer kontrolünden önce `QID_QUEST_SAVE`), `RESULT_QUEST_LOAD` (tek akış: satırlar →
  birleştir → gönder; boş sonuçta da), `__RESULT_PLAYER_DELETE` (`DropPid`), saniyelik tick (`g_iPlayerCacheFlushSeconds` = 420 sn;
  yeni interval yok), `MainLoop` sonu (başarısız girdiler bir kez daha), `FinishCacheShutdown` (sonuçlar + pid başına rapor).
- **Telemetri:** `quest_pending`, `quest_write_failed`, `quest_stale`, `quest_unsaved_at_quit`; kapanışta
  `SHUTDOWN: N quest flag write(s) of pid … not confirmed saved` (`docs/monitoring.md`).
- **pid 0** (global event flag'ler, db'nin kendi async yolu) izlenmez.

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Orta–Yüksek (oyuncu quest durumu; ödül/ücret bayrakları ekonomiye dokunur)
Etkilenen: db QUERY_QUEST_SAVE, AnalyzeQueryResult, RESULT_QUEST_LOAD, __RESULT_PLAYER_DELETE, Process tick, MainLoop sonu,
  FinishCacheShutdown, DBMetrics; yeni common/quest_write_set.h
Bağlı sistemler: game quest::PC kayıt/yükleme (değişmedi), karakter silme, event flag (pid 0, değişmedi), lonca withdraw_time (değişmedi)
Regresyon riski: başarı yolunda sorgu metni ve sayısı aynı; boş quest sonucunda game'e giden baytlar aynı
Crash riski: bilet işaretçi tutmaz; girdi yalnız sonuç/karakter silme ile silinir
Yük: bayrak yazımı başına geçici girdi + bilet; yükleme başına O(log n + pid'in girdileri); tick O(girdi), normalde ~0
Güvenlik/exploit: Etkilenmiyor — client girdisi değişmedi
Ekonomi/dupe: ödül bayrağının kaybı db yaşarken önlenir; item ile bayrağın atomikliği D-8
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket değişmedi
Rollback: game+db çifti birlikte .prev'e (game kaynağı değişmedi, sözleşme gereği çift)
Test: birim 45/45 + 9 mutasyon + 12.096 sıralama; diğer birim testleri; izole build; RB-24 BEFORE/AFTER runtime
Monitoring/log: quest_* alanları, SHUTDOWN quest satırı
Panel/agent teşhisi: docs/monitoring.md
Doküman: bu worklog, regression-baseline RB-24, change-impact §7, monitoring, roadmap A-47/A-48, db-step2 §11, build-and-run, status
Teknik borç: A-47'nin quest dışı kısmı; A-48 hata modu ölçümü; A-44; D-8
Alternatif değerlendirildi mi: evet — yukarıdaki "Reddedilen yaklaşımlar"
Başarı yolu önce/sonra: RB-24 AFTER ilk girişte 6 bayrak = 6 yazım, quest_pending 0; temizlik sonrası normal giriş PASS
Kanıtlamadığı / kalan bilinmeyen: aşağıda
Regresyon ailesi (§7): RB-01, RB-06, RB-24
```

## Doğrulama
- **Birim:** `tools/db-cache/test-quest-write-set.cpp` 45/45 (düzeltme öncesi kayıp; başarı yolunda yazım sayısı; art arda değişim
  ve eski APPLIED/PERMANENT/NOT_DELIVERED/AMBIGUOUS sonuçları; nesil/sıra ile bayat sonuç; değer 0 birleştirmesi; boş DB sonucu; pid 0;
  karakter silme; 420 sn tempo ve sürekli retle sıkı döngü olmaması; kapanış raporu; gerçek header'la 12.096 sıralama, 0 ihlal).
  Mutasyon: dokuz bozuk varyantın dokuzu yakalandı. Diğer birim testleri değişmedi (cache-flush-state 106, change-empire-guard 30,
  change-name-logic 13, select-rename-result 24, guild-create-intent 24, guild-create-logic 6, guild-master-change 39,
  player-load-guard 30, player-load-pending 17, safebox activation 34).
- **İzole build** (VM, exact commit arşivi): 0 hata, 372 uyarı (değişmedi), değişen dosyalarda uyarı yok. Repoda CI yok.
- **RB-24 AFTER (exact `710f6d99c17a`; game `eabdcc49`, db `48ecad36`, `src=archive dirty=0`): PASS.** `RbQuestA24` (pid 37), taban
  `-596781658`. Çıkıştaki kayıt reddedildi (23:00:12), DB taban değerde, `quest_pending=1 quest_write_failed=1`. Trigger aktifken
  relog: db `QUEST_LOAD count 6 PID 37`, game `main_quest_lv1.__status -1147521841` (birleştirildi; DB hâlâ taban); oyuncu mektubu
  görmedi (ikinci adım, geri sarılmadı). Zamanlayıcı denemesi 23:09:10 (son gönderimden 421 sn) reddedildi; trigger kaldırıldı;
  23:16:11 (+421 sn) APPLIED, DB `-1147521841`, telemetri 0. Temizlik ve normal giriş PASS. Kanıt `/root/acceptance/rb24/`.
- **Başarı yolu (runtime gözlemi):** ilk girişte `save_quest_ok=6` ve karakterin 6 quest satırı; game'in gönderdiği bayrak başına tek
  yazım, başarılı pencerelerde `quest_pending=0`. Yeni SQL ya da senkron bekleme yok (kod: gönderme noktası aynı).
- **Runtime'da kanıtlanmayanlar (yalnız birim/model):** AMBIGUOUS ve NOT_DELIVERED (yalnız PERMANENT enjekte edildi), değer 0
  (`DELETE`), bekleyen yazımla karakter silme, onaylanmamış yazımla kapanış. Eski AMBIGUOUS yazımın daha yeni yazımdan sonra
  uygulanması **Unverified**.

## Kapsam dışı ve sınır
- db prosesi yaşadığı sürece kaybı önler; **db çöker ya da yeniden başlarsa** tutulan yazılmamış değerler kaybolur (kapanışta rapor);
  ödül item'ı ile bayrağın atomikliği **D-8**.
- game→db yolunda kaybolan `QUEST_SAVE` (**A-44**); event flag'ler (pid 0) ve lonca `withdraw_time` (db'nin async yazımları);
  depo/mall item taşıması (2b-3) ve A-47'nin diğer önbelleksiz yolları (affect, sahipsiz item silme, fiyat listesi; depo yang'ı
  uykuda) çözülmüş sayılmaz. A-47 bütünüyle bitmedi.

## Bir dahaki sefere tuzaklar
- `main_quest_lv1` durumu mektup penceresi **OK ile kapatılınca** değişir; pencereyi kapatmadan çıkılırsa durum değişmez (RB-24
  BEFORE'un ikinci oturumu).
- Relog'dan sonraki çıkışta game aynı bayrak değerini yeniden gönderebilir (RB-24 AFTER 23:02:09); bu game'in kendi davranışı, db
  girdiyi aynı değerle günceller ve tekrar deneme zamanlayıcısı son gönderimden başlar.
- Test VM 2026-10-16 ~22:23'te derleme sırasında beklenmedik şekilde sıfırlandı (VirtualBox `ACPI: Reset initiated by ACPI`, kapanış
  kaydı yok, çökme dökümü kapalıydı; nedeni bilinmiyor, 2b-2 ile bağlantı gösterilmedi; MariaDB toparlaması temiz, 69/69 tablo OK).
  Yarıda kalan yazımlar diske geçmemişti (arşiv ve kaynak dizini kayboldu). Çökme dökümü açıldı (`dumpdev="AUTO"`, `ada0p3`);
  yeniden derleme normal bitti. Uzun işlemlerden sonra `sync`.
