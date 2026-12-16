# Lucid Viewer'a önerilen değişiklikler

Cem, bu klasör senin Lucid Viewer'ının (`main`, commit `4ea8966`) üzerine yapılmış değişiklikleri içeriyor. Proje
senin; ad, simge, telif satırları, sürüm numarası ve kurulumun kimliği (AppId, yayıncı, adresler) seninkilerle aynı
bırakıldı. İstediğini alır, istemediğini atarsın.

**Derleme durumu:** Bu dal GitHub Actions'ta (windows-2025, Visual Studio 2026) x64 ve ARM64 için derlendi; senin
birim testlerin, bozuk dosya testlerin ve kurulum adımı geçti. Bu sırada bulunup düzeltilen iki şey:
- Kütüphaneler artık Control Flow Guard ile derlenmiş DLL'ler olduğu için, libpng'ye verilen CRT `longjmp` adresi
  geçerli bir çağrı hedefi sayılmıyordu; bozuk bir PNG programı kapatıyordu. `PNGWrapper.cpp` artık kendi
  `PngLongjmp` fonksiyonunu veriyor.
- ARM64: `zlib.lib` adı ve kurulumda x64'e özgü lisans klasörü.

Aynı Windows makinesinde gerçek programla ayrıca ölçülenler (windows-2025, 4 çekirdek):
- Açılış hızı (README yöntemi, 10 sıcak açılışın ortancası), senin 1.3.0 portable sürümünle yan yana: 2 MP JPEG
  83 / 76 ms, 24 MP JPEG 159 / 154 ms (tekrar ölçümde 164 / 168 ms), 24 MP PNG **353 / 541 ms**. Bellek aynı
  (180 / 201 / 178 MB). JPEG'de fark ölçüm gürültüsü içinde, PNG zlib-ng sayesinde ~%35 hızlı.
- Studio birim testleri (66) ve pano saldırı testleri (20) MSVC + AddressSanitizer ile geçti.
- 11 biçimden (JPEG, PNG, APNG, WebP, animasyonlu WebP, GIF, TIFF, BMP, TGA, ICO, AVIF) 660 bozulmuş dosya
  `/convert:png /silent` ile açıldı: 0 çökme, 0 donma.
- Microsoft Defender taraması: tehdit yok.

Ekran görüntüsü, düzenleyici, kolaj ve tema değişikliklerini Windows'ta elle denemedim; deneme listesi `CLAUDE.md`
içinde ("Test list").

## Nasıl bakılır

PR'ı GitHub'da açıp "Files changed" sekmesinden de bakabilirsin; beğenmediğin kısımları yorumla, düzeltirim.

## 1. Çevrimdışı (offline) çalışma

Ayrıntılar `docs/offline/OFFLINE.md` dosyasında.
- Güncelleme kontrolü (`UpdateCheck.cpp`, GitHub API) silindi, menüden kaldırıldı.
- Arka plan silme modeli artık indirilmiyor; kurulumun içinde geliyor, SHA-256 ile kontrol ediliyor.
- Konum özellikleri kaldırıldı: EXIF konum satırı, "haritada göster", Ctrl+Alt+L. "Konumu sil" duruyor.
- `urlmon` bağımlılığı kalktı.

## 2. Güvenlik

- Tüm görüntü kütüphaneleri kaynak koddan derleniyor (vcpkg, sabit commit, `tools/offline/prepare.ps1`). Repodaki
  eski hazır .dll/.lib dosyaları silindi; bilinen açıkları olan eski sürümlerdi (libpng 1.6.40, LibRaw 0.21.1 vb.).
- Kütüphaneler ve exe CFG, CET, ASLR, DEP ve `/GS` ile derleniyor (`packaging/vcpkg-triplets`).
- DLL yükleme güvenliği: `SetDefaultDllDirectories`, `ProcessImageLoadPolicy`, `/DEPENDENTLOADFLAG:0xA00`.
- Pano: DIB boyut kontrolleri, `CanUploadToCloudClipboard` (Windows bulut panosuna gitmez, `ClipboardPrivacy.h`).
- Kurulum yönetici olarak yapılıyor, çökme raporları Windows'a gönderilmiyor (WER dışlama).
- `UserCmd0` içindeki dosya silme örneği yorum satırı yapıldı.
- quirc'te fuzzing ile bulunan 2 hata düzeltildi (`src/LucidViewer/Studio/quirc/CHANGES-LucidViewer.txt`).

