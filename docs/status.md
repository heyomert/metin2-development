# Durum

Kapsadığı commit: `8fd483205` sonrası A-58/A-61 servis düzeltmesi ve RB-34, 2026-12-15.
Güncellik kontrolü için `git log --oneline "$(git log -1 --format=%H origin/main -- docs/status.md)..origin/main" -- . ':!docs/status.md'` çıktısına bak.

## Şu an
- **Panel ve yeni özellikler** için [Faz 2.4](roadmap.md) ve [A-64 x64 denetimi](engineering/mmorpg-modernizasyon-rehberi.md#a-64) zorunlu. RB-33 henüz çalıştırılmadı. Kritik/Yüksek açıklar kapanmalı, kalan orta/düşük işler için kullanıcı erteleme kararı vermeli.
- [Akış incelemesi](engineering/change-impact.md) §2a ile gereksizliği kanıtlanmayan adımları koru. Yeni bulguları §6a ile kaydet.
- **A-51** PR #48 birleşti, RB-31 geçti. A-50 yalnız çerçeve bütünlüğünü kapsıyor. [A-60](worklog/2026-12-14-kayit-ve-servis-denetimi.md) yerel, VM kabulü açık.
- **A-52 açık. db tek başına yeniden başlatılmaz.** Kesintide yeni ekonomik işlemler duracak, bekleyenler kalıcı kayıttan uzlaştırılacak. Yalnız yerel model var.
- [A-58/A-61](worklog/2026-12-15-a58-a61-servis-kabulu.md) RB-34 servis kabulü geçti. Yerel 33/33, FreeBSD yabancı PID, zaman aşımı, açılış, kilit ve kayıt kontrolü geçti. Kabul VM’sinde kurulu.
- **Bahis sistemi production-ready değil** (A-27/D-8, A-49). A-41 ölçülmüş yüksek öncelik.

## Sıradaki (her adım ayrı etki analizi ve onay)
A-60 eşya kayıtları, A-62 saat kararı, A-52 ve A-27 bahis ekonomisi, A-17 kalanları. A-63 oyuncu etkisi doğrulanmadı.
Bağımsız: A-65 (hareket), A-66 (ekran görüntüsü), A-59 (kozmetik log), A-56 (`ntpd`), A-57 (host commit izleme), A-54, A-55, A-41/A-40, A-35 + A-45, A-43, A-49, A-53.
Açık: A-47, A-48, A-44 (Unverified), A-46, A-42, A-28, A-38, A-39, A-34, A-36, A-37, A-30, A-15, A-16, A-20…A-26, T-3, T-4, A-14, A-12.

## Senden bekleyen kararlar
- Şema geçişi, A-56, MariaDB `*_recover_options` ve A-57 ayrı onay bekliyor.
- A-46 ürün kararı; A-18 ölçümü; binlog + PITR

**Ortam.** VM 15 Aralık’ta düzgün kapatıldı, 4 GiB ve 4 vCPU. A-51 `92a02cdba` üzerine yalnız servis ve yedek betikleri değişti.
Geri dönüş çifti `.prev.20261130T074438Z.5258` = `ad71c568b8a3`. Son tutarlı yedek `m2dev-20261130T075132Z`. Önceki betikler VM’de `/root/a58-20261215/prev`.
Windows kapatılmadan önce VM düzgün kapatılır. [İşletim belgesi](build-and-run.md).
