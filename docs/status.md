# Durum

Kapsadığı commit: `fix/a17-player-load-guards` (A-17 PR-A draft, `main` `ed27c1189` üstüne, 2026-10-11). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline ed27c1189..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-17 `QUERY_PLAYER_LOAD` PR-A (draft):** yükleme sahipliği (`LoginData` slotları, DB yolunda `account_id`), item/quest sonuçlarında
  pid (yeni iç paket `0x915D`/`0x915E`), PLAYER hata cevabı. Birim 30/30, game+db build temiz. **Runtime kabulü (RB-19) bekliyor;
  game ve db yalnız birlikte kurulur/geri alınır.** PR-B (pending state machine) ayrı karar. Yeni madde: A-42.
- **A-29 BİTTİ** (PR #30 `45f98140c`); test VM game/db = `5158906f9` (A-29 kodu, PR-A henüz kurulmadı).
- **A-41 açık, ölçülmüş yüksek öncelik:** tek bağlantıdan 10000 paketlik burst core3'te ≈100 ms tur / 14 geç pulse (kaynak hipotez).
  A-29'u engellemedi; production/public öncesi packet-abuse hardening kapsamında çözülecek.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-29 (PR #30), A-17 g11 (PR #28), g19 (PR #27), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. A-17 PR-A kabulü → PR-B kararı → d27 → g6 + d16 → 2. 2b → 3. şema/migration (A-28)
→ 4. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-42, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db `5158906f9` (A-29), quest/dil `main` `f151dd2da`. d29 ve **A-29 temizliği tamam:** `a29test`/`a29after` ve
loncalar 6–11 silindi (kanıt `/root/acceptance/a29-after/cleanup/`); `mark_index`'ten yalnız A-29 bağları kalktı, `mark_0.tga`
değişmedi (bağlı olmayan test pikselleri). Windows'tan önce `ssh bsd shutdown -p now`.
Production'a kadar tutulan: `/root/acceptance/*` (A-29 BEFORE/AFTER dahil), `/root/a17-quest-prev`, `/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`,
`share/bin/.prev.*`, bütün yedekler.
