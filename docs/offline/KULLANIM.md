# Lucid Viewer — kullanım

Kişisel kullanım için, internete hiç bağlanmayan ekran görüntüsü ve görsel düzenleme programı
(Lucid Viewer / JPEGView tabanlı, GPL v2).

## Ekran görüntüsü
| Kısayol | Ne yapar |
|---|---|
| PrintScreen | Ekranı dondurur: alan seç, çiz, yazıyı kopyala, sabitle, kaydet, **Düzenle** |
| Shift+PrintScreen | Seçilen alandaki yazıyı direkt kopyalar |
| **Ctrl+PrintScreen** | Ekranın tamamını **anında** kaydeder, hiçbir pencere açılmaz (oyunlarda odak kaçmaz) |
| Ctrl+E (seçim ekranında) | Seçimi düzenleyicide açar |

- Ekran görüntüsü, Windows'un kendi aracından farklı bir yöntemle alınır (DXGI). Bu yöntem tam ekran oyunları da yakalayabilir.
- **İki veya daha fazla ekranda:** Her SS'de ekranlar ayrıca kendi tam çözünürlüğünde, kayıpsız PNG olarak
  `Resimler\Screenshots\Ekranlar` klasörüne kaydedilir. Kapatmak için ayarlarda `ScreenshotSaveMonitors=false`.

## Düzenleyici (görüntüleyicide Ctrl+Alt+E, başlangıç ekranında "Düzenleyici")
- **Seçim:** Dikdörtgen, Oval, Serbest (elle çizim), Akıllı.
  - Bulanıklaştır, Pikselleştir
  - Sil (arkasını çevreden doldurur), Kes, Saydam yap, Renkle doldur
  - Kopyala, Kırp, Ayrı kaydet, Seçimi ters çevir
- **Akıllı seçim / Bul:** Fotodaki fotoğrafları, tabloları, şemaları ve yazı bloklarını kendisi bulur. Tıkla, kopyala veya kaydet. "Hepsini ayrı dosyalara kaydet" de var.
- **QR ve link:** QR kodları (ters renkli ve küçük olanlar dahil) ve yazıdaki linkleri ile e-postaları bulur. Tıklayınca kopyalanır.
- **Yazı:** "Tüm yazıyı kopyala" (Windows OCR, Türkçe dil paketi yüklüyse Türkçe tanır).
- **Yazı ekle:** Resme tıkla ve yaz.
  - Yazı tipi, boyut, renk
  - Kalın, italik, altı çizili, üstü çizili
  - Kenar çizgisi, gölge, arka plan kutusu
  - "Fotodaki bir yazının stilini al"
- **Yazıyı değiştir:** Fotodaki bir yazı satırının üstüne dikdörtgen çiz.
  - Yazı tanınır; en yakın yazı tipi, boyutu ve rengi bulunur.
  - Metni düzenle, sonra Ctrl+Enter. İstersen "Sadece sil".
- **Çizim:** Kalem, ok, kutu, daire (renk, kalınlık, dolgu).
- **Ayarlar** (seçim varsa yalnızca seçili alana uygulanır):
  - Işık: pozlama, parlaklık, kontrast, vurgular, gölgeler, beyazlar, siyahlar, orta tonlar
  - Renk: sıcaklık, renk tonu, canlılık, doygunluk, ton kaydırma
  - HSL: 8 renk için ayrı ton, doygunluk ve parlaklık
  - Eğriler (RGB ve ayrı kanallar), Seviyeler (histogramla), Renk dengesi (gölge, orta ton ve vurgu için)
  - Detay: netlik, keskinlik, gürültü azaltma, pus giderme, bulanıklık
  - Efektler: vinyet, gren, siyah-beyaz, sepya, negatif, posterleştirme, eşik, opaklık
  - Otomatik düzeltme
- **Kısayollar:**

  | Kısayol | Ne yapar |
  |---|---|
  | Ctrl+Z / Ctrl+Y | Geri al / yinele |
  | Ctrl+C / Ctrl+X / Ctrl+V | Kopyala / kes / yapıştır |
  | Ctrl+S | Kaydet |
  | Ctrl+A | Tümünü seç |
  | Del | Seçimi sil |
  | Esc | Seçimi kaldır |
  | Fare tekerleği | Yakınlaştır |
  | Orta tuş veya Boşluk + sürükle | Kaydır |
  | Ctrl+0 / Ctrl+1 | Sığdır / %100 |

