# Karakter silme, commit noktasından önce item ve ilerleme kaybettiriyordu (A-17 d21)

- **Tarih:** 2026-10-17
- **Tür:** düzeltme / karar
- **Alan:** server-src (db)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#38](https://github.com/heyomert/metin2-development/pull/38) (merge `1194a72bb`, 2026-10-18; kod `3b1b96145`;
  RB-25 BEFORE/AFTER runtime **PASS**, 2026-10-17/18)

## Problem / hedef
Seçim ekranında karakter silinirken `player_index` slot UPDATE'i başarısız olursa client "karakteri silemezsin" görüyordu, ama
karakter item'larını ve kaydedilmemiş ilerlemesini kaybetmiş olarak geri geliyordu; ardından aynı karakter bir daha silinemiyordu.

## Kök neden / kanıt
- **Eski sıra** (`main` `6011274a0`, `db/ClientManagerPlayer.cpp:1104-1201`): `INSERT player_deleted` → `PLAYER_DELETE SUCCESS`
  logu → player önbelleği **flush edilmeden** silinir → her önbellekli item tombstone olur ve `DELETE FROM item WHERE id` hemen
  gönderilir (`db/Cache.cpp` `CItemCache::Delete`/`OnFlush`) → bekleyen quest yazımları atılır (`DropPid`) → **ancak sonra**
  `UPDATE player_index SET pidN=0` (commit noktası). UPDATE başarısızsa `DELETE_FAILED` gidiyordu, ama önceki adımlar geri alınmıyordu.
- Sıra upstream'den geliyor (2b-1 öncesi `55daafad5`'te aynı). 2b-1, başarısız tombstone DELETE'ini ~300 sn aralıkla tekrar
  denediği için kaybı daha kesin yapıyor. `player_deleted.id` birincil anahtar ve arşiv `INSERT ... SELECT *` pid'i kopyaladığı
  için başarısız denemenin bıraktığı satır, sonraki her silmede 1062 veriyordu.
- **Audit düzeltmesi:** `docs/engineering/db-step2a-directquery-audit.md` d21 satırı yalnız commit **sonrasını** tarif ediyordu
  (`DELETE player`/`DELETE item` sonucu okunmuyor; pencere 2). Commit **öncesindeki** veri kaybı (pencere 1) ayrı bir bulgu.
- **RB-25 BEFORE** (kurulu `710f6d99c17a`, 2026-10-17, `RbDel25` pid 38; slot UPDATE'ini reddeden fixture'a özel trigger, 1644):
  client `DELETE_FAILED` gördü; syslog'da commit'ten önce `PLAYER_DELETE SUCCESS 38` ve ardından `FAIL WHEN UPDATE account table`;
  `destroy_item_ok=1`; item **1 → 0**; slot ve player satırı yerinde; `player_deleted`'a pid 38 satırı eklendi. Relog DB'den,
  `ITEM_LOAD: count 0`, karakter yürüdüğü yerden değil ilk giriş noktasından girdi (kirli konum geri sarıldı). Trigger kalktıktan
  sonra normal silme `insert.player_deleted` **1062** ile reddedildi. Kanıt `/root/acceptance/rb25/`.

## Reddedilen yaklaşımlar
- **Arşivi önce yazıp slot hatasında telafi DELETE'i:** başarısızlık yoluna SQL ekler, telafinin kendisi başarısız olursa
  engelleyici artık yine kalır.
- **İlk tasarım, "arşiv başarısızsa satırları tut, SUCCESS dön":** arşiv `SELECT *` ile konumsal (D-5); `player`'a sütun eklenip
  `player_deleted`'a eklenmezse arşiv her seferinde başarısız olur ve her silme oyuncuya başarı gösterip karakteri hesaptan
  düşürür, sahipsiz satır bırakırdı. Eski kod bu durumda güvenli kapanıyordu. Yerine: slot geri konur ve silme başarısız olur.
- **Transaction / fence:** tablolar Aria (player, player_index, player_deleted) ve InnoDB (item) karışık; tam atomiklik D-8.
- **Async silmeleri ReturnQuery'ye çevirmek:** farklı bağlantılar arası sıra ve handler'lar; A-47'nin işi.

## Çözüm
- **Commit noktası slot UPDATE'i:** `UPDATE player_index SET pidN=0 WHERE id=<hesap> AND pidN=<pid>`. Hesap id'si istek anında
  db'nin kendi `LoginData`'sından alınıp `ClientHandleInfo` ile taşınıyor (game silinecek pid'i kendi hesap tablosundan alıyor,
  `game/input_login.cpp:503`). Yalnız `APPLIED` + tam 1 satır sonrası bir şey yapılır; aksi `DELETE_FAILED`, hiçbir şey değişmez.
