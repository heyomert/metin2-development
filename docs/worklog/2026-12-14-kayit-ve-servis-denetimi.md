# A-60 ve A-61 doğruluk incelemesi

- **Tarih** 2026-12-14
- **Tür** inceleme
- **Alan** server-src, server, runtime
- **Durum** Aktif
- **PR / commit** İncelenen taban `3b71c8d93`, yerel `d4bf17b22` ve commit edilmemiş A-58 betikleri.

Bu kayıt yerel inceleme ve testleri anlatır. A-58/A-61 servis dosyaları ve A-60 düzeltmesi bu belgeyle ana dala alınmadı.

## Problem ve etki
A-51'de eşya oluşturma reddedildikten sonra tekrar kayıt çıkabiliyor. A-58'de eski PID denetimi servis başarısını kanıtlamıyor.
Bu kaydın etkisi düşük. Sadece belgeler ve önerilen inceleme sırası değişti. Her iki bulgunun düzeltmesi ayrı etki analizi ve onay gerektiriyor.

## Kök neden ve kanıt
- A-60. `server-src/src/game/input_db.cpp:2081–2097` ret geldiğinde `SetSkipSave(true)` ve `SetNewID(false)` çağırıyor.
  `item.cpp:1038–1044` yeni bir gecikmeli kaydı önlüyor. `item_manager.cpp:425–475,503` önceden kuyruğa giren kaydı yine gönderiyor.
  `item.cpp:968–971,1585,1598` zamanlayıcıdan doğrudan kayıt yapabiliyor. `db/ClientManager.cpp:1641–1651,1686–1702,2605–2616`
  aynı çekirdekten gelen yazımları süreç belleğindeki ret kaydıyla engelliyor. DB süreci değişirse bu ikinci koruma kaybolur.
- A-61. `server/start.py:25–40,61–132` başlatma hatasını döndürüyor ama çağıran sonucu kullanmıyor. `deploy/freebsd/rc.d/m2dev:67–72`
  PID dosyası oluşunca başarı dönüyor. Aynı dosyada 75–89 arasında durdurma zaman aşımının son komutu `echo`.

## Reddedilen yaklaşımlar
`SkipSave` için genel erken dönüş normal çıkışta bekleyen son kaydı engelleyebilir. `game/char_item.cpp:491–492` ve
`game/safebox.cpp:40–41` işareti son kayıt öncesinde de ayarlıyor. Ret durumu ile geçici kayıt bastırma ayrı değerlendirilmelidir.

## Çözüm
A-60 ayrı dalda (`codex/a60-item-refusal`). A-61 için aşağıdaki işletim değişikliği aynı PID sözleşmesini kullanan A-58 ile birlikte değerlendirildi.

## A-61 etki analizi
- Sunucu işletimi ve yedek kararı yüksek riskli. `start.py`, `stop.py`, rc ve yedek denetimi aynı sürümde kurulmalı.
  Başlatma ve kapatma sırasında yalnız süreç listesi ve PID dosyası okunur. Oyun döngüsü, paketler, DB şeması,
  mevcut kayıtlar, client, quest, ekonomi, yetkiler ve SQL değişmez. Yeni ağ trafiği veya sürekli çalışan servis yok.
- Riskler yanlış sürece sinyal, eksik servise ikinci örnek, geçici boş PID listesi, çekirdekler bitmeden db kapanması,
  konsol SIGHUP'ı ve kısmi servisin durmuş sayılması. Beklenen adlar channels.py kaynağından gelir.
  PID ve program birlikte doğrulanır. Eksik ya da çelişkili gözlemde başarı verilmez. Tek makinede tek kurulum varsayımı sürer.
- Sadece status dönüşünü değiştirmek `backup/m2dev-backup.sh:112` kontrolünü tersine çevirir.
  Tutarlı yedek için açık bir durdu kanıtı gerekir. Eski rc ile yeni yedek önce kurulursa kontrol reddetmelidir.
  Geri dönüş sırası önce eski rc ve betikler, sonra eski yedek. Migration yok.
- Eski PID, yabancı süreç, eksik kanal, DB yokluğu, tüm süreçler, zaman aşımı, sinyal hatası ve yedek kapısı
  sentetik olarak sınanır. Durum satırı ve dönüş kodu panel için kanıt. PID canlılığı oyun hazır olma kanıtı değildir.
  Gerçek FreeBSD açılışı, SIGHUP, temiz kapanış, RB-01/02/06 ve tutarlı yedek kabulü yerel kapsam dışında.

## Doğrulama
- MSVC, C++20. Kaynaktan aynen alınan `HandleItemIDRefused`, `Save`, `DelayedSave`, `FlushDelayedSave`, `SaveSingleItem`,
  `StopTimerBasedOnWearExpireEvent` gövdeleri, sahte item çevresi ve paket sayacıyla çalıştırıldı. Her senaryoda başlangıçta
  bir CREATE gönderildi. Ret sonrasında sıradan Save ile 0 paket, önceden bekleyen kayıt ve sahibi olan eşyada 1 SAVE,
  sahipsiz durumda 1 DESTROY, etkin giyim süresi zamanlayıcısı durdurulunca 1 SAVE görüldü.
- Python `start.py` ana fonksiyonu bellek içi dosya ve sahte süreçlerle çalıştırıldı. 0/6, 5/6 (db yok), 6/6 durumlarının
  hepsinde başarı mesajı ve PID dosyası oluştu. Bash'te `m2dev_stop` için durdurucu başarısız, süreç kontrolü sürekli canlı,
  30 tur bekleme hızlandırılmışken zaman aşımı mesajı ve fonksiyon dönüşü 0 görüldü.
- Geçici testler repo dışında. VM kapalı. Gerçek DB yazımı, veri kaybı, doğal çakışma sıklığı ve FreeBSD rc dönüş kodu Unverified.

## Yerel düzeltme sonrası
`server/service_state.py` kanal planını, PID'leri, program adını ve FreeBSD'de çalıştırılabilir dosya yolunu
birlikte kontrol ediyor. [FreeBSD procstat](https://man.freebsd.org/cgi/man.cgi?query=procstat&sektion=1) binary
çıktısı yerelde temsilî satırlarla sınandı. Gözlem başarısız olursa tam duruş varsayılmıyor. Başlatma ve kapatma
aynı kilidi kullanıyor. Süreçlerin ayrı oturumda başlaması korunurken rc başlatıcının dönüşünü bekliyor.
`tools/acceptance/test_service.py` 14/14 geçti. Bash'te dört rc işlevinin 0–3 dönüşleri 16/16 geçti.
Yedek kontrolü 0 sonucunda ilerledi, 1–3 sonuçlarında durdu. VM'deki kurulu dosyalar değişmedi.
PID kontrolü ve sinyal iki ayrı sistem çağrısı. Arada PID değişimi ve eşzamanlı bakım işlemleri bu testlerle dışlanmaz.
