# Durum

Kapsadığı commit: dal `fix/d27-guild-master-shrink` (PR #33 draft, head `3f37e9608` + bu docs commit'i; taban `main` `74f65a109`, 2026-10-12). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 74f65a109..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **d27 SHRINK, PR #33 (draft), RB-20 runtime PASS** (exact head `3f37e9608`, test VM 2026-10-12): normal devirde yüzük
  BEFORE 2 / AFTER 1 kez tüketildi; ACK'te `Load()` yok, seviye/exp korunuyor; client relogsuz; dört çekirdek senkron; bayat istek
  `not applied`; relog + R3 kalıcı; fixture dışı parmak izleri aynı. Kilit kaynaklı 2 db syserr satırı test yan etkisi. Açık:
  A-43 (a, b, **c** runtime'da görüldü, d27-b, D-8, R1–R5); runtime'da kanıtlanmayanlar worklog'da. Merge ve cleanup ayrı onay.
- **PR #32 MERGED** (`172f1c097`): A-17 PR-B-lite, bağlantı başına tek karakter yüklemesi. Runtime PASS (RB-01/02/06/11).
- **PR #31 MERGED** (`67a9f0d81`): A-17 yükleme sahipliği; RB-19 PASS, `PLAYER_LOAD_FAILED` runtime UNVERIFIED; açık A-42.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 yükleme (PR #31, #32), A-29 (PR #30), A-17 g11 (PR #28), g19 (PR #27), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. d27 merge (onay) → cleanup (onay) → g6 + d16 → 2. 2b → 3. şema/migration (A-28)
→ 4. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-42, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- d27: PR #33 merge; cleanup (gmlist 5/6/7, `D27Lead/Heir/Peer`, lonca 13, VM build/src dizinleri, archive'lar)
- A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db **`3f37e9608`** (PR #33, `main`'de değil; önceki çift `.prev.20261012T094512Z.18118`), quest `change_guild_master`
PR #33 sürümü (önceki `/root/acceptance/d27/quest-prev/`). **d27 fixture duruyor:** gmlist 5/6/7 (GOD), `D27Lead/Heir/Peer`
(pid 27–29), lonca 13 `D27New`; kanıt `/root/acceptance/d27/`. Geçici: VM `/root/{src,build}-d27-wip`, `{src,build}-3f37e96085c3`
(CRLF) ve `-lf`, archive'lar, `/root/qc-d27-wip/`; yerel scratchpad. PR #31/#32, d29, A-29 temizlikleri tamam.
Windows'tan önce `ssh bsd shutdown -p now`. Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`,
`/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`, `share/bin/.prev.*`, bütün yedekler.
