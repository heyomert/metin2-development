# Durum

Kapsadığı commit: `fix/d23-guild-startup-read` `d74d5f055` (kod) + bu docs commit'i, 2026-10-18. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline d74d5f055..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **d23 draft PR açık** (`fix/d23-guild-startup-read`, kod `d74d5f055`): lonca açılış okuması başarısızken db ana döngüye girmiyor,
  bekleyip gerçek durumu yüklüyor. RB-27 BEFORE kasayı 7.654.321 → 300 yaptı; **AFTER PASS** (→ 7.654.621 → 7.654.921). Kanıt
  `/root/acceptance/rb27/`. Oyunda uzun DB beklemesi Unverified; runtime `Load(guild_id)` + `TouchGuild`, `QueryRanking` açık aday.
- **MERGED:** PR #39 d2 (RB-26), #38 d21 (RB-25), #37/#36 2b-2/2b-1 (RB-24/23), #35 d16, #34 g6, #33 d27 SHRINK (A-43 açık), #32/#31.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.
- **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **`main`'de, production kurulumu yok:** A-17 (PR #27–#35, #38, #39), A-29, d25, 2a, 2b-1, 2b-2, depo A-23/A-19, T-1/T-2, bahis quest'i.

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. d23 PR merge kapısı → 2. **A-17 açılış/okuma kalanları**, her biri ayrı PR ve runtime kanıtı: d28 + d24 (A-27'ye bağlı), g16, d9
(açılış + reload), d33; yazma sonucu d12, g4, g9 → 3. şema yönetimi + ilk migration → A-28 → A-46 (d16-b) → 4. InnoDB + yük testi →
D-8. A-27 denetimi 2b-1'den sonra, transaction gerektiren düzeltmeleri 4'ten sonra. A-48 4'teki yük testinde ölçülür.
Bağımsız, production öncesi: **A-41/A-40**, **A-35** + A-45, A-43 açıkları, Faz 3.6 panel gereksinimi.
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- d23 PR merge; `RbG27M` (pid 43, `pr2c` slot 1) fixture olarak kalsın mı, silinsin mi (silme kodunu kullanıcı girer, A-25)
- 2b-3 (depo/mall item, A-47'nin kalanı) önceliği; A-46 ürün kararı; A-18 ölçümü; `/root`'taki listelenmemiş eski dosyalar
- `Start()` bağlantı döngüsü 6 başarısız denemeden sonra devam ediyor (Unverified aday); `heart_idle` fazladan pulse; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: game/db **`d74d5f055702`** (d23 branch, `main`'de değil; önceki çift `.prev.20261018T153248Z.38582` = `298bba8fb10f` =
`main` server kodu). Çökme dökümü açık (`dumpdev=AUTO`). Fixture'lar silindi; `RbG27M` duruyor. Korunuyor: exact
`/root/{src,build,server-src}-d74d5f055702*`, ara snapshot'lar `f51deec4bfea`/`fcda60fe6adf` (PR doğrulanana kadar), `/root/acceptance/*`,
`share/bin/.prev.*`, bütün yedekler. Temiz worktree `../metin2-development-a43` d23 branch'inde. Windows'tan önce `ssh bsd shutdown -p now`.
