# Durum

Kapsadığı commit: `fix/a29-guild-create-intent` (A-29 draft PR, `main` `ad82acf6e` üstüne, 2026-10-11). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline ad82acf6e..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-29 draft PR** (`fix/a29-guild-create-intent`, `main` `ad82acf6e` üstüne): lonca kurma için sunucuda tek kullanımlık niyet
  (lonca NPC'si, mesafe < 1000, seviye ≥ 40, TTL 3 dk). BEFORE R1/R2/R3 runtime'da kanıtlandı; birim 24/24, mutant 7/7.
  **AFTER kabulü (RB-18, sınırlı spam testi dahil) bekliyor; merge yok.** Roadmap'e A-38…A-41 eklendi (A-40 telemetri, A-41 abuse).
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 g11 (PR #28), g19 (PR #27), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. A-29 AFTER kabulü → merge → 2. A-17 kalanı (d16/d27, g6, `QUERY_PLAYER_LOAD` sahipliği) → 3. 2b → 4. şema/migration (A-28)
→ 5. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db `57eff2d91` (`src=archive`, `dirty=0`) + quest/dil dosyaları = `main` `f151dd2da` runtime'ı. d29 fixture'ları temizlendi
(kanıt `/root/acceptance/gwb-test/cleanup`). A-29 BEFORE fixture'ları (`a29test`, loncalar 6/7/8) ve
`/root/acceptance/a29-before/` tutuluyor; temizlik onayla. `mark_0.tga` yuva 1'de bağlı olmayan test pikselleri. Windows'tan önce `ssh bsd shutdown -p now`.
Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`, `/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`,
`share/bin/.prev.*`, bütün yedekler.
