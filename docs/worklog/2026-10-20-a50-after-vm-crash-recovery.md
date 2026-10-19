# A-50 RB-30 AFTER, PR #46 merge, VirtualBox çökmesi ve kurtarma

- **Tarih:** 2026-10-19 / 2026-10-20
- **Tür:** karar / ortam
- **Alan:** server-src, runtime
- **Durum:** Aktif
- **PR / commit:** [PR #46](https://github.com/heyomert/metin2-development/pull/46) merge `ccbb5d624` (head `ad71c568b`, ağaç `eb6ec921`)

## Problem / hedef
A-50 (game→db çerçeve bozulması, `2026-10-19-game-db-framing-rb30.md`) düzeltmesini test VM'de exact binary'lerle kabul etmek;
ardından test VM'in VirtualBox çökmesini veri kaybı olmadan teşhis edip geri getirmek.

## RB-30 AFTER Aşama 1 (A-50) — PASS, yalnız framing kapsamı
- Kurulan çift `ad71c568b8a3` (db `aadf26c9…`, game `2ab2c5db…`, `src=archive dirty=0`); önceki çift `.prev.20261019T154403Z.74916`
  (`25015f9b02ac`). Kapılar: canlı çift kopyasında installer ileri/geri provası, geçici MariaDB'de SbB1 dump geri yükleme provası.
- Normal açılış: 4 `SETUP` + auth, DB_FRAME 0, her `DB_LINK` satırında düşen/atılan bayt 0, aralıklar ayrık.
- Kesinti (VM 19:25:32–19:27:37, yalnız db `SIGTERM`, yalnız SbB1 çevrimiçi): core3'te 129 çerçeve, 3413 bayt bütün çerçeve olarak
  düştü (127 `PLAYER_COUNT`, `ITEM_SAVE` 52 B, `PLAYER_SAVE` 2853 B), yetim başlık yok. Yeniden bağlantı 5/5 ≈3 sn, 4 `SETUP` + auth,
  DB_FRAME / PeekPacket / bilinmeyen başlık 0, çöp quest satırı 0, aralık ataması 0, PID değişimi yok. Yeni db'nin oyuncu kaydı
  MySQL'e t=555 sn'de ulaştı (`save_player_ok=1`).
- **A-52 kanıtı:** kesintide `ITEM_SAVE` düştü, envanter konumu DB'de eski kaldı (item 50000223 pos 0), sonraki çıkış ve flush
  kurtarmadı. `QUEST_SAVE` hiç oluşmadı (diyalog flag değiştirmedi) → kaybı runtime'da kanıtlanmadı; `ITEM_DESTROY` dupe'u da.
- Temizlik: baseline birebir aynı (AUTO_INCREMENT dahil). Sonrasında admin giriş/çıkışının meşru etkileri: Wind Shoes 50000063
  socket1 54→43, Moon Elixir (E) 40000097 socket1 201731→201827 (aktif otomatik MP iksiri, `game/char_item.cpp:7383-7406`).
- Kanıtlamadığı: `QUEST_SAVE` düşme yolu, çok oyuncu, uzun kesinti, yarı açık TCP, db çökmesi (SIGKILL), production.
- Kanıt: `/root/acceptance/rb30/after/`, `*-after.out`.

## PR #46 merge
Head `ad71c568…` = test edilen kaynak; GitHub diff'i yerel exact diff ile aynı (927 satır); `--match-head-commit` ile merge;
merge commit `ccbb5d624` ağacı `eb6ec921` = head ağacı. Birim 39/39, mutasyon 26/26.

## VirtualBox çökmesi (2026-10-19 20:52:56 host)
- `VBox.log`: `WHvGetVirtualProcessorState … ERROR_NO_SYSTEM_RESOURCES (0xc000009a)` → `GURU_MEDITATION` (NEM/Hyper-V "snail mode").
- Host: `Resource-Exhaustion-Detector 2004` (yetersiz sanal bellek) 10-19'da 33 kez (15:53'ten; biri 20:50:55), 20:44'te chrome
  `0xe0000008`; önceki günler 10-08/13/14. Committed 60,5–62,4 GB / limit 63,75 GB; süreçlerin özel commit'i 23,6–25,3 GB, pool'lar
  ~3 GB, **≈34 GB atfedilemedi** (paylaşımlı bölüm/sürücü olabilir; Doğrulanmadı). Host 9,7 gündür açıktı.
- Guest diske yazmayı ~20:45 host'ta (VM 20:08) bırakmış: son metrik VM 20:08:30, VDI mtime 20:47:30; guru 7 dk sonra.
- Saat sapması: VirtualBox `TM: Giving up catch-up attempt` adımlarıyla birikti (toplam ≈2187–2188 sn ≈ 36,5 dk); guest'te `ntpd` yok
  (`rc.conf`). Açılışta saat host'tan alınıyor; sağlıklı host'ta 38 dk çalışmadan sonra fark +1,65 sn, büyümüyor.
- VirtualBox Power Off guru durumunda %20'de takıldı ("stopping"); taskkill kullanılmadı. Host yeniden başlatıldı (temiz, 6006→6005):
  commit 60,5 → 12,9 GB, atfedilemeyen 34 → 1,7 GB, 2004 uyarısı yok. VM yeniden başlatmadan sonra `poweroff` görünüyordu ve son durum
  zamanı 10-16 idi: çökme `.vbox`'a hiç yazılmamıştı.

