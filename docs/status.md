# Durum

Kapsadığı commit: `fix/a17-player-load-pending` (PR-B-lite draft, `main` `494d5df10` üstüne, 2026-10-12). **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 494d5df10..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-17 PR-B-lite (PR #32, draft):** bağlantı başına tek karakter yüklemesi; ek seçim sessizce düşer, `PLAYER_LOAD_FAILED` bağlantıyı
  kapatır. **Runtime PASS** (RB-01/02/06/11, exact `c5c20caa3`, kod `d4c918a28`); FAILED yolu kod + 17/17 birim. **Merge kararı bekliyor.**
- **PR #31 MERGED** (`67a9f0d81`): A-17 `QUERY_PLAYER_LOAD` sahipliği ve sonuç bağlama. Test edilen kod `b83e1ad53`, runtime'da
  test edilen dal `6a3f361aa`, son head `489a5ced1` (sonrası yalnız docs). RB-19 PASS; `PLAYER_LOAD_FAILED` runtime UNVERIFIED.
  Game ve db yalnız birlikte kurulur/geri alınır. Açık: ITEM/QUEST/AFFECT hata cevapları, A-42.
- **A-29 BİTTİ** (PR #30 `45f98140c`).
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 yükleme (PR #31), A-29 (PR #30), A-17 g11 (PR #28), g19 (PR #27), d25, 2a, depo A-23/A-19, T-1/T-2, bahis quest'i (PR #29).

## Sıradaki (her adım ayrı etki analizi + onay)
1. PR-B-lite kabulü → d27 → g6 + d16 → 2. 2b → 3. şema/migration (A-28)
→ 4. InnoDB. Production/public öncesi: **A-27** ekonomi atomikliği, **A-35** Türkçe paritesi, **A-40/A-41** telemetri ve abuse.
Açık: A-42, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-27'nin başlangıcı; A-18 ölçümü; test VM `/root`'taki listelenmemiş eski dosyalar
- `heart_idle` fazladan pulse; binlog + PITR; uzun ad taşması; freetype; DPI; A-1 hile politikası; F-1; G-3, G-4

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db `c5c20caa3` (PR #32, `main`'de değil), quest/dil `main` `f151dd2da`. PR #32 fixture'ı `plptest`
(pid 26) ve `/root/acceptance/player-load-pending/` merge sonrasına kadar tutuluyor. **PR #31 temizliği tamam:** `rb19test`
fixture'ı silindi (kanıt `/root/acceptance/player-load-rb19/`, tutuluyor). d29 ve **A-29 temizliği tamam:** `a29test`/`a29after` ve
loncalar 6–11 silindi (kanıt `/root/acceptance/a29-after/cleanup/`); `mark_index`'ten yalnız A-29 bağları kalktı, `mark_0.tga`
değişmedi (bağlı olmayan test pikselleri). Windows'tan önce `ssh bsd shutdown -p now`.
Production'a kadar tutulan: `/root/acceptance/*` (A-29 BEFORE/AFTER dahil), `/root/a17-quest-prev`, `/root/pr2-acceptance-20261010`, `/root/outage-d29.sh`,
`share/bin/.prev.*`, bütün yedekler.
