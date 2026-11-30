# Durum

Kapsadığı commit: dal `fix/a51-item-id-ledger` (PR #48, kod head `92a02cdba` + bu docs commit'i; taban `main` `6813c98d6`), 2026-11-30. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 6813c98d6..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **A-51 PR #48: kod + RB-31 VM kabulü PASS, merge onay bekliyor.** Kalıcı item ID defteri (`player.item_id_range`), çekirdek
  kimliği + nonce, BOOT/SETUP uzlaşması, `ITEM_CREATE`/`ITEM_ID_REFUSED`. VM'de tek çekirdek ve db-yalnız restart çakışmasız.
- **A-50 ✅ MERGED (yalnız framing)**, production-ready değil. **A-52** (kesinti yazımları) açık; A-27/D-8 ile birlikte tasarlanacak.
- **İşletim kuralı sürüyor: db tek başına yeniden başlatılmaz** (A-51 artık engel değil; A-52'nin kayıp yazımları yüzünden).
- **A-58:** VM açılışında servis kalkmayabiliyor (rc betiği eski PID'lere bakıyor); açılıştan sonra `service m2dev status`.
- **Bahis sistemi production-ready değil** (A-27/D-8, A-49). **A-41** ölçülmüş yüksek öncelik.

## Sıradaki (her adım ayrı etki analizi + onay)
1. PR #48 merge (onay) → 2. A-58 rc betiği düzeltmesi → 3. A-52 tasarımı (A-27/D-8 ile) → 4. A-27 bahis ekonomisi → 5. A-17 kalanları.
Bağımsız: A-59 (kozmetik log), A-56 (`ntpd`), A-57 (host commit izleme), A-54, A-55, A-41/A-40, A-35 + A-45, A-43, A-49, A-53, Faz 3.6.
Açık: A-47, A-48, A-44 (Unverified), A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30, A-15, A-16, A-20…A-26, T-3, T-4, A-14, A-12.

## Senden bekleyen kararlar
- PR #48 merge; `ntpd` açılışı (A-56) ve zamanı; MariaDB `*_recover_options` politikası; host commit izleme (A-57)
- Admin Panel (Faz 3.6) önceliği; A-46 ürün kararı; A-18 ölçümü; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM: exact **`92a02cdba`** (A-51, PR head) çalışıyor, migration uygulandı; rollback çifti `.prev.20261130T074438Z.5258` = `ad71c568b8a3`
(main kodu). Son tutarlı yedek `m2dev-20261130T075132Z`. 2026-11-30 temizliği: eski derleme/test dizinleri, geçici MariaDB dizinleri ve
eski `.prev` dizinleri silindi; korunanlar `/root/acceptance/*`, yedekler, `build-verify`, `build-baseline-*`, `m2dev-server-snapshot.tar.gz`.
Worktree `../metin2-development-a51` (bu dal). Windows'tan önce `ssh bsd shutdown -p now`.
