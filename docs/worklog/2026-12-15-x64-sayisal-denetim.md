# Panel ve özellik geliştirmesinden önce x64 denetimi

- **Tarih:** 2026-12-15
- **Tür:** karar
- **Alan:** client-src / server-src / db / build
- **Durum:** Taşındı → [A-64](../engineering/mmorpg-modernizasyon-rehberi.md#a-64), denetim açık
- **PR / commit:** —

## Problem / hedef
Yeni yönetim servisi, panel ve oyun özellikleri mevcut sayı, adres ve kayıt hatalarını devralmamalı.

## Kök neden / kanıt
`server-src/src/game/dungeon.h:17,204` açıkça 32 bit kimlik seçiyor. Öte yandan
`server-src/src/game/questmanager.cpp:1608,1623` Lua önbelleğinde adresi işaretçi olarak taşıyor.
Bu iki kullanım farklı güvenceler gerektiriyor. Yerel mimari ön kontrolü ve upstream değişiklikleri A-64'te.

## Reddedilen yaklaşımlar
Tüm alanları genişletmek kayıt ve paket biçimlerini gereksiz yere değiştirebilir.
Başarılı x64 derlemesi, hesap ve dönüşümlerin tüm sınır değerlerinde doğru çalıştığını göstermez.

## Çözüm
Faz 2.4 tamamlanmadan Faz 3 ve Faz 4 geliştirmesi başlamaz. Her alan için koruma, izleme veya düzeltme
kararının dayanağı A-64'e kaydedilir. Doğrulanmış kusurlar düzeltilip yeniden sınanır.

## Doğrulama
Düşük riskli belge değişikliği. Kural, yol haritası, etki analizi ve [RB-33](../engineering/regression-baseline.md#rb-33)
bağlantıları kontrol edildi. Oyun kodu, paket, şema ve çalışma ortamı değişmedi. RB-33 henüz çalıştırılmadı.
