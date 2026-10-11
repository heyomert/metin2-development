# Durum

Kapsadığı commit: `main` `45f98140c` (PR #30 merge, 2026-10-11). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 45f98140c..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **PR #30 MERGED** (`45f98140c`): **A-29 BİTTİ.** Lonca kurma için sunucuda tek kullanımlık niyet; RB-18 + RB-16 g11 PASS
  (exact commit `5158906f9`). Test VM game/db = `5158906f9` = `main`'deki A-29 kodu (server-src farkı yok).
- **A-41 açık, ölçülmüş yüksek öncelik:** tek bağlantıdan 10000 paketlik burst core3'te ≈100 ms tur / 14 geç pulse (kaynak hipotez).
  A-29'u engellemedi; production/public öncesi packet-abuse hardening kapsamında çözülecek.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-29 (PR #30), A-17 g11 (PR #28), g19 (PR #27), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. A-17 kalanı (d16/d27, g6, `QUERY_PLAYER_LOAD` sahipliği) → 2. 2b → 3. şema/migration (A-28)
→ 4. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-29 temizliği (fixture'lar, geçici VM dizinleri/script'ler, yerel dal); A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: quest/dil dosyaları = `main` `f151dd2da`. d29 fixture'ları temizlendi
(kanıt `/root/acceptance/gwb-test/cleanup`). Test VM game/db = `5158906f9` (A-29). A-29 fixture'ları
(`a29test` loncalar 6/7/8, `a29after` loncalar 9/10/11) ve `/root/acceptance/a29-{before,after}/` tutuluyor; temizlik onayla. `mark_0.tga` yuva 1'de bağlı olmayan test pikselleri. Windows'tan önce `ssh bsd shutdown -p now`.
Production'a kadar tutulan: `/root/acceptance/*`, `/root/a17-quest-prev`, `/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`,
`share/bin/.prev.*`, bütün yedekler.
