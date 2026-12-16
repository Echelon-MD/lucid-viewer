# Lucid Viewer — test raporu

Lucid Viewer, çevrimdışı ve Studio değişiklikleri · 16 Aralık 2026 · Testler `tests/` klasöründe, herkes tekrar çalıştırabilir.

## Özet

| Alan | Sonuç |
|---|---|
| Birim testleri (Studio çekirdeği, ASan + UBSan) | **66 / 66 geçti** |
| Arayüz testi, düzenleyici (Wine) | **15 / 15 adım**, çökme yok |
| Arayüz testi, kolaj (Wine) | **4 / 4 adım**, çökme yok |
| Ekranları ayrı kaydetme | 3 çekim, **6 / 6 dosya** eksiksiz |
| Kötü niyetli pano verisi | **20 / 20 vaka** doğru (bozuk olanlar reddedildi, geçerliler yapıştırıldı) |
| Bozuk girdi testi (fuzzing) | Beş turda toplam ~29.000 deneme; bulunan **3 hata düzeltildi**, son turlar temiz |
| Kaynak kod güvenlik taraması | Ağ bağlantısı, kod enjeksiyonu, yetki yükseltme, telemetri: **0** |
| Kurulum dosyası | İnternetten hiçbir şey indirmiyor |

Bu testler sırasında bulunup düzeltilenler:
- QR çözücü (quirc): hazırlanmış bir resim tablo dışını okutuyordu; NaN değeri tam sayıya çevriliyordu.
- Çokgen seçim: çok büyük köşe koordinatında tanımsız sayı dönüşümü.
- QR taraması 4K ekran görüntüsünde ~1,2 s sürüyordu → büyütmeli geçiş sadece küçük görüntülere yapılıyor: **~0,2 s**
  (küçük kodlar yine bulunuyor, testi var).
- Varsayılan uygulamalar ayar sayfası eski adla ("Lucid Viewer") açılıyordu → "Lucid Viewer".
- Hiç çalışmayan güncelleme kodunda kalan "indirme sayfasını aç" satırı silindi.

## 1. İşlev testleri

**Birim testleri** (`tests/StudioUnit/run.sh`), her biri sonucu beklenen değerle karşılaştırır:

- Geometri: kırpma (taşan alan dahil), ölçekleme, 4 × döndürme = aynı görüntü, çevirme
- Seçimler: dikdörtgen, elips (alan hatası < %2), çokgen, NaN köşe, genişletme
- Rötuş: bulanıklaştırma sadece seçimde, pikselleştirme blokları, doldurma, silme (saydam), çevreden doldurma
  (ortalama hata < 12), seçimi ayırma
- Ayarlar: parlaklık, pozlama, kontrast, doygunluk -100 = gri, ters çevirme, eşik, posterize, opaklık 0,
  sadece seçime uygulama, otomatik ayar (soluk görüntüyü açar, neredeyse düz görüntüye dokunmaz), eğri
- Akıllı seçim (test sayfası): fotoğraf, şema, çizgili tablo, çizgisiz tablo, iki yazı bloğu; altısı da doğru türde
  ve doğru yerde (örtüşme > %70); tıklanan yerdeki bölge
- QR: sayfadaki 3 kod (Türkçe harfli adres, küçük Wi-Fi kodu, koyu zeminde açık kod), 90° döndürülmüş sayfa,
  boş sayfa, 4K görüntüde küçük kod ve konumu; metindeki web adresleri
- Kırpma/bükme: dönüşümsüz = aynı, düz dörtgen = normal kırpma, eğik dörtgen, alansız dörtgen reddi,
  3–12 köşeli kırpma, beyaz dış alan, perspektif, bükme, 90° döndürme yönü

**Arayüz** (Wine, gerçek pencere ve fare/klavye): dikdörtgen, oval, serbest seçim, kalem, ok, kutu, oval çizim,
seçimi silme, geri alma, akıllı seçim + fotoğrafa tıklama, kopyalama, yazı ekleme, köşeli kırpma, bükme paneli,
yakınlaştırma; kolajda fotoğraf sürükleme, ızgara, geri alma. Önceki turlarda ayrıca: QR, font eşleştirme, yazı
değiştirme, ayar kaydırıcıları, tema renkleri, monitör kaydı.

## 2. Güvenlik testleri

- **Kaynak taraması** (tüm program kodu): internet (HTTP, soket, indirme) 0 · kod enjeksiyonu 0 · yetki yükseltme 0 ·
  telemetri 0. Program başlatan çağrıların hepsi incelendi: klasör açma, Not Defteri'nde ayar dosyası, Windows ayar
  sayfaları, programın kendisi, kullanıcının kendi tanımladığı komutlar (varsayılanı kapalı) ve Hakkında'daki iki
  bağlantı (sadece tıklanırsa). Klavye kancası sadece ekran görüntüsü kısayolu için; tuş kaydetmez.
