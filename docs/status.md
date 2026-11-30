# Durum

Kapsadığı commit: `main` (PR #48 merge `3b71c8d93` + bulgu kuralı doküman commit'i), 2026-11-30. **Üzerine yaz, ekleme yapma**; en fazla ~25 satır.
Güncel mi? `git log --oneline 3b71c8d93..origin/main -- . ':!docs/status.md'` bu güncelleme dışında bir şey gösteriyorsa eski olabilir.

## Şu an
- **Çalışma kararı (2026-11-30): önce mevcut sorunlar, sonra özellik.** İş sırasında çıkan bulgu `change-impact.md` §6a ile
  kaydedilir ve sınıflandırılır; Admin Panel/özellikler Kritik/Yüksek açık konular kapanınca, önce mimari tasarımla.
- **A-58 (dal `fix/a58-stale-pids`, henüz commit'lenmedi):** rc betiği repoya alındı ve düzeltildi, `stop.py` yalnız kendi
  süreçlerine sinyal gönderiyor; sentetik test eski FAIL / yeni PASS. Bekliyor: PR, VM kurulumu, gerçek stop/start + açılış.
- **A-51 ✅ MERGED** (PR #48; RB-31 PASS). **A-50 ✅ MERGED (yalnız framing)**, production-ready değil.
- **A-52** (kesinti yazımları) açık; A-27/D-8 ile birlikte tasarlanacak.
- **İşletim kuralı sürüyor: db tek başına yeniden başlatılmaz** (A-52). **A-58 kurulana kadar:** VM açılışından sonra
  `service m2dev status` kontrol edilir.
- **Bahis sistemi production-ready değil** (A-27/D-8, A-49). **A-41** ölçülmüş yüksek öncelik.

## Sıradaki (her adım ayrı etki analizi + onay)
1. A-58 PR + VM doğrulaması → 2. A-52 tasarımı (A-27/D-8 ile) → 3. A-27 bahis ekonomisi → 4. A-17 kalanları.
Bağımsız: A-59 (kozmetik log), A-56 (`ntpd`), A-57 (host commit izleme), A-54, A-55, A-41/A-40, A-35 + A-45, A-43, A-49, A-53.
Açık: A-47, A-48, A-44 (Unverified), A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30, A-15, A-16, A-20…A-26, T-3, T-4, A-14, A-12.

## Senden bekleyen kararlar
- A-58 PR ve VM'de servis yeniden başlatma / VM yeniden açılışı; `ntpd` açılışı (A-56); MariaDB `*_recover_options`; A-57
- A-46 ürün kararı; A-18 ölçümü; binlog + PITR

## Ortam
Yerel commit'lenmeyenler: `serverinfo.py` (VM IP), `locale.cfg`, `metin2.cfg`, `client/mark/10_0.tga`. GM `admin`.
Test VM (kapalı): exact **`92a02cdba`** (A-51; main ile aynı kod), migration uygulandı; rollback çifti `.prev.20261130T074438Z.5258`
= `ad71c568b8a3`. Son tutarlı yedek `m2dev-20261130T075132Z`. rc betiği henüz eski (A-58 öncesi).
Worktree `../metin2-development-a51` (A-58 dalı). Windows'tan önce `ssh bsd shutdown -p now`.
