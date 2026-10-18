# Durum

Kapsadığı commit: `main` `2df90a227` + PR #39 dalı `fix/d2-empire-select-commit` (kod `298bba8fb` + bu docs commit'i, 2026-10-18). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 2df90a227..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **PR #39 (draft): A-17 d2 imparatorluk seçimi.** RB-26 BEFORE oturum-DB ayrışmasını kanıtladı; AFTER exact `298bba8fb` PASS
  (aynı 1644'te oluşturma reddi, DB/game 0; hatasız seçim+oluşturma+relog) ve b2 güvenlik kapısı PASS. Client ve protocol değişmedi.
  Exploit kanıtlanmadı; D-8 ve diğer açıklar kapanmadı. Ready/merge onay bekliyor.
- **PR #38/#37/#36 MERGED:** d21 karakter silme (RB-25), 2b-2 quest (RB-24), 2b-1 (RB-23); D-8, A-47, A-44, A-24, A-25, A-46, D-5 açık.
- **MERGED (A-17):** PR #35 d16 (RB-22), #34 g6 (RB-21), #33 d27 SHRINK (A-43 açık), #32/#31 karakter yükleme (A-42 açık).
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 (PR #27, #28, #31, #32, #33, #34, #35), A-29 (PR #30), d25, 2a, 2b-1 (PR #36), 2b-2 quest (PR #37), d21 (PR #38), depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. (2b-1, 2b-2 quest bitti) → 2. **A-17 kalanları** (triage 2026-10-17; d21 bitti, d2 PR #39), sonra açılış/okuma
(d28 açılış SELECT'i, yazma değil; d23, g16, d33, d24, d9; g3 bugünkü veriyle etkisiz) → 3. şema yönetimi + ilk migration → A-28 → A-46
(d16-b) → 4. InnoDB + yük testi → D-8. A-27 denetimi 2b-1'den sonra, transaction gerektiren düzeltmeleri 4'ten sonra.
A-48 (yoğun hata modu performansı) 4'teki gerçek yük testinde ölçülür.
Bağımsız, production öncesi: **A-41/A-40** abuse ve telemetri, **A-35** + A-45 dil dosyaları, A-43 açıkları.
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- PR #39 ready + merge; d2 geçici build/test materyali temizliği
- 2b-3 (depo/mall item, A-47'nin kalanı) önceliği: otomatik sırada değil, ayrı karar
- Açılış okuma ailesi (d28, d23, g16, d33, d24, d9) için politika: zorunlu tablo okunamazsa süreç açılsın mı, açılmasın mı
- A-46 ürün kararı (eski arkadaş satırları silinsin mi taşınsın mı; A-28'e kadar); A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar ve `d16-wip.tar.gz`
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db **`298bba8fb10f`** (PR #39 dalı, `main`'de değil; önceki çift `.prev.20261018T095133Z.22606` = `3b1b961457b2`),
quest `main` sürümü. Çökme dökümü açık (`dumpdev=AUTO`); 2026-10-16 sıfırlanmasının nedeni bilinmiyor. RB-23…26 fixture'ları
silindi (kanıt `/root/acceptance/rb2[3456]/`); `pr2c` boş, imparatorluk 3. Geçici, silinmedi: d2 build/test (`/var/tmp/d2*`),
`/root/d16-wip.tar.gz`, `/root/g6probe/`, d27 LF materyali. Worktree `../metin2-development-a43` dalı `fix/d2-empire-select-commit`.
Windows'tan önce `ssh bsd shutdown -p now`. Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`,
`/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`, `share/bin/.prev.*`, bütün yedekler.
