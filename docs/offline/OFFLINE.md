# Lucid Viewer — çevrimdışı (offline) ve güçlendirilmiş derleme

Bu değişikliklerle Lucid Viewer internete hiç bağlanmaz ve tüm kütüphaneler kaynak koddan, korumalarla derlenir.
Lisans: GPL v2 (JPEGView ile aynı).

## Kaynak koddaki değişiklikler

| Ne | Orijinal | Bu sürüm |
|---|---|---|
| Güncelleme kontrolü | Menüden GitHub API'sine sorar | Kod silindi, menüden kaldırıldı |
| Arka plan silme modeli | İlk kullanımda GitHub'dan indirilir (168 MB) | Kurulumun içinde gelir; yoksa sadece klasörü gösterir, indirme kodu silindi |
| Kurulum sırasında model indirme | Kurulum internetten indirir | Model kurulum dosyasının içinde, kurulum hiçbir şey indirmez |
| "Haritada göster" | Konumu OpenStreetMap'te açar | Koordinatları panoya kopyalar |
| Bilgi panelindeki konum bağlantısı | OpenTopoMap'te açar | Sadece metin, tıklanınca hiçbir şey açılmaz |
| `urlmon` (Windows indirme kütüphanesi) | Programa bağlı | Kaldırıldı |

Model dosyası çalışmadan önce her zaman SHA-256 ile kontrol edilir; farklı bir dosya kullanılmaz.

