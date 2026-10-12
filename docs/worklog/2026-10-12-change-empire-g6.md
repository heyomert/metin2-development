# İmparatorluk değiştirmede lonca kontrolü hata ile "lonca yok"u ayırmıyordu (A-17 g6)

- **Tarih:** 2026-10-12
- **Tür:** düzeltme / karar
- **Alan:** server-src (game)
- **Durum:** Aktif
- **PR / commit:** [heyomert/metin2-development#34](https://github.com/heyomert/metin2-development/pull/34) (merge `bae616586`,
  2026-10-12; runtime'da test edilen kod `06b477feb`; RB-21 runtime **PASS**)

## Problem / hedef
İmparatorluk değiştirme (Tincture of Kingdoms 71054 ya da NPC, `change_empire.quest`) hesabın imparatorluğunu değiştiriyor
(`player_index.empire`, hesap başına tek değer). Lonca tek imparatorluklu (davet aynı imparatorluk şartı, `game/guild.cpp:2003`),
bu yüzden hesaptaki bir karakter yüklü bir loncadaysa değişim reddedilmeli. Quest yalnız aktif karakteri bellekten kontrol
ediyor (`pc.has_guild()`); hesabın diğer karakterleri için tek kontrol `CHARACTER::ChangeEmpire`'daki `guild_member` SELECT'i.

## Kök neden / kanıt
- `game/char_change_empire.cpp` 2. adım: her slot için `SELECT guild_id FROM guild_member WHERE pid=…`; sonuç sınıfı okunmuyordu.
  2a'dan beri başarısız ifade boş sonuç döndürüyor (`StoreFailed`), yani NOT_DELIVERED / PERMANENT / AMBIGUOUS "0 satır" =
  "lonca yok" sayılıyordu.
- Quest yang, 71054 ve bekleme süresini yalnız `999`'da alıyor (`change_empire.quest:102-110`, `:40-42`); dönüş `0` hiçbir şey
  almıyor ve mesaj göstermiyor.
- RB-21 BEFORE runtime'da kanıtlandı (aşağıda): kontrol atlandı, imparatorluk değişti, yang ve 71054 alındı.

## Reddedilen yaklaşımlar
- **Yetim `guild_member` satırını da engellemek:** satır var ama lonca yüklü değilse bugünkü gibi geçiyor; engellemek var olmayan
  loncadan çıkamayan oyuncuyu kalıcı kilitlerdi.
- **Dönüş 0 için quest mesajı:** quest + 15 `translate*.lua`; 0 bugün de sorgu hatasında sessiz.
- **Kapsam dışı bırakılanlar:** `pMsg != NULL` bloğu (ölü kod, `DirectQuery` hiç null dönmüyor), boş slot / pid 0 sorgusu,
  1. ve 4. adımdaki `OR … AND` önceliği.
- **Hata enjeksiyonu için SELECT yetkisini kaldırmak:** `mt2`'nin yetkisi `player.*` seviyesinde ve db süreci de aynı kullanıcıyı
  kullanıyor; tek tablo çıkarılamıyor. `outage.sh` önce 1. adımı bozar; global `max_statement_time` ya da tablo/sütun adı değişikliği
  herkesi etkiler; hata enjeksiyonlu özel binary "test edilen binary = exact head" kuralını bozar.

## Çözüm
- 2. adımda SELECT `APPLIED` değilse `ChangeEmpire` `0` döner ve tek `sys_err` yazar (`CHANGE_EMPIRE: guild check failed pid=…
  checked=… result=… errno=…`; ad ve SQL metni yok). Karar `game/change_empire_guard.h`'da (saf fonksiyon). Çalışan SELECT'lerin
  anlamı değişmedi.
- Kontrol mevcut `pMsg != NULL` bloğundan önce: `CAsyncSQL::DirectQuery` tek `return` ile her zaman `make_unique` edilmiş mesaj
  dönüyor; null bloğunun içine almak varsayımsal bir null'ı fail-open yapardı.

## Etki analizi (change-impact)
```text
Etki analizi — Risk: Orta (ekonomi kapısı; hata yolunda hiçbir şey tüketilmiyor; tek fonksiyon, yalnız game)
Etkilenen: game CHARACTER::ChangeEmpire 2. adım; yeni game/change_empire_guard.h
Bağlı sistemler: change_empire.quest (71054 ve NPC yolu), lonca tek imparatorluk varsayımı
Regresyon riski: çalışan SELECT'ler aynı (birim testi + RB-21 A1/A3); DB sorunu anında meşru değişim sessizce reddedilir, kayıp yok
Crash riski: Etkilenmiyor — erken dönüş, yeni bellek yok; pMsg hiç null değil
Yük: başarı yolunda aynı DirectQuery sayısı, hata yolunda daha az
Güvenlik/exploit: DB hatasında lonca kontrolünün atlanması kapandı
Ekonomi/dupe: hata yolunda yang/71054/bekleme süresi alınmıyor (RB-21 A2)
Migration: Gerekmiyor / Eski veriyle uyum: şema ve paket değişmedi
Rollback: game+db çifti birlikte .prev'e
Test: birim 30/30, ilgili birim testleri değişmedi, izole build, RB-21 runtime (aşağıda)
Monitoring/log: hata yolunda çağrı başına en fazla bir sys_err; 2a SQL hata defteri zaten kaydediyor
Panel/agent teşhisi: syserr satırı kalıcı (T-1); ayrı sayaç yok (A-40)
Doküman: worklog, regression-baseline RB-21, change-impact §7, status, roadmap A-17, audit g6 satırı
Teknik borç: yok
Alternatif değerlendirildi mi: evet — yetim satırı engellemek, quest mesajı (yukarıda)
Başarı yolu önce/sonra: RB-21: normal loncalı ret ve normal loncasız 999 AFTER'da çalıştı
Kanıtlamadığı / kalan bilinmeyen: aşağıda "Runtime'da kanıtlanmayanlar"
Regresyon ailesi (§7): RB-01, RB-06, RB-21
```

## Doğrulama
- **Birim:** `tools/change-empire/test-change-empire-guard.cpp` 30/30 (2. adımın düzeltme öncesi/sonrası modeli: APPLIED durumları aynı
  sonuç ve aynı sorgu sayısı; 5 hata sınıfı öncesi 999, sonrası 0 ve quest hiçbir şey almıyor). İlgili birim testleri değişmedi:
  change-name 13, guild-master-change 39, guild-create-logic 6, guild-create-intent 24, player-load-guard 30, player-load-pending 17.
- **İzole game+db build:** 0 hata, 372 uyarı (değişmedi), değişen dosyalarda uyarı yok. Repoda CI yok; bu kanıtlar yerel ve test VM.
- **Enjeksiyon provası (game olmadan, geçici MariaDB, gerçek tablo tanımları, gerçek libsql):** `LOCK TABLES player.guild_member WRITE`
  + yalnız hedef metin için `KILL QUERY` → libsql `AMBIGUOUS errno 1317`, satırsız sonuç; aynı tablodaki başka sorgu öldürülmedi,
  kilit kalkınca gerçek sonucunu döndü; bağlantı aynı kaldı; sunucu tarafı `KILL CONNECTION` kilidi 1 ms'de bıraktı.
- **Runtime RB-21 (test VM, 2026-10-12): PASS.** BEFORE `3f37e9608` (game `9810b103…`, db `a48b15a5…`); AFTER exact
  `06b477febbcf7077bf5c8f7b3519963a45c8cb6d` (`src=archive dirty=0 policy=test-vm`, game `bce4878d…`, db `54b5f08e…`, önceki çift
  `.prev.20261012T164858Z.27515`). Kanıt `/root/acceptance/rb21/` (`SUMMARY.txt`). Fixture: hesap 5 (`pr2c`), `RB21Ana` (30),
  `RB21Alt` (31, lonca `RB21Guild` lideri), geçici GOD gmlist. Consistent yedekler `m2dev-20261012T163238Z`, `…164753Z`, `…165846Z`.

  | Senaryo | BEFORE | AFTER |
  |---|---|---|
  | Lonca üyesi var, enjeksiyon yok | ret 2, yang/71054 duruyor | ret 2 (normal engel korundu) |
  | Lonca SELECT'leri kesildi | 4 sorgu kesildi; **999**: empire 3 → 1, `change_empire` satırı, 71054 alındı, yang 600.000 → 100.000 | 1 sorgu kesildi (ilk hatada dönüş); **0**: `CHANGE_EMPIRE: guild check failed … errno=1317`, diyalog mesajsız kapandı; empire 3, yang 600.000 ve 71054 yerinde |
  | Lonca dağıtıldı, normal | — | **999**: empire 3 → 1, 71054 alındı, yang 100.000 |
  | Relog | — | yang 100.000, 71054 yok (kalıcı) |

  - BEFORE sonrası, AFTER'dan önce: hesap 5 `empire` 3'e döndürüldü, RB-21'in `change_empire` satırı silindi.
  - **Test kaynaklı diagnostikler:** core3 SQL hata defterinde `family=select.guild_member errno=1317 result=ambiguous` satırları
    (B2'de 4, A2'de 1) ve AsyncSQL `failed`/`recovered` syserr satırları yalnız kontrollü enjeksiyondan. `[SLOW-GAME]` görülmedi.
  - **Cleanup PASS:** fixture karakterleri, item (2), quest (36), hesap 5 slotları (`0,0,0,0`, empire 3), `change_empire` satırı ve
    gmlist 8/9 silindi; lonca 14 oyun içinden dağıtılmıştı. Fixture dışı `guild`/`guild_member`/`guild_grade`/`player`/`item`/`quest`/
    diğer `player_index`/`account` parmak izleri test öncesiyle aynı; hesap 5 depo kaydı değişmedi; temizlik sonrası normal client
    girişi (admin) PASS.
  - Hesap 5'in testten önceki tek karakteri `SbC1`, test başlamadan kullanıcı tarafından oyun içinden silindi (temizliğin parçası değil);
    başlangıç durumu `before/s00` kaydında ve yedeklerde.
  - Test sırasında test VM'de PR #34 çifti (`06b477feb`) kuruluydu; o an `main`'de değildi (merge `bae616586`).
- **Runtime'da kanıtlanmayanlar:** NOT_DELIVERED ve PERMANENT sınıfları üretilmedi (birim testi kapsıyor; runtime'da yalnız
  AMBIGUOUS 1317); `next_use_time` bekleme bayrağı yalnız oyun içi davranışla doğrulandı (A2'den sonra A3'te diyalog normal açıldı),
  B2 sonrası servis durdurulmuş DB'deki `quest` tablosunda bu bayrağın satırı görülmedi (A3 sonrası ayrıca bakılmadı) — DB kanıtı yok; boş slot ve pid 0 davranışı değişmediği
  için ayrıca test edilmedi.

## Bir dahaki sefere tuzaklar
- İmparatorluk hesap düzeyinde: fixture hesabında fixture dışı karakter olmamalı ya da hesap düzeyindeki değişim fixture etkisi olarak
  kaydedilip geri alınmalı. Claude test VM'de hesap açamıyor; izole `pr2b`/`pr2c` kullanılır.
- `/item` GOD istiyor (`common/length.h` GM sırası); geçici gmlist satırı GOD olmalı.
- `KILL QUERY` ile enjeksiyon: kilit tutan client çökerse MariaDB kilidi `SLEEP` sırasında ancak periyodik bağlantı kontrolünde
  (~5 sn) bırakıyor; çıkışta tutucu oturum sunucu tarafından `KILL CONNECTION` ile kapatılmalı. Kilit süresince `guild_member`'a dokunan
  her oturum (db ana thread'i dahil) bekler; yalnız boşta test VM'de.
- FreeBSD `sed -i` boş uzantı argümanı ister (`sed -i '' …`).