## Kurtarma
- Önce çökme anının bit-bit kopyası: `C:\Users\mertw\VirtualBox VMs\M2DEV_FREEBSD151_ACCEPTANCE-preserve-20261019-guru\` (VDI SHA-256
  `427ec47f…`, `.vbox`, bütün `Logs`, `SHA256SUMS.txt`; salt okunur). VM açılınca VirtualBox logları döndürüp en eskisini siler.
- VM'i açmadan inceleme: VDI'deki UFS2'yi salt okunur okuyan küçük bir okuyucuyla (GPT → UFS2 → inode/dizin) log, kanıt, binary
  hash'leri, yedekler ve MariaDB dizini okundu. Kurulu çift ve rollback çiftleri, AFTER kanıtları, tutarlı yedekler (SHA-256 yan
  dosyalarıyla eşleşiyor) sağlam. Son MariaDB yazımı VM 19:52:57.
- Single-user açılış (gptboot `boot:` istemine `-s` → loader menüsü "Boot Single user" varsayılan; kök salt okunur, rc yok):
  `fsck -n` → yalnız 4 sahipsiz MariaDB geçici dosyası, 1 yanlış blok sayısı (core3 metrik logu), Faz 5 muhasebe. Bu açılışın diske
  yazmadığı kanıtlandı (orijinal VDI koruma kopyasıyla bayt bayt aynı).
- `fsck -p /` (SU+J günlüğü: 4 inode, 2 blok) → `fsck -p -f /` (Faz 5 SALVAGED, 1070 sızmış fragman) → `fsck -n -f` temiz. `fsck -y`
  gerekmedi.
- MariaDB elle, single-user'da: `--skip-networking --aria-recover-options=OFF --skip-slave-start`, `mariadbd-safe` olmadan. Aria
  kayıt kurtarması tamam (3 tablo), InnoDB redo LSN 3344158 → 3692368 (167 sayfa), tc.log kurtarması temiz; uyarı/hata yok.
  `player`, `player_index`, `item`, `quest`, `affect`, `safebox` için `CHECK TABLE` OK ve `CHECKSUM TABLE EXTENDED` hatasız (Aria
  `CHECK_TIME` metadata'sı güncellendi). Temiz kapanış.
- Veri karşılaştırması (taban: temizlik sonrası durdurulmuş anlık görüntü = 164328Z tutarlı yedeği anı): fixture ve izlenen bütün
  tablolar aynı. `item` farkı yalnız admin'in iki soketi (eski değerlerle hash tabana birebir dönüyor). **`affect` 14 → 12: iki satırın
  kimliği UNKNOWN.** Bilinen: db logunda admin girişinde `AFFECT_LOAD: count 5 PID 1`, şimdi admin'in 3 satırı var; tabandan sonra
  başka oyuncu oturumu yok (loginlog2 246 SbB1, 247 admin). Taban yalnız hash; satır içeren tek kaynak şifreli yedek (host'ta `age`
  yok), satır düzeyinde karşılaştırılmadı.
- Normal açılış (2026-10-20 01:05): MariaDB, db, auth, 4 çekirdek; 4 BOOT + 4 `SETUP` + auth, DB_FRAME 0, 8 ayrık blok, syserr boş,
  SQL hatası 0; saatlik sıcak yedek 01:17 `result=ok` (kurtarılmış durumun ilk yedeği).
- İşlem günlüksüz iki log tablosu ilk açılışta "crashed": `log.bootlog` (Aria `transactional=0`, game boot kaydında) ve `log.log`
  (MyISAM, 01:17 yedek dökümünde). MariaDB logunda yalnız `Checking table` var, onarımda yazılan `Recovering table` yok, `.BAK` yok,
  satırlar yerinde → **yalnız kontrol, onarım yapılmadı.** Diğer 13 işlem günlüksüz tablo çöken çalışmada hiç yazılmamış.

## Reddedilen yaklaşımlar
- Power Off takılınca taskkill: VDI yazımı sırasında süreç öldürme riski; host yeniden başlatması seçildi.
- Kurtarmayı yeni snapshot/disk kopyası üzerinde yapmak: çökme anı zaten koruma kopyasında; gereksiz.
- İlk MariaDB açılışını varsayılan ayarla (rc) yapmak: `aria_recover_options` varsayılanı tabloyu otomatik onarabilir.
- Özel yedek anahtarını VM'e taşıyıp şifreli yedeği orada açmak (affect satırları için): gizli bilgi taşınmaz.

## Bir dahaki sefere tuzaklar
- Guru meditation'da Power Off takılabilir; çökme anını VM'e dokunmadan kopyala, `VBox.log` açılışta döner.
- Host commit tükenmesi ani gelmiyor: önceki günlerde 2004 uyarıları vardı. Ucuz kontrol: `Get-WinEvent -FilterHashtable
  @{LogName='System';ProviderName='Microsoft-Windows-Resource-Exhaustion-Detector';StartTime=(Get-Date).AddDays(-1)}` ve
  `Win32_PerfFormattedData_PerfOS_Memory` (`CommittedBytes`/`CommitLimit`). Uyarı varsa VM'i kapat ya da host'u yeniden başlat.
- Çökmeden sonra işlem günlüksüz Aria/MyISAM tabloları ilk açılışta (bazen saatler sonra, ör. yedek dökümünde) kontrol edilir;
  varsayılan `*_recover_options` gerekirse onaysız onarır.
- VM saatine güvenme: zaman damgalarını host'la karşılaştır (`ntpdate -q`).
