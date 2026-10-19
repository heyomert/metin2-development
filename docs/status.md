# Durum

Kapsadığı commit: dal `fix/d24-guild-war-reservation-read` (`main` `64cec9847` + kod `25015f9b0` + bu docs commit'i), 2026-10-19. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 64cec9847..origin/main -- . ':!docs/status.md'` bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-17 d24: RUNTIME PASS, PR/merge bekliyor** — kod `25015f9b0`; iki rezervasyon SELECT'i `StartupRead` kuralıyla, ikisi de okunmadan hiçbir
  rezervasyon işlenmiyor. RB-29 BEFORE: iade sonraki açılışa kaldı, bekleyenler görünmedi; AFTER: aynı açılışta iade kaydı, çift kayıt yok.
  İade **kaydı** doğrulandı, teslim alma bu testte yok (RB-17). FATAL/BOUNDED/STOP runtime'da denenmedi. Kanıt `/root/acceptance/rb29/`.
- **Açık, d24 dışı:** A-27/D-8 (`Draw` kapatma + iade async atomikliği, bahis toplamları, `End`); **A-49** mükerrer rezervasyon kontrolü.
  **Kazanan ödemesi uçtan uca kanıtlanmadı → bahis sistemi production-ready değil** (A-27, release blocker).
- **MERGED:** d28 PR #41 (`c2d432f9e`), d23 PR #40 (`c5af6f48e`), #39 d2, #38 d21, #37/#36 2b, #35 d16, #34 g6, #33 d27 (A-43 açık).
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.

## Sıradaki (her adım ayrı etki analizi + onay; sıra 2026-10-13'te onaylandı)
1. d24 PR merge (onay) + kapanış. 2. **A-17 açılış/okuma kalanları**, her biri ayrı PR ve runtime kanıtı: g16, d9 (açılış + reload), d33;
yazma sonucu d12, g4, g9 → şema yönetimi + ilk migration → A-28 → A-46 (d16-b) → InnoDB + yük testi → D-8. A-27 denetimi
2b-1'den sonra, transaction gerektiren düzeltmeleri yük testinden sonra. A-48 yük testinde ölçülür.
Bağımsız, production öncesi: **A-41/A-40**, **A-35** + A-45, A-43 açıkları, A-49, Faz 3.6 panel gereksinimi (öncelik ayrı karar).
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- d24 merge; `RbG27M` (pid 43) fixture kalsın mı; geçici dosyalar (`/root/d24-test`, `/root/d28-test`, `/var/tmp/m2rb2{8probe,9probe,9after}`, `rb2{8,9}/tmpcheck`)
- Admin Panel (Faz 3.6) roadmap önceliği; 2b-3 (depo/mall item) önceliği; A-46 ürün kararı; A-18 ölçümü; `/root`'taki eski dosyalar
- `Start()` bağlantı döngüsü 6 başarısız denemeden sonra devam ediyor (Unverified aday); `heart_idle` fazladan pulse; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: runtime'da test edilen exact **`25015f9b02ac`** game/db çifti çalışıyor (henüz merge edilmedi). Rollback çifti
`.prev.20261019T094318Z.60583` = `e9538824037a` (= `main` sunucu kodu). Çökme dökümü açık. Fixture'lar silindi; `RbG27M` duruyor. Korunuyor:
`/root/{src,build,server-src}-{d74d5f055702,e9538824037a,25015f9b02ac}*`, `/root/acceptance/*`, `share/bin/.prev.*`, bütün yedekler.
Worktree `../metin2-development-a43` bu işte kullanımda (`fix/d24-guild-war-reservation-read`). Windows'tan önce `ssh bsd shutdown -p now`.
