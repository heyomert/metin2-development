# Durum

Kapsadığı commit: `main` `ccbb5d624` (PR #46 merge) + bu docs commit'i, 2026-10-20. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline ccbb5d624..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-50 ✅ CLOSED / RUNTIME PASS / MERGED (yalnız framing)**: PR #46 `ccbb5d624`, RB-30 AFTER Aşama 1 PASS. Production-ready değil.
- **A-51 sıradaki iş** (yeniden açılan db / kapanan peer item ID bloklarını tekrar dağıtabilir; çakışma kontrolü çalışmıyor; aynı ID
  sahibi sessizce değiştirir). İşletim kuralı sürüyor: **db tek başına yeniden başlatılmaz**, bütün servis birlikte.
- **A-52** (kesintide kaybolan yazımlar): `ITEM_SAVE` kaybı runtime'da kanıtlandı; tasarım A-27/D-8 ile ortak olay altyapısına bağlı.
- **Test VM 2026-10-19 guru meditation** (host commit tükenmesi, A-57) → kurtarıldı: dosya sistemi `fsck -p`, MariaDB Aria/InnoDB
  kurtarması, kritik tablolar OK, veri kaybı yok; **iki `affect` satırının kimliği UNKNOWN** (sayı admin oturumuyla tutarlı, satır
  düzeyinde kanıtlanmadı). Çökme anı kopyası host'ta korunuyor.
- **Bahis sistemi production-ready değil** (A-27/D-8, A-49). **A-41** ölçülmüş yüksek öncelik (production öncesi).

## Sıradaki (her adım ayrı etki analizi + onay)
1. **A-51** izole dal: kalıcı blok defteri + çekirdek kimliği + `BOOT`/`SETUP` protokolü + yeni item oluşturma ayrımı → birim testleri →
VM kabul testi (şema değişikliği ayrıca onaylı). 2. **A-52** tasarımı (A-27/D-8 ile). 3. A-27 bahis ekonomisi. 4. A-17 kalanları.
Bağımsız: **A-56** (`ntpd`, planlı tam yeniden başlatmada), A-54, A-55, A-41/A-40, A-35 + A-45, A-43, A-49, A-53, Faz 3.6.
Açık: A-47, A-48, A-44 (Unverified), A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30, A-15, A-16, A-20…A-26, T-3, T-4, A-14, A-12.

## Senden bekleyen kararlar
- `ntpd` açılışı (A-56) ve zamanı; MariaDB `*_recover_options` politikası (production-checklist V-1); host commit izleme (A-57)
- Geçici dosyalar (onaysız silinmez): `/root/a50-test`, `/root/{src,build,server-src}-{3a67f065c20a,ad71c568b8a3}*`, `/tmp/a50-w-*.txt`,
  `/tmp/rb30a-*.txt`, `/var/tmp/m2rb30a-restore`, `/var/tmp/m2rb29{after,probe}`, `/root/d24-test`, `/root/d28-test`; host:
  koruma kopyası `…\M2DEV_FREEBSD151_ACCEPTANCE-preserve-20261019-guru\` (8,7 GB), `~/.m2dev/recovered-from-crash-image-20261019/`
- Admin Panel (Faz 3.6) önceliği; A-46 ürün kararı; A-18 ölçümü; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: exact **`ad71c568b8a3`** game/db çifti (= merge ağacı) çalışıyor; rollback `.prev.20261019T154403Z.74916` = `25015f9b02ac`.
Kurtarılmış durumun ilk yedeği `m2dev-20261019T221700Z-hot`; son tutarlı yedek `164328Z` (çökmeden önce). Korunuyor: `/root/acceptance/*`,
`share/bin/.prev.*`, bütün yedekler. Worktree `../metin2-development-a43`. Windows'tan önce `ssh bsd shutdown -p now`.
