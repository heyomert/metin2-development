# Durum

Kapsadığı commit: dal `fix/d27-guild-master-shrink` (draft PR, taban `main` `74f65a109`, 2026-10-12). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 74f65a109..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **d27 SHRINK draft PR** (`fix/d27-guild-master-shrink`): yüzük tek silme, compare-and-set devir, lonca filtreli dereceler,
  kendine devir reddi, ACK'te `Load()` yerine DB'den doğrulanmış yenileme. Birim 39/39, izole game+db 0 hata, qc 0. **Runtime
  RB-20 koşulmadı** (kurulum + fixture ayrı onay). d27 final değil: iade/sonuç korelasyonu, erken bayraklar, çift kullanım, d27-b,
  D-8, R5 → A-43.
- **PR #32 MERGED** (`172f1c097`): A-17 PR-B-lite, bağlantı başına tek karakter yüklemesi. Runtime PASS (RB-01/02/06/11).
- **PR #31 MERGED** (`67a9f0d81`): A-17 yükleme sahipliği; RB-19 PASS, `PLAYER_LOAD_FAILED` runtime UNVERIFIED; açık A-42.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 yükleme (PR #31, #32), A-29 (PR #30), A-17 g11 (PR #28), g19 (PR #27), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. d27 RB-20 kabulü → merge → g6 + d16 → 2. 2b → 3. şema/migration (A-28)
→ 4. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-42, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- d27 RB-20: kurulum onayı ve fixture'a 71099 teslim yöntemi (GM `/i` ya da DB item satırı)
- A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db `c5c20caa3` (kod = `main` `172f1c097`), quest/dil `main` `f151dd2da`; d27 kurulmadı. PR #31/#32, d29 ve A-29
temizlikleri tamam (kanıtlar `/root/acceptance/*`, tutuluyor). **d27 geçici dosyaları (silinmedi):** VM `/root/d27-wip.tar.gz`,
`/root/src-d27-wip/`, `/root/build-d27-wip/` + `build-d27-wip.*.log`, `/root/qc-d27-wip/`; yerel scratchpad `d27-wip.tar.gz`.
Windows'tan önce `ssh bsd shutdown -p now`. Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`,
`/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`, `share/bin/.prev.*`, bütün yedekler.
