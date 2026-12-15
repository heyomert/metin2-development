# Mevcut akışları koruyarak MMORPG modernizasyonu

- **Tarih:** 2026-12-14
- **Tür:** araştırma / karar önerisi
- **Alan:** client-src / server-src / db / runtime
- **Durum:** Taşındı → [Modernizasyon rehberi](../engineering/mmorpg-modernizasyon-rehberi.md)
- **PR / commit:** —

## Problem / hedef
Yeni teknoloji seçimlerini çalışan oyun davranışına, kayıt bütünlüğüne ve ölçülebilir ihtiyaca bağlamak.

## Kök neden / kanıt
A-52'de yeniden bağlantı ve kaydın kesinleşmesi ayrı olaylar. AzerothCore'un incelenen sürümünde de işlem kuyruğa verildikten sonra başarı gönderiliyor. Yerel A-51 incelemesinde süre ölçümü sistem saatine bağlı çıktı (A-62). Client 9Ex ile eski cihaz sorgusunu birlikte kullanıyor (A-63). Kaynak satırları ve sürüme sabitlenmiş bağlantılar rehberde.

## Reddedilen yaklaşımlar
Tüm sistemi tek geçişte yenilemek hata kaynağını ayırmayı zorlaştırır. Eski ve yeni yazıcıları aynı ekonomi üzerinde eşzamanlı çalıştırmak ikinci etki üretebilir.

## Çözüm
Kararları yan etkisiz karşılaştırma, tek yetkili kayıt yolu, sürümlü kural ve kesinti testleri önerildi. Belge değişikliğinin oyun, paket, şema, kurulum ve derlemeye etkisi yok. İki bulgu yol haritasında açık.

Akış incelemesi [etki analizine](../engineering/change-impact.md) (§2a), PR şablonuna ve `AGENTS.md` kurallarına alındı. Gereksizliği gösterilemeyen adım korunur. Güvenilirliği şüpheli bir işleme bağımlı yeni geliştirme, temel sorun açıklığa kavuşana ve varsa kusur giderilip doğrulanana kadar bekler.

## Doğrulama
239 listelenmiş quest statik tarandı. Gerçek C++ karar fonksiyonuyla üç normal süre beklentiyi karşıladı. İki yapay saat sıçramasında karar tersine döndü. A-63 için API sözleşmesi kaynakla karşılaştırıldı. VM, gerçek DB, client kabulü ve yük testi çalıştırılmadı.

## Bir dahaki sefere tuzaklar
Saniye farkını alan fonksiyonun tek başına testi, çağıranın doğru saati kullandığını göstermez. Yeni sürümde saat kaynağı da sınanmalı.