- **Sonra arşiv** (`REPLACE INTO player_deleted SELECT * FROM player WHERE id`): kanıtlanmamış ama çalışmış bir denemenin bıraktığı
  satırın üzerine yazılır, 1062 engeli oluşmaz. Arşiv kanıtlanmazsa slot geri konur (`SET pidN=<pid> WHERE id=<hesap> AND pidN=0`) ve
  `DELETE_FAILED`; bu ek UPDATE yalnız bu hata yolunda.
- **`DELETED_KEPT`:** slot kaldırıldı, arşiv kanıtlanmadı **ve** geri koyma da başarısız. Client `SUCCESS` alır (karakter gerçekten
  slottan düştü), satırlar ve önbellek **bilerek tutulur**: arşivsiz hiçbir şey silinmez, önbellek çıkışta en güncel durumu
  tutulan satırlara yazar. Veri kaybı yok, ama temizlik tam değil: player satırı adı dolu tutar; item, quest, affect, lonca
  üyeliği ve messenger satırları elle silinene kadar kalır (db `syserr`, `docs/monitoring.md`).
- **Arşivden sonra** bugünkü adımlar: `PLAYER_DELETE SUCCESS` logu, önbellek bırakma (tombstone), `DropPid`, `DELETE player` ve
  `DELETE item` (sonuçları artık `sys_err` ile raporlanıyor), async silmeler, `LoginData` slot temizliği, `SUCCESS`.