- **Kötü niyetli pano** (`tests/StudioTest/ClipboardAttack.cpp`): 10 bayt veri, sahte başlık boyutları, 4000×4000 diyen
  64 bayt, eksi/aşırı boyutlar, taşma yaratan 65536×65536, geçersiz renk derinlikleri, milyar renkli palet, maskesiz
  bitfields, RLE, bozuk ve boş PNG: hepsi reddedildi; geçerli 32 ve 24 bitlik görüntüler yapıştırıldı.
- **Fuzzing** (`tests/StudioFuzz/run.sh`, libFuzzer + AddressSanitizer + UBSan): QR tarama ve metin çözme, bağlantı
  bulma, akıllı seçim, maskeler (NaN/sonsuz koordinatlar dahil), bulanıklaştırma/pikselleştirme/çevreden doldurma,
  geometri, tüm ayarlar, köşeli/perspektif kırpma ve bükme. `regress_qr` düzeltilen QR hatasını her seferinde dener.
- **Korumalar** (derleme ayarlarında doğrulandı): DLL arama sırası kısıtlı, uzak/düşük güvenilirlikli yerden DLL yok,
  CET, CFG, ASLR, DEP; pano bulut senkronundan hariç (12 yer); çökme dökümü Microsoft'a gitmez. Derleme betiği 16 ayrı
  durumda durur (ağ kütüphanesi, kaynağı belirsiz DLL, eksik koruma, yanlış model, ...).
- **Kurulum**: indirme yok; yazdığı kayıt defteri anahtarları sadece dosya ilişkilendirme, "Birlikte aç", isteğe bağlı
  açılışta başlatma ve hata raporu hariç tutma; kaldırınca silinir.

## 3. Hız ve bellek

Test makinesi: 2 çekirdekli Intel Xeon 2.1 GHz (yavaş bir sunucu). Çoğu işlem tüm çekirdekleri kullanır; 6–8
çekirdekli normal bir bilgisayarda bu süreler yaklaşık 3–4 kat kısalır. 24 MP = 6000 × 4000 fotoğraf, 4K = 3840 × 2160
ekran görüntüsü. Bellek: işlemin görüntülerin üstüne geçici olarak kullandığı en yüksek miktar.

| İşlem | Süre | Ek bellek |
|---|---:|---:|
| Önizleme kopyası (24 MP → 1600 px) | 43 ms | 52 MB |
| Ayar kaydırıcısı önizlemesi (netlik + keskinlik dahil) | 102 ms | 85 MB |
| Ayarları uygula, 24 MP (ışık + renk) | 0,55 s | 412 MB |
| Ayarları uygula, 24 MP (netlik + keskinlik dahil) | 3,0 s | 595 MB |
| Ayarları uygula, 4K (netlik + keskinlik dahil) | 1,1 s | 236 MB |
| Otomatik ayar (hesap) | 31 ms | 45 MB |
| 90° döndür, 24 MP | 168 ms | 137 MB |
| Seçimi bulanıklaştır (fotoğrafın 1/5'i) | 441 ms | 238 MB |
| Seçimi pikselleştir | 178 ms | 229 MB |
| Seçimi sil, çevreden doldur | 98 ms | 143 MB |
| Akıllı seçim, 4K | 62 ms | 66 MB |
| QR tarama, 4K (önce ~1,2 s) | 105 ms | 93 MB |
| Bükme önizlemesi | 56 ms | 52 MB |
| Bükmeyi uygula, 24 MP | 0,69 s | 137 MB |
| Perspektif kırpma, 24 MP | 0,48 s | 118 MB |
| 6 köşeli kırpma, 24 MP | 91 ms | 136 MB |

PNG açma (zlib-ng ile, önceki ölçüm): ekran görüntüsü tipi %29, fotoğraf tipi %17 daha hızlı, pikseller aynı.

Yorum: kaydırıcılar ve önizlemeler 0,1 saniyenin altında, yani akıcı. En ağır iş, 24 MP fotoğrafa netlik ve
keskinlikle birlikte ayar uygulamak: tek seferlik ~3 s (bu makinede) ve geçici ~600 MB. 4K ekran görüntüsünde aynı iş
1,1 s ve 236 MB sürdü (ölçüldü).

## 4. Burada test edilemeyenler

Bu ortamda Windows ve Visual Studio yok. Bu yüzden şunlar gerçek bir bilgisayarda denenmeli (`CLAUDE.md`'deki
15 maddelik liste):

- Görüntüleyicinin (ana programın) Visual Studio ile derlenmesi ve açılış hızı (`tools/offline/bench.ps1`)
- Oyunda ekran görüntüsü, iki monitör, Windows OCR
- Kurulum ve kaldırma, tema menüsü, Hakkında penceresi

GitHub bağlanınca derlemeyi orada yaptırıp düzeltebilirim.

## Testleri yeniden çalıştırma (Linux / WSL)

```bash
tests/StudioUnit/run.sh          # birim testleri (g++, ImageMagick)
tests/StudioFuzz/run.sh 600      # bozuk girdi testi, 10 dakika (clang)
```
