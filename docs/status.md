# Durum

Kapsadığı commit: `main` `c5af6f48e` (PR #40 merge) + bu docs commit'i, 2026-10-18. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline c5af6f48e..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-17 d23: CLOSED / RUNTIME PASS / MERGED** — PR #40, merge `c5af6f48e` (runtime'da test edilen kod `d74d5f055`). Başarısız lonca
  açılış okuması artık "0 lonca" değil; RB-27 BEFORE 7.654.321 → 300, AFTER 7.654.321 → 7.654.621 → 7.654.921. Kanıt `/root/acceptance/rb27/`.
  Açık: runtime `Load(guild_id)` + `TouchGuild`, `QueryRanking` (kod); oyunda uzun DB beklemesi Unverified; BOUNDED/FATAL VM'de denenmedi.
- **MERGED:** PR #39 d2 (RB-26), #38 d21 (RB-25), #37/#36 2b-2/2b-1 (RB-24/23), #35 d16, #34 g6, #33 d27 SHRINK (A-43 açık), #32/#31.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 (PR #27–#35, #38, #39, #40), A-29, d25, 2a, 2b-1, 2b-2, depo A-23/A-19, T-1/T-2, bahis quest'i.

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. **A-17 açılış/okuma kalanları**, her biri ayrı PR ve runtime kanıtı: **sıradaki teknik adım: A-17 d28 focused discovery** (salt
okuma); sonraki ilgili aday d24 (ayrı iş), sonra g16, d9 (açılış + reload), d33; yazma sonucu d12, g4, g9 → 2. şema yönetimi + ilk migration → A-28 → A-46 (d16-b) → 3. InnoDB +
yük testi → D-8. A-27 denetimi 2b-1'den sonra, transaction gerektiren düzeltmeleri 3'ten sonra. A-48 3'teki yük testinde ölçülür.
Bağımsız, production öncesi: **A-41/A-40**, **A-35** + A-45, A-43 açıkları, Faz 3.6 panel gereksinimi (öncelik ayrı karar).
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- `RbG27M` (pid 43, `pr2c` slot 1) fixture olarak kalsın mı, silinsin mi (silme kodunu kullanıcı girer, A-25)
- Admin Panel (Faz 3.6) roadmap önceliği; 2b-3 (depo/mall item) önceliği; A-46 ürün kararı; A-18 ölçümü; `/root`'taki eski dosyalar
- `Start()` bağlantı döngüsü 6 başarısız denemeden sonra devam ediyor (Unverified aday); `heart_idle` fazladan pulse; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: runtime'da test edilen exact **`d74d5f055702`** game/db çifti çalışıyor (merge commit'inden derlenmedi); merge edilen `main`'de
`d74d5f055` sonrası `server-src`/`tools` değişikliği yok. Önceki çift `.prev.20261018T153248Z.38582` = `298bba8fb10f`. Çökme dökümü açık (`dumpdev=AUTO`).
Fixture'lar silindi; `RbG27M` duruyor. Korunuyor: `/root/{src,build,server-src}-d74d5f055702*`, `/root/acceptance/*`, `share/bin/.prev.*`,
bütün yedekler. Temiz worktree `../metin2-development-a43` `main`'de. Windows'tan önce `ssh bsd shutdown -p now`.
