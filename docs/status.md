# Durum

Kapsadığı commit: `main` `705a41e7c` (PR #44 merge) + bu docs commit'i, 2026-10-19. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 705a41e7c..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-50 P0 / KRİTİK:** db kesintisinden sonra game→db akışı bozuluyor. `DBPacketHeader` bağlantı yokken gövdesiz başlık bırakıyor;
  RB-30'da db bir çekirdeğin `SETUP`'ını kaçırıp çöp işledi ve `quest`'e 6 çöp satır yazdı (temizlendi). Kod yok; düzeltme tasarımı
  onay bekliyor. **İşletim kuralı: db tek başına yeniden başlatılmaz**, bütün servis birlikte (`docs/monitoring.md` desync satırı).
- **A-51** (yeniden açılan db item ID aralıklarını tekrar dağıtabilir) ve **A-52** (kesintide kaybolan yazımlar) açık, A-50'ye bağlı.
- **A-27 A1** (RB-30 BEFORE durduruldu): yang oyunda düştü, bahis kayboldu, DB'ye yazıldığı kanıtlanmadı. A1/A3/A4/A5/A6 ve D1 beklemede.
- **Bahis sistemi production-ready değil** (A-27/D-8, A-49). **MERGED:** d24 PR #43 (`7de0e0c91`), d28 #41, d23 #40 ve öncekiler.
- **A-41 açık, ölçülmüş yüksek öncelik:** 10000 paketlik tek bağlantı burst'ü ≈100 ms tur / 14 geç pulse; production öncesi.

## Sıradaki (her adım ayrı etki analizi + onay)
1. **A-50** etki analizi + en küçük güvenli düzeltme (game: çerçeve tek çağrıda + `PHASE_DBCLIENT`'te tampon temizliği; db: çerçeve
doğrulaması) → birim/model testleri → RB-30 AFTER. 2. **A-51** (protokol: `SETUP`'ta aralık bildirimi). 3. **A-52** tasarımı.
4. A-27 bahis ekonomisi (A1, A3, A4, A5, A6, End). 5. A-17 kalanları (g16, d9, d33, d12, g4, g9) → şema yönetimi → InnoDB + yük testi.
Bağımsız, production öncesi: **A-41/A-40**, **A-35** + A-45, A-43, A-49, A-53 (düşük), Faz 3.6 panel gereksinimi.
Açık: A-47, A-48, A-43, A-44 (Unverified), A-45, A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30 (Unverified), A-15, A-16, A-20…A-26, T-3, T-4, `db.core`, A-14, A-12, CHECKPOINT, release yolu.

## Senden bekleyen kararlar
- A-50 düzeltme onayı; RB-30 script kapısı düzeltmeleri kalıcı mı (`rb30/script-changes.txt`); `RbG27M` (pid 43) fixture kalsın mı
- Geçici dosyalar (onaysız silinmez): `/root/d24-test`, `/root/d28-test`, `/var/tmp/m2rb2{8probe,9probe,9after}`, `rb2{8,9}/tmpcheck`, yerel `/tmp/ev-vm.txt`
- Admin Panel (Faz 3.6) önceliği; 2b-3 önceliği; A-46 ürün kararı; A-18 ölçümü; `Start()` bağlantı döngüsü (Unverified aday); binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: runtime'da test edilen exact **`25015f9b02ac`** game/db çifti çalışıyor (merge commit'inden derlenmedi; `main`'de sonrası yalnız
docs). Rollback çifti `.prev.20261019T094318Z.60583` = `e9538824037a`. RB-30 sonrası temiz başlangıç (4/4 `SETUP`, desync 0). Fixture'lar
silindi; `RbG27M` duruyor. Korunuyor: `/root/{src,build,server-src}-{d74d5f055702,e9538824037a,25015f9b02ac}*`, `/root/acceptance/*`,
`share/bin/.prev.*`, bütün yedekler. Worktree `../metin2-development-a43` (bu iş için `docs/rb30-framing`; yerel `fix/d24-…`,
`docs/d24-closeout` dalları duruyor). Windows'tan önce `ssh bsd shutdown -p now`.
