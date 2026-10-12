# Durum

Kapsadığı commit: `main` `ccd3c448b` (PR #33 merge) + bu docs commit'i (A-43 kararları, 2026-10-12). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline ccd3c448b..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **PR #33 MERGED** (`ccd3c448b`): A-17 d27 SHRINK, lonca liderliği devri. RB-20 runtime PASS (test edilen head `3f37e9608`),
  fixture cleanup ve normal client girişi PASS. d27'nin final çözümü değil: A-43 (a), (c), d27-b, D-8, R1–R5 açık, (b) uykuda.
  "Önce tüket + `item_award` iadesi" ve game tarafı pending (G) değerlendirildi, uygulanmadı (worklog `2026-10-12-guild-master-change.md`).
- **PR #32 / #31 MERGED:** A-17 karakter yükleme (bağlantı başına tek yükleme, sahiplik); açık A-42, `PLAYER_LOAD_FAILED` runtime UNVERIFIED.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 (PR #27, #28, #31, #32, #33), A-29 (PR #30), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. A-17 kalanları: **g6 + d16** → 2. 2b → 3. şema yönetimi ve ilk migration (`docs/engineering/db-standard.md` §7 adım 3–4)
→ 4. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-43, A-44 (Unverified), A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db `3f37e9608` (kod = `main` `ccd3c448b`; önceki çift `.prev.20261012T094512Z.18118`), quest `main` sürümü.
d27 fixture'ları silindi (kanıt `/root/acceptance/d27/cleanup/`). Kabul materyali tutuluyor: `/root/acceptance/d27/`, LF archive ve
`/root/{src,build}-3f37e96085c3-lf`, `build-d27-wip.*.log`. Temiz worktree: `../metin2-development-a43` (detached `ccd3c448b`).
Windows'tan önce `ssh bsd shutdown -p now`. Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`,
`/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`, `share/bin/.prev.*`, bütün yedekler.