## 3. Yeni özellikler (Studio)

`src/LucidViewer/Studio/` altında, ATL/WTL'siz, ayrı modüller:
- Düzenleyici (Ctrl+Alt+E, ekran görüntüsünde "Düzenle" / Ctrl+E): dikdörtgen, oval, serbest ve akıllı seçim;
  bulanıklaştır, pikselleştir, sil (çevreden doldurur), kes, kırp, çizim, yazı ekle, yazı değiştir (yazı tipi
  tahmini), QR/bağlantı/metin kopyalama, Photoshop benzeri ayarlar (pozlama, eğriler, seviyeler, HSL...), geri al.
- Akıllı seçim: fotoğraf, tablo, diyagram ve metin bloklarını bulur.
- Çok köşeli kırpma ve yatay/dikey bükme (`StudioWarp`).
- Serbest kolaj (Ctrl+Alt+K).
- Ekran görüntüsünde her monitör ayrıca kayıpsız PNG olarak kaydediliyor (`Ekranlar` klasörü, arka planda).
- Oyunlar için anında tam ekran kayıt (Ctrl+PrintScreen, üst katman açılmaz).
- Görünüm > Tema: 8 vurgu rengi ve 3 arka plan tonu. Varsayılan (mavi, nötr) eskisiyle birebir aynı.

## 4. Hız

- Release x64: `/GL` + LTCG; isteğe bağlı PGO (`tools/offline/build.ps1 -Pgo`).
- zlib yerine zlib-ng (uyumlu mod): PNG açma %17–29 daha hızlı, pikseller aynı.
- x64'te codec DLL'leri gecikmeli yükleniyor; tepsi süreci hepsini bellekte tutmuyor.
- QR taraması büyük görüntülerde 4K için 1235 ms'den 213 ms'ye indi.
- Ölçüm: `tools/offline/bench.ps1 -Compare <eski exe>`.

## 5. Testler

Sonuçlar `docs/offline/TEST-RAPORU.md` dosyasında.
- `tests/StudioUnit`: 66 kontrol (`run.sh`).
- `tests/StudioFuzz`: libFuzzer + ASan + UBSan.
- `tests/StudioTest`: düzenleyici/kolaj penceresi ve 20 pano saldırı testi.
- `tests/StudioBench`: hız ölçümü.

## 6. Senin akışında değişenler (dikkat)

- **Hazır kütüphaneler ve `extras/scripts/build-*.bat` silindi.** x64 derlemek için önce `tools/offline/prepare.ps1`
  çalıştırılmalı (ilk sefer 30–60 dk).
- **Win32 yapılandırmaları artık derlenmez** (silinen hazır klasörlere bakıyorlar). ARM64'e dokunulmadı.
- **`.github/workflows/build.yml`:** Sadece x64 işinde "Get WTL" adımı yerine `prepare.ps1` (vcpkg önbellekli)
  geldi; derleme, testler, portable zip, kurulum, semboller, ARM64 ve release işi senin yazdığın gibi duruyor.
  `offline-build.yml` ek bir akış: elle başlatılır, ağ kütüphanesi ve DLL kökeni kontrollerini de yapar.
- `AboutDlg.cpp`'ye kütüphane lisanslarını açan bir bağlantı eklendi; `THIRD_PARTY_NOTICES.md` yeni kütüphanelerle
  güncellendi; kurulum lisans dosyalarını `{app}\licenses` içine koyuyor.
- Kullanım anlatımı (Türkçe): `docs/offline/KULLANIM.md`. Claude Code notları: `CLAUDE.md` (istemezsen silebilirsin).
