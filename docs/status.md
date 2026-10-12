# Durum

Kapsadığı commit: `main` `e80cebd2f` (PR #35 merge) + bu docs commit'i, 2026-10-13. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline e80cebd2f..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **PR #35 MERGED** (`e80cebd2f`): A-17 d16 karakter seçiminde isim değiştirme, RB-22 runtime PASS (test edilen kod
  `1a10c04c4`, BEFORE `06b477feb`), temizlik sonrası normal giriş PASS. A-17 d16 çağıran işi kapandı; A-45, A-46 ayrı aday, açık.
- **PR #34 MERGED** (`bae616586`): A-17 g6 imparatorluk değiştirme, RB-21 runtime PASS (test edilen kod `06b477feb`, BEFORE
  `3f37e9608`): lonca SELECT'i başarısız olunca `ChangeEmpire` fail-closed 0; normal loncalı ret ve normal 999 korundu.
- **PR #33 MERGED** (`ccd3c448b`): A-17 d27 SHRINK. A-43 (a), (c), d27-b, D-8, R1–R5 açık, (b) uykuda.
- **PR #32 / #31 MERGED:** A-17 karakter yükleme (bağlantı başına tek yükleme, sahiplik); açık A-42, `PLAYER_LOAD_FAILED` runtime UNVERIFIED.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 (PR #27, #28, #31, #32, #33, #34, #35), A-29 (PR #30), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. **2b** kaydetme sonucu ve önbellek durumu (A-44 kapsamda; A-27, A-43 (a), D-8 buna dayanıyor) → 2. A-17 kalanları: triage, sonra
yazma sonucu (d28, d21, d2) ve açılış okuma hatası (g3, g16, d9, d23, d24, d33) → 3. şema yönetimi + ilk migration → A-28 → A-46
(d16-b) → 4. InnoDB + yük testi → D-8. A-27 denetimi 2b'den sonra, transaction gerektiren düzeltmeleri 4'ten sonra.
Bağımsız, production öncesi: **A-41/A-40** abuse ve telemetri, **A-35** + A-45 dil dosyaları, A-43 açıkları.
Açık: A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-46 ürün kararı (eski arkadaş satırları silinsin mi taşınsın mı; A-28'e kadar); A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar ve `d16-wip.tar.gz`
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db **`1a10c04c4`** (PR #35, `main`'de; önceki çift `.prev.20261012T205231Z.34774`), quest `main` sürümü.
RB-21 ve d16 fixture'ları silindi (kanıt `/root/acceptance/rb21/`, `/root/acceptance/d16/`); `pr2c` boş. d16 src/build dizinleri
silindi; kabul archive'ı ve build log'ları duruyor. Geçici, silinmedi: `/root/d16-wip.tar.gz`, `/root/g6probe/`, d27 LF materyali.
Temiz worktree `../metin2-development-a43` `main`'de (detached).
Windows'tan önce `ssh bsd shutdown -p now`. Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`,
`/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`, `share/bin/.prev.*`, bütün yedekler.