Dokunulmayanlar (zaten yerel çalışıyor): OCR (Windows'un kendi metin tanıması), ekran görüntüsü aracı, PrtScn
klavye kancası (sadece kısayolu eşleştirir, hiçbir tuşu kaydetmez), çökme dökümleri (`%APPDATA%\LucidViewer`,
hiçbir yere gönderilmez), Windows paylaşım menüsü (sadece "Paylaş"a basınca).

## Kütüphaneler

Repodaki hazır kütüphane dosyalarının hepsi silindi; repoda tek bir .dll/.lib yok. Eski kopyalar eski sürümlerdi
ve bilinen güvenlik açıkları vardı (libpng 1.6.40, libjpeg-turbo 2.1.91 beta, LibRaw 0.21.1, lcms 2.15, libjxl 0.9,
libheif 1.19). Artık hepsi her derlemede vcpkg ile kaynak koddan derleniyor:

- vcpkg sabit bir sürümde (commit `29718cf…`), yani her derlemede aynı kaynak kod gelir. Sürümler: libpng 1.6.59,
  libjpeg-turbo 3.2.0, libwebp 1.6.0, LibRaw 0.22.3, lcms 2.19.1, libjxl 0.12.0, libheif 1.23.7, libavif 1.4.2,
  zlib 1.3.2, dav1d 1.5.4, libde265 1.1.3.
- Özel ayar dosyası `packaging/vcpkg-triplets/x64-windows-hardened.cmake`: kütüphaneler de CFG, CET, ASLR, DEP ve
  yığın koruması (`/GS`) ile derlenir.
- WTL sabit bir commit'ten alınır, commit kontrol edilir.
- Visual C++ çalışma dosyaları Visual Studio'nun kendi klasöründen kopyalanır; her birinin Microsoft imzası kontrol
  edilir, imzasız olan varsa hazırlık durur.

## Hız

- PNG için zlib yerine zlib-ng (uyumlu mod): aynı fonksiyonlar, aynı sonuç, PNG açma %17–29 daha hızlı (burada ölçüldü,
  çıkan pikseller bire bir aynı). İşlemci özelliklerini çalışırken algılar, her x64 bilgisayarda çalışır.
- Tüm program optimizasyonu (/GL + tam LTCG) açık.
- Ağır kütüphaneler sadece gerektiğinde yüklenir; arka plandaki ekran görüntüsü işlemi onları hiç yüklemez.
- İsteğe bağlı PGO: `build.ps1 -Pgo`. Ölçüm: `tools\offline\bench.ps1` (orijinalle karşılaştırmak için `-Compare`).

## Programdaki güvenlik önlemleri

| Önlem | Ne işe yarar |
|---|---|
| DLL yükleme kuralları (`SetDefaultDllDirectories`, `/DEPENDENTLOADFLAG:0xA00`, uzak/düşük güvenilirlikli yerden DLL yasağı) | Aynı klasöre ya da İndirilenler'e bırakılan sahte bir DLL'in programa yüklenmesini engeller |
| CET (gölge yığın), CFG, ASLR, DEP | Bozuk bir resim dosyası bir açığı tetiklese bile saldırı kodu çalıştırmayı çok zorlaştırır |
| Pano verisi bulut panosuna gitmez | Kopyaladığın ekran görüntüleri/metinler Windows bulut panosuyla diğer cihazlara senkronlanmaz ve pano geçmişinden buluta yüklenmez |
| Panodan yapıştırmada boyut kontrolleri | Başka bir programın panoya koyduğu bozuk veri programı çökertmez ya da bellek okumaz |
| Windows Hata Raporlama dışı | Program çökerse bellek dökümü (ekran görüntüleri içerebilir) Microsoft'a gönderilmez |
| Kurulum sadece Program Files'a, yönetici izniyle | Normal kullanıcı yetkisindeki bir zararlı programın exe'yi değiştirmesi engellenir |
| Varsayılan `Shift+Del → cmd /c del` komutu kapatıldı | Dosya adındaki özel karakterlerle komut çalıştırma riski kalmadı; istersen ini dosyasından açabilirsin |
| Kalan web adresleri (güncelleme sayfası, harita) boşaltıldı | Programda tarayıcı açan ya da internete giden hiçbir yol yok |

Bilerek kalanlar:
- **PrtScn klavye kancası**: Windows'ta kısayol yakalamanın tek yolu. Kod sadece kısayol tuşlarını karşılaştırır,
  hiçbir tuşu saklamaz ya da yazmaz. İstemezsen `LucidViewer.ini` içinde `ScreenshotHotkey=` satırını boş bırakarak kapatabilirsin.
- **Ekranları ayrı ayrı kaydetme**: Çoklu ekranda her ekran `Ekranlar` klasörüne ayrıca kaydedilir. İkinci ekranda
  özel bir şey varsa o da kaydedilir; ayardan (`ScreenshotSaveMonitors=false`) kapatılabilir.
- **Ctrl+PrintScreen**: Hiçbir pencere açmadan tüm ekranı kaydeder (oyunlar için).

Studio'nun dışarıdan gelen resimleri işleyen kodu (QR okuma, akıllı seçim, rötuş, ayarlar) bozuk ve rastgele
girdilerle AddressSanitizer altında test edildi (`tests/StudioFuzz`). QR çözücü quirc, resmi kaynağın en güncel hali
artı bu testte bulunan iki düzeltme: özel hazırlanmış bir resim (birbirinden uzak üç küçük köşe işareti) quirc'in
sürüm tablosunun dışını okutuyordu; bozuk perspektif de tanımsız bir sayı dönüşümüne yol açıyordu. İkisi de kapatıldı,
geçerli QR kodlarının okunması değişmedi (`Studio/quirc/CHANGES-LucidViewer.txt`).

## Derleme hattının kontrolleri (`tools/offline/build.ps1`, GitHub'da da aynısı çalışır)

1. Program klasöründeki her DLL ya bu derlemede üretilmiş, ya Microsoft imzalı ya da vcpkg çıktısıyla bayt bayt aynı
   olmalı; değilse derleme durur.
2. Program ve DLL'leri hiçbir ağ kütüphanesini (urlmon, wininet, winhttp…) içe aktaramaz. `ws2_32` sadece RAW
   dosyalarını okurken kullanılan bayt sırası fonksiyonları (htons/ntohs/htonl/ntohl) için kabul edilir.
3. exe'de ASLR, yüksek entropili ASLR, DEP ve CFG yoksa derleme durur; DLL'lerde eksik varsa uyarı verir.
4. Model SHA-256 ile kontrol edilir.
5. Çıktı: sadece kurulum dosyası ve `SHA256SUMS.txt` (taşınabilir zip kaldırıldı; kurulum Program Files'a kurar).

GitHub iş akışının sadece okuma izni var, tüm eylemler commit'e sabitlenmiş, depo kimlik bilgisi saklanmaz.
Yayın yapan, winget ve web sitesi iş akışları, `site/`, `packaging/winget`, `.signpath` silindi.

## Kendi kontrolün için
Kurduktan sonra `C:\Program Files\Lucid Viewer` klasörünü Windows Defender ile tarayabilirsin
(sağ tık → Microsoft Defender ile tara). İstersen Windows Güvenlik Duvarı'nda `LucidViewer.exe` için giden
bağlantıları tamamen engelleyebilirsin; program internete hiç ihtiyaç duymaz.
