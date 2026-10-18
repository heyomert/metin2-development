# Durum

Kapsadığı commit: `main` `c2d432f9e` (PR #41 merge) + bu docs commit'i, 2026-10-19. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline c2d432f9e..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-17 d28: CLOSED / RUNTIME PASS / MERGED** — PR #41, merge `c2d432f9e` (runtime'da test edilen kod `e9538824`). Açılışta rezervasyon
  ancak bahisleri okunduktan sonra kapatılıyor/tutuluyor; RB-28 BEFORE 10.000 bahis kalıcı iadesiz, AFTER iki iade. Kanıt `/root/acceptance/rb28/`.
  **Bahis sistemi bununla production-ready değil:** `Draw` async iade penceresi, bahis toplamları ve `End` (A-27/D-8) ile d24 açık.
- **A-17 d23: CLOSED / RUNTIME PASS / MERGED** — PR #40 (`c5af6f48e`). Açık: runtime `Load(guild_id)` + `TouchGuild`, `QueryRanking`.
- **MERGED:** PR #39 d2, #38 d21, #37/#36 2b-2/2b-1, #35 d16, #34 g6, #33 d27 SHRINK (A-43 açık), #32/#31.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. **A-17 açılış/okuma kalanları**, her biri ayrı PR ve runtime kanıtı: d24 (rezervasyon SELECT'leri), g16, d9 (açılış + reload), d33;
yazma sonucu d12, g4, g9 → 2. şema yönetimi + ilk migration → A-28 → A-46 (d16-b) → 3. InnoDB + yük testi → D-8. A-27 denetimi
2b-1'den sonra, transaction gerektiren düzeltmeleri 3'ten sonra. A-48 3'teki yük testinde ölçülür.
Bağımsız, production öncesi: **A-41/A-40**, **A-35** + A-45, A-43 açıkları, Faz 3.6 panel gereksinimi (öncelik ayrı karar).
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- Sıradaki A-17 işi; `RbG27M` (pid 43, `pr2c` slot 1) fixture olarak kalsın mı; geçici dosyalar (`/root/d28-test`, `/var/tmp/m2rb28probe`)
- Admin Panel (Faz 3.6) roadmap önceliği; 2b-3 (depo/mall item) önceliği; A-46 ürün kararı; A-18 ölçümü; `/root`'taki eski dosyalar
- `Start()` bağlantı döngüsü 6 başarısız denemeden sonra devam ediyor (Unverified aday); `heart_idle` fazladan pulse; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: runtime'da test edilen exact **`e9538824037a`** game/db çifti çalışıyor (merge commit'inden derlenmedi); merge edilen `main`'de
`e9538824` sonrası `server-src`/`tools` değişikliği yok. Önceki çift `.prev.20261018T200920Z.47438` = `d74d5f055702`. Çökme dökümü açık
(`dumpdev=AUTO`). Fixture'lar silindi; `RbG27M` duruyor. Korunuyor: `/root/{src,build,server-src}-{d74d5f055702,e9538824037a}*`,
`/root/acceptance/*`, `share/bin/.prev.*`, bütün yedekler. Temiz worktree `../metin2-development-a43` (bu kapanış için `docs/d28-closeout`). Windows'tan önce `ssh bsd shutdown -p now`.