- Sıra ve kararlar `server-src/src/common/player_delete_flow.h`'de (db tipi yok), db `__RESULT_PLAYER_DELETE` gerçek işlemleri bir
  adaptörle veriyor. Başarı yolunda ifadeler aynı (4 senkron, tombstone'lar, 5 async); yalnız INSERT → REPLACE ve UPDATE ile
  arşivin yeri değişti. Slot hatası yolunda 1 senkron ifade (önceden 2).

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Yüksek (karakter item'ları ve ilerlemesi, db önbelleği, kalıcı silinemezlik)
Etkilenen: db __QUERY_PLAYER_DELETE (hesap id'si), __RESULT_PLAYER_DELETE (sıra, arşiv REPLACE, slot geri koyma, sonuç raporu);
  yeni common/player_delete_flow.h
Bağlı sistemler: 2b-1 player/item önbelleği ve tombstone, çıkış zaman aşımı, 2b-2 quest set'i (DropPid), LoginData slotu (PR #31),
  player_deleted arşivi, async silmeler (A-47)
Regresyon riski: normal silme; başarı yolunda ifade sayısı ve türü aynı (INSERT -> REPLACE)
Crash riski: adaptör yerel struct, işaretçi ömrü fonksiyonla sınırlı; önbellek bırakma kodu taşındı, değişmedi
Yük: başarı yolunda yeni SQL/bekleme yok; ek UPDATE yalnız arşiv hatasında
Güvenlik/exploit: slot UPDATE'i ve geri koyma hesap id'sine bağlı (sunucu tarafı LoginData); client girdisi değişmedi
Ekonomi/dupe: başarısız silmede item kaybı kapandı; dupe yolu yok (item yalnız silinebiliyordu)
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket değişmedi
Rollback: game+db çifti birlikte .prev'e
Test: birim 367 (32.768 kombinasyon, çökme noktaları, eski akış modeli) + 19/19 mutasyon; diğer birim testleri; izole build;
  RB-25 BEFORE/AFTER runtime
Monitoring/log: PLAYER_DELETE sys_err satırları (docs/monitoring.md); destroy_item_ok/err
Doküman: bu worklog, regression-baseline RB-25, change-impact §7, audit d21/d28, monitoring, roadmap A-17, status
Teknik borç: D-8, A-47, A-24, A-25, A-46, D-5
Alternatif değerlendirildi mi: evet — yukarıdaki "Reddedilen yaklaşımlar"
Başarı yolu önce/sonra: RB-25 AFTER normal silme SUCCESS, tek arşiv satırı, slot 0, satırlar silindi, hata defteri boş
Kanıtlamadığı / kalan bilinmeyen: aşağıda
Regresyon ailesi (§7): RB-01, RB-02, RB-06, RB-19, RB-25
```

## Doğrulama
- **Birim:** `tools/player-delete/test-player-delete-flow.cpp` 367/367. Model gerçek `cache_flush_state.h` ve `quest_write_set.h`
  ile: yalnız `APPLIED`+1 commit; 0/2 satır, PERMANENT, NOT_DELIVERED, AMBIGUOUS (çalışmış/çalışmamış) ve UNEXECUTED'da çağrılar yalnız
  "UPDATE, rapor, FAILED"; başarısız denemede kirli player önbelleği, uçuştaki player/item yazımları ve başarısız quest yazımı aynı
  kalıyor, sonuçları eşleşiyor; arşiv hatasının iki dalı; pencere 2 raporları; ifade sayıları eski akışla aynı; 32.768 sonuç
  kombinasyonunda I1–I7 ve "sonraki silme başarılı"; çökme noktaları (slotta durup bir şeyi silinmiş karakter hiç yok; "slottan
  düşmüş, satırlar duruyor, arşiv yok" var: D-8); aynı kontroller eski akışı yakalıyor. **Mutasyon:** 19/19 öldü. Diğer 11 birim testi
  değişmedi (368 kontrol). **İzole build** (exact commit arşivi): 0 hata, 372 uyarı (main koduyla aynı küme), `dirty=0`.
- **RB-25 AFTER** (exact `3b1b961457b2`; game `2cb79eca`, db `85b18d64`; `RbAft25` pid 39, aynı trigger ve 1644): client
  `DELETE_FAILED`; syslog'da `TRY` ve "not removed from its slot; nothing was deleted", **`PLAYER_DELETE SUCCESS` yok**;
  `destroy_item_ok=0` ve `_err=0`; item, quest ve player satırı parmak izleri aynı; slot aynı; `player_deleted` artığı yok. Relog
  önbellekten (`[PLAYER_LOAD] ID`), yürünen son konumda; kullanıcı item'ı client'ta gördü. Önbellek 23:54:14'te normal flush oldu, DB
  konumu son konum. Başarısız silmeden sonraki 13 dk 22 sn (300 sn item flush aralığı ve 600 sn çıkış zaman aşımı dahil) gecikmeli
  item DELETE yok. Trigger kalkınca normal silme `SUCCESS`: slot 0, satırlar silindi, tek arşiv satırı, hata defteri boş.
  Kanıt `/root/acceptance/rb25/after/`.
- **Runtime'da kanıtlanmayanlar (yalnız birim/model):** arşiv hatası ve slot geri koyma, `DELETED_KEPT`, AMBIGUOUS, pencere 2
  DELETE hataları, commit sonrası çökme (D-8), async silmeler (A-47).

## Kapsam dışı ve sınır
- **Karakter silme atomik değil (D-8):** commit sonrası db çökerse karakter slottan düşmüş, satırları duran ve (arşivden önceyse)
  arşivsiz kalır; veri silinmez ama temizlik yarım kalır.
- Async silmelerin sonucu okunmuyor (A-47); kuşak envanteri item'ları silinmiyor (A-24); silme kodu game syslog'unda (A-25);
  messenger ada bağlı (A-46); arşiv konumsal `SELECT *` (D-5).
- Başarılı silmede kirli player önbelleği yine atılıyor, arşiv kopyası son ilerlemeyi içermeyebilir; tombstone'lar
  `m_map_itemCache`'te kalıyor (bugünkü davranış).

## Bir dahaki sefere tuzaklar
- Test VM `db.txt`'de `LOG` ve `TEST_SERVER` yok: önbellek kayıtları (`ITEM_CACHE: new cache`, `LOGOUT: Insert`, `CACHE_RELEASE`)
  görünmez. Önbellek yolunu `sql_*.log` `destroy_item_ok` (önbellek tombstone'ları `QID_ITEM_DESTROY` ile sayılır, `owner_id`
  DELETE'i sayılmaz), kirliliği DB satırı ile `log.log` `LOGOUT` x/y karşılaştırmasıyla gör (`hint` IP içerir, okunmaz).
- Silme kodunu yalnız kullanıcı client'a girer; game onu syslog'a yazar (A-25), kanıt script'leri `PlayerDelete:` satırını okumaz.
- Fixture karakteri oluştururken client imparatorluk seçimi açar: `pr2c`'nin `empire`'ı değişebilir. Temizlikte tabana (3) dönülür.
- Relog'dan sonra player önbelleği çıkış zaman aşımından (600 sn) önce, son güncellemeden 420 sn sonra flush oldu
  (`UpdatePlayerCache` `CheckTimeout`).
