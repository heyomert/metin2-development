# Durum

Kapsadığı commit: `main` `7de0e0c91` (PR #43 merge) + bu docs commit'i, 2026-10-19. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 7de0e0c91..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-17 d24: CLOSED / RUNTIME PASS / MERGED** — PR #43, merge `7de0e0c91` (runtime'da test edilen kod `25015f9b`). İki rezervasyon listesi
  okunmadan hiçbir rezervasyon işlenmiyor; RB-29 AFTER aynı açılışta iade kaydı, çift kayıt yok. İade **kaydı** doğrulandı, teslim (RB-17)
  bu testte yok; FATAL/BOUNDED/STOP yalnız birim testi. Kanıt `/root/acceptance/rb29/`.
- **Bahis sistemi production-ready değil:** A-27/D-8 (`Draw` kapatma + iade async atomikliği, bahis toplamları, `End` kazanan ödemesi
  uçtan uca kanıtlanmadı; release blocker) ve **A-49** (mükerrer rezervasyon kontrolü) açık.
- **MERGED:** d28 PR #41, d23 PR #40, #39 d2, #38 d21, #37/#36 2b, #35 d16, #34 g6, #33 d27 (A-43 açık).
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.

## Sıradaki (her adım ayrı etki analizi + onay)
1. **A-27 lonca savaşı bahis ekonomisi** (2026-10-19 öncelik kararı, g16'nın önünde): önce salt-okunur keşif (bahis yang düşümü + INSERT +
iade, `Draw` penceresi, `End` hesabı ve toplamlar, async/AMBIGUOUS/yeniden başlatma, `item_award` teslimi, engine/bağlantı/transaction).
2. **A-17 açılış/okuma kalanları** (iptal değil, yalnız sıra): g16, d9 (açılış + reload), d33; yazma sonucu d12, g4, g9 → şema yönetimi +
ilk migration → A-28 → A-46 (d16-b) → InnoDB + yük testi → D-8. A-48 yük testinde ölçülür.
Bağımsız, production öncesi: **A-41/A-40**, **A-35** + A-45, A-43 açıkları, A-49, Faz 3.6 panel gereksinimi (öncelik ayrı karar).
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-27 keşif sonrası düzeltme sırası; `RbG27M` (pid 43) fixture kalsın mı; geçici dosyalar (`/root/d24-test`, `/root/d28-test`, `/var/tmp/m2rb2{8probe,9probe,9after}`, `rb2{8,9}/tmpcheck`)
- Admin Panel (Faz 3.6) roadmap önceliği; 2b-3 (depo/mall item) önceliği; A-46 ürün kararı; A-18 ölçümü; `/root`'taki eski dosyalar
- `Start()` bağlantı döngüsü 6 başarısız denemeden sonra devam ediyor (Unverified aday); `heart_idle` fazladan pulse; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: runtime'da test edilen exact **`25015f9b02ac`** game/db çifti çalışıyor (merge commit'inden derlenmedi); merge edilen `main`'de
`25015f9b` sonrası `server-src`/`tools` değişikliği yok. Rollback çifti `.prev.20261019T094318Z.60583` = `e9538824037a`. Çökme dökümü açık.
Fixture'lar silindi; `RbG27M` duruyor. Korunuyor: `/root/{src,build,server-src}-{d74d5f055702,e9538824037a,25015f9b02ac}*`, `/root/acceptance/*`,
`share/bin/.prev.*`, bütün yedekler. Worktree `../metin2-development-a43` (bu kapanış için `docs/d24-closeout`; yerel `fix/d24-…` dalı duruyor).
Windows'tan önce `ssh bsd shutdown -p now`.