## Kırpma, perspektif ve bükme (düzenleyici, "Kırp" = C, "Bük" = B)

- **Köşeli kırp**: "Köşe sayısı" ile 3 ile 12 arası köşe seç (4 = dikdörtgen). Köşeleri resmin üzerinde istediğin yere
  sürükle; içini sürükleyerek hepsini birlikte taşı. Dışarıda kalan kısım saydam, beyaz ya da siyah olur. Saydamlık PNG
  ile korunur.
- **Perspektif**: dört köşeyi bir belgenin, tablonun ya da ekranın köşelerine taşı; uygulayınca eğik çekilmiş şey düz
  bir dikdörtgene dönüşür.
- **Bük / eğ**: dikey ve yatay perspektif, döndürme, yatay ve dikey eğme, yatay ve dikey bükme (yay şeklinde), ölçek.
  Önizleme anında görünür.
- Enter uygular, Esc vazgeçer, Ctrl+Z geri alır.

## Serbest kolaj (Ctrl+Alt+K, başlangıç ekranında "Yeni kolaj")
- Fotoğrafları istediğin yere koy. Çizgi, kutu veya ızgara zorunluluğu yok.
- **Düzenleme:**
  - Sürükle: taşı (sürüklenen fotoğraf öne gelir)
  - Köşeler: boyut (Shift: serbest oran)
  - Üstteki tutamaç: döndür (Shift: 15°)
- **Fotoğraf başına:** boyut, açı, opaklık, çerçeve ve rengi, köşe yuvarlaklığı, gölge, öne/arkaya, çoğalt, sil, yatay çevir.
- **Yerleşim:** "Serbest dağıt" fotoğrafları hafif açılarla dağınık yerleştirir. "Izgara" düzenli dizer.
- **Tuval:** 16:9, kare, dikey, A4 ve özel boyut. Arka plan rengi veya saydam. "Tuvali fotoğraflara sığdır".
- **Dışa aktarma:** Kaydet (PNG/JPG), Kopyala, Düzenleyicide aç. Dosyaları pencereye sürükleyip bırakabilir veya Ctrl+V ile yapıştırabilirsin.

## Renkler (tema)

Görüntüleyicide Görünüm > Tema menüsünden:
- **Koyu / Açık / Sistem**: genel tema.
- **Vurgu rengi**: Mavi, Turkuaz, Yeşil, Mor, Pembe, Kırmızı, Turuncu, Altın sarısı veya Windows'un kendi vurgu rengi.
  Seçili araçlar, düğmeler, anahtarlar ve kaydırıcılar bu renkte olur.
- **Arka plan tonu**: Nötr gri, Vurgu rengiyle tonlu (paneller hafifçe seçtiğin renge çalar) veya Siyah (sadece koyu temada).

Değişiklik hemen uygulanır; açık düzenleyici ve kolaj pencereleri de yeni renge geçer. Aynı ayarlar Ayarlar penceresinin
ilk sayfasında da var. Komut paletinde (Ctrl+Shift+P) "Vurgu rengi" yazarak da seçebilirsin.

## Düzenleyicide küçük kolaylıklar
- Araçların üzerine gelince alttaki durum çubuğunda ne yaptıkları ve kısayol harfleri yazar (örneğin Dikdörtgen: M).
- Durum çubuğunun sağında yakınlaştırma düğmeleri var: −, yüzde (tıklayınca ekrana sığdırır), +, Sığdır, 1:1.

## Gizlilik
Program internete bağlanmaz (ayrıntılar `OFFLINE.md` dosyasında). Konum gösterme ve harita özellikleri
kaldırıldı. Fotoğraftan konumu silme komutu duruyor.

## Lisans
Lucid Viewer (Cem Girgin) GPL v2 veya sonrası ile lisanslıdır ve JPEGView'a dayanır. Kütüphanelerin, QR çözücünün ve
modelin lisansları kurulum klasöründeki `licenses` klasöründe; Hakkında penceresinden de açılır.
