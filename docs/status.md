# Durum

Kapsadığı commit: `main` `249133cc6` + PR #37 dalı `fix/2b2-quest-save-ack` (kod `710f6d99c` + bu docs commit'i, 2026-10-16). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 249133cc6..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **PR #37 (draft): 2b-2 quest kısmı.** RB-24 BEFORE quest durum kaybını kanıtladı (kurulu `71423a5d6e6b`); AFTER exact
  `710f6d99c17a` PASS: DB eski değerdeyken relog son durumu yükledi, tekrar deneme ~421 sn aralıkla APPLIED, telemetri 0. Başarı
  yolunda yeni SQL/bekleme yok. A-47'nin geri kalanı (depo/mall item 2b-3, affect, sahipsiz silme), A-44, D-8 açık. Ready/merge onay bekliyor.
- **PR #36 MERGED** (`55ee9a8aa`): 2b-1 tamam (player/item önbelleği yazım onayı, RB-23 PASS); A-48 açık. 2b bütünüyle bitmedi.
- **MERGED (A-17):** PR #35 d16 (RB-22), #34 g6 (RB-21), #33 d27 SHRINK (A-43 açık), #32/#31 karakter yükleme (A-42 açık).
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 (PR #27, #28, #31, #32, #33, #34, #35), A-29 (PR #30), d25, 2a, 2b-1 (PR #36), depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. PR #37 ready + merge (onay); 2b-3 (depo/mall item) ayrı karar → 2. A-17 kalanları: triage, sonra
yazma sonucu (d28, d21, d2) ve açılış okuma hatası (g3, g16, d9, d23, d24, d33) → 3. şema yönetimi + ilk migration → A-28 → A-46
(d16-b) → 4. InnoDB + yük testi → D-8. A-27 denetimi 2b-1'den sonra, transaction gerektiren düzeltmeleri 4'ten sonra.
Bağımsız, production öncesi: **A-41/A-40** abuse ve telemetri, **A-35** + A-45 dil dosyaları, A-43 açıkları.
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- PR #37 ready + merge; 2b-2 geçici materyal temizliği; 2b-3 zamanlaması; A-48 ölçümünün yük testine bağlanması
- A-46 ürün kararı (eski arkadaş satırları silinsin mi taşınsın mı; A-28'e kadar); A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar ve `d16-wip.tar.gz`
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db **`710f6d99c17a`** (PR #37 dalı, `main`'de değil; önceki çift `.prev.20261016T195635Z.4441` = `71423a5d6e6b`),
quest `main` sürümü. Çökme dökümü açık (`dumpdev=AUTO`, `docs/build-and-run.md`). RB-23/RB-24 fixture'ları silindi (kanıt
`/root/acceptance/rb23/`, `rb24/`); `pr2c` boş. Geçici, silinmedi: 2b-2 WIP kaynak/build, `/root/d16-wip.tar.gz`, `/root/g6probe/`,
d27 LF materyali. Temiz worktree `../metin2-development-a43` dalı `fix/2b2-quest-save-ack`.
Windows'tan önce `ssh bsd shutdown -p now`. Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`,
`/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`, `share/bin/.prev.*`, bütün yedekler.
