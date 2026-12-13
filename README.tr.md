# linux-explorer

[![English](https://img.shields.io/badge/English-0969da?style=for-the-badge)](README.md)

**Linux için Windows 7 Gezgini ve Denetim Masası**

Bu proje Windows 7 Gezgini’ni Qt 6 ve KDE Frameworks ile Linux’a taşır.
Aero arayüzünü [libAeroQt](https://gitgud.io/atmk/libaero-qt) sağlar.
Kopyalama, taşıma ve çöpe gönderme işlemlerini Dolphin’in de kullandığı
[KIO](https://invent.kde.org/frameworks/kio) yürütür. Denetim Masası Gezgin’in içinde açılır.
Masaüstünün tamamında aynı görünüm için [AeroThemePlasma](https://github.com/aeroshell-desktop/aerothemeplasma) kullanabilirsin.

## Bu sürümde neler var?

<img src="docs/screenshots/computer.png" alt="Gezgin’in Bilgisayar penceresi" width="820">

### Bilgisayar ve gezinme

- Bilgisayar penceresi sabit diskleri, çıkarılabilir depolama aygıtlarını, taşınabilir aygıtları,
  ağ konumlarını ve diğer aygıtları gruplar. Başlığa tıklayarak grubu açıp kapatabilirsin.
- Kutucuklar, başlıklar ve kapasite çubukları Windows 7’nin ölçülerini ve aralıklarını kullanır.
  Sürücü adları ve boyutlar da Windows 7 biçiminde gösterilir. Örneğin `Yerel Disk (sda2)` ve `0,98 TB`.
- Ayrıntılar bölmesinde çalışma grubu, işlemci ve bellek bilgileri görünür. Sürücü seçtiğinde
  kullanılan alanı, boş alanı, toplam boyutu ve dosya sistemini görürsün.
- Gezinti bölmesinde Sık Kullanılanlar, Kitaplıklar, Bilgisayar ve Ağ bulunur. Buradan Giriş,
  Galeri, Masaüstü, İndirilenler, Son Yerler ve belge, müzik, resim ve video kitaplıklarına ulaşabilirsin.
- Win+E varsayılan olarak Bilgisayar’ı açar. Giriş sayfasıyla başlamak için **Düzenle →
  Klasör ve arama seçenekleri → Genel** bölümündeki **Dosya Gezgini’ni Giriş’te aç** seçeneğini etkinleştir.
- Giriş sayfasında Hızlı erişim klasörleri, sık kullanılan dosyalar ve Gezgin’de açtığın son
  25 yerel dosya görünür. Bir dosyaya sağ tıklayarak onu sık kullanılanlara ekleyebilirsin.
  Klasör Seçenekleri’ndeki gizlilik ayarlarından kaydı durdurabilir veya sık kullanılanları koruyarak geçmişi temizleyebilirsin.
- Galeri, Resimler klasörü ve alt klasörlerindeki resimleri değişiklik tarihine göre yeniden eskiye sıralar.
  **Klasörleri yönet** ile resimleri taşımadan kaynak ekleyip çıkarabilirsin. Aya göre filtreleyebilir,
  arama yapabilir veya Ctrl tuşuyla fare tekerleğini kullanarak küçük resimleri boyutlandırabilirsin.

### Sekmeler ve dosya işlemleri

- Uzak bir dosyaya sağ tıklayıp **Online only > Keep offline** ile salt okunur
  bir kopya kaydedin. Bağlantı yokken **File > Offline files** klasörünü açın.
  **Available offline** menüsünde kopyayı yenileyebilir veya yalnızca yerel
  kopyayı silebilirsiniz. Yenileme elle yapılır. Değişikliklerinizi başka bir
  dosyaya kaydedin. KIO sağlayıcısı gereklidir.
- Yerel dosyaları seçip **Share with > Nearby sharing** üzerinden eşleşmiş,
  çevrimiçi bir KDE Connect cihazına gönderin. **Pair a device** eşleştirme
  uygulamasını açar. İki cihazda da KDE Connect kurulu olmalıdır.

- Adres çubuğunda bir üst klasöre orta tuşla tıklayarak onu yeni sekmede açabilirsin.
  Dosyaları üst klasöre sürükleyerek kopyalayabilir, taşıyabilir veya bağlantı oluşturabilirsin.
  Dar pencerelerde ilk ok gizlenen üst klasörleri listeler.
- Sekmeler sığmadığında **+** yanındaki ok tüm sekmeleri listeler. Seçimi sürüklerken tuttuğun
  öğenin simgesi ve dosya sayısı görünür.
- **Klasöre kopyala** ve **Klasöre taşı** komutlarında açık sekmelerden, Hızlı erişim’den veya
  klasör seçiciden hedef belirleyebilirsin. KIO bu işlemleri geri almayı destekler.
- Geri ve İleri düğmeleri son konumların filtrelerini, seçimlerini ve kaydırma konumlarını hatırlar.
  Sekmeler Galeri’de seçilen ayı da saklar. Üst klasöre çıktığında ayrıldığın klasör seçilir.
- **Dosya → Son kapatılan sekmeler** veya sekmenin sağ tık menüsü üzerinden bir sekmeyi geçmişi
  ve filtresiyle geri açabilirsin. Her pencere son 25 sekmeyi saklar. **Kapatılan sekmeleri temizle**
  ilgili pencerenin listesini siler. Bir sekmeye sağ tıklayarak solundaki veya sağındaki sekmeleri kapatabilirsin.
- Adres çubuğu tırnak içindeki yolları ve geçerli klasöre göre yazılan yolları kabul eder.
  WSL’de bir Windows yolu yapıştırabilir veya dosya, klasör ya da sekme için
  **Windows yolu olarak kopyala** komutunu kullanabilirsin. Dönüşümü `wslpath` yapar.

### Arama ve özellikler

- Arama kutusu `kind:image`, `ext:pdf`, `size:>10MB` ve `date:week` filtrelerini tanır,
  son aramaları hatırlar. **File Contents (scan)** okunabilir metni
  kio-extras ile tarar. **Index only** yalnız Baloo kapsamını arar.
  KRunner, Başlat ve Run7 ile Belgeler, Masaüstü ve İndirilenler içindeki
  dosya adlarını paylaşır. En az 3 karakter gerekir. Klasör başına en fazla
  12.000 dosya veya yaklaşık 120 ms taranır. İlk 20 sonuç döner.
- Ayrıntılar görünümünde oluşturulma ve erişim tarihlerini gösterebilir, bu sütunlara göre sıralama ve gruplama yapabilirsin.
- Özellikler’deki **Ayrıntılar** sekmesi KFileMetaData üzerinden resim boyutlarını, medya etiketlerini,
  süreyi ve belge sayfa sayısını gösterir. **Özelleştir** klasör şablonunu ve simgesini,
  **Güvenlik** erişim listesini (`getfacl`), **Önceki Sürümler** ise Snapper anlık görüntülerini sunar.
- Disk kullanımı görünümü klasör veya sürücüde en çok yer kaplayan öğeleri kapasite çubuğuyla gösterir.
- Git depolarında simgelerdeki turuncu rozet değiştirilen, yeşil rozet hazırlama alanına eklenen,
  gri rozet ise izlenmeyen dosyaları belirtir.
- Sağ tık menüsünden veya kitaplık özelliklerinden varsayılan XDG klasörüne ek klasörler ekleyebilirsin.
- Denetim Masası’nın yan çubuğundaki bağlantılar ilgili ayar sayfasını, aracı veya iletişim kutusunu açar.

[Değişiklikler ve kaynakları](docs/windows7.md)

## Kurulum

**BuggingDev sürümü için [kaynaktan derleme](#kaynaktan-derleme) adımlarını izle.**
Aşağıdaki AUR paketi ve hazır dosya özgün projeye aittir. Bu çatala özgü değişiklikleri içermez.

Arch veya CachyOS üzerinde özgün sürümü AUR’dan kurabilirsin.

```bash
yay -S linux-explorer
```

Hazır dosyayı [sürümler sayfasından](https://github.com/actuallyaridan/linux-explorer/releases/latest) indirebilirsin.
Çalıştırmak için Qt 6, KF6 ve libAeroQt gerekir.

```bash
chmod +x explorer-x86_64
sudo mv explorer-x86_64 /usr/local/bin/explorer
```

## Kaynaktan derleme

Proje CachyOS üzerinde geliştiriliyor. Qt 6, KF6 ve libAeroQt bulunan diğer dağıtımlarda da çalışabilir.
Önce [libAeroQt](https://gitgud.io/atmk/libaero-qt) kitaplığını derleyip kur. Ardından bu depoyu klonla ve
proje dizininde aşağıdaki komutları çalıştır. Paket kurulum komutu Arch tabanlı dağıtımlar içindir.

```bash
sudo pacman -S qt6-base qt6-multimedia cmake kio kcoreaddons kwidgetsaddons kwindowsystem kio-extras libcups openssl zlib
cmake -B build
cmake --build build -j
./build/explorer
```

### İsteğe bağlı bağımlılıklar

| Paket | Sağladığı özellik |
| --- | --- |
| `kfilemetadata` | Özellikler’de medya ve belge ayrıntıları |
| `baloo` | Dosya içeriğinde dizinli arama |
| `snapper` | Önceki Sürümler |
| `git` | Dosya simgelerinde değişiklik rozetleri |
| `kio-extras` | Alt klasörlerde arama ve ZIP dosyalarını klasör gibi açma |
| `kio-admin` | Yönetici olarak açma |
| `ark` | ZIP, 7z ve TAR gibi biçimlerde sıkıştırma ve sıkıştırılmış klasöre gönderme |
| `ffmpegthumbs`, `kdegraphics-thumbnailers` | Video, PDF ve RAW küçük resimleri |
| `kdenetwork-filesharing` | Samba paylaşımlarında gezinme |
| `polkit` | Denetim Masası’ndan program kaldırma |
| `yay` | AUR programlarını Denetim Masası’ndan yeniden kurma |
| `ufw` | Güvenlik Duvarı sayfası |

`yay` dışındaki paketler resmî depolarda bulunur.

```bash
sudo pacman -S --needed kfilemetadata baloo snapper git kio-extras kio-admin ark ffmpegthumbs kdegraphics-thumbnailers kdenetwork-filesharing polkit ufw
```

## Denetim Masası

Bilgisayar’da **Denetim Masası’nı aç** seçeneğine tıkla, adres çubuğuna `Control Panel` yaz
veya Başlat menüsünden Denetim Masası’nı aç.

Çoğu sayfa sisteminden aldığı bilgileri gösterir. Linux Update güncellemeleri denetler ve yükler.
Programlar ve Özellikler uygulamaları listeler ve kaldırır. Performans sayfasında Windows Deneyimi
Dizini’nin bir uyarlaması vardır. Bazı sayfalar henüz tamamlanmadı.

> [!NOTE]
> Linux Update ile Programlar ve Özellikler pacman kullandığı için şimdilik yalnızca Arch tabanlı dağıtımlarda çalışır.

**Düzenle → Klasör ve arama seçenekleri → Programlar** bölümünden **Yalnızca Gezgin** seçeneğini
işaretlersen Denetim Masası devre dışı kalır ve Başlat menüsünden kaldırılır. **Yalnızca Denetim Masası**
seçeneği de kullanılabilir.

## Varsayılan dosya yöneticisi yapma

Uygulamalar bir dosyayı bulunduğu klasörde göstermek için `org.freedesktop.FileManager1` hizmetini kullanır.
Bu hizmeti genellikle Dolphin sağlar. Gezgin’e geçirmek için depo dizininde şu komutları çalıştır.


```bash
mkdir -p ~/.local/share/dbus-1/services && cp dbus/org.freedesktop.FileManager1.service ~/.local/share/dbus-1/services/
xdg-mime default linux-explorer.desktop inode/directory
```

## Klavye kısayolları

| Tuş | İşlev |
| --- | --- |
| <kbd>Ctrl</kbd>+<kbd>L</kbd>, <kbd>Alt</kbd>+<kbd>D</kbd>, <kbd>F4</kbd> | Adres çubuğunu düzenle |
| <kbd>Ctrl</kbd>+<kbd>E</kbd>, <kbd>Ctrl</kbd>+<kbd>F</kbd>, <kbd>F3</kbd> | Arama kutusuna geç |
| <kbd>Backspace</kbd>, <kbd>Alt</kbd>+<kbd>Left</kbd> / <kbd>Alt</kbd>+<kbd>Up</kbd> | Geri git veya üst klasöre çık |
| <kbd>F2</kbd> / <kbd>F5</kbd> / <kbd>F11</kbd> | Yeniden adlandır, yenile veya tam ekrana geç |
| <kbd>F6</kbd> / <kbd>Shift</kbd>+<kbd>F6</kbd> | Bölmeler arasında geçiş yap |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>1</kbd>..<kbd>8</kbd> | Görünümü değiştir. Ctrl ile fare tekerleğini de kullanabilirsin |
| <kbd>Alt</kbd>+<kbd>P</kbd> / <kbd>Alt</kbd>+<kbd>Enter</kbd> | Önizleme bölmesini aç veya özellikleri göster |
| <kbd>Alt</kbd>+<kbd>Shift</kbd>+<kbd>P</kbd> | Ayrıntılar bölmesini göster veya gizle |
| <kbd>Alt</kbd>+<kbd>Home</kbd> | Giriş sayfasını aç |
| <kbd>Ctrl</kbd>+<kbd>Enter</kbd> (adres çubuğunda) | Klasörü yeni sekmede aç veya dosyayı yeni sekmede seçili göster |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>K</kbd> | Geçerli sekmeyi çoğalt |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>C</kbd> (dosya listesinde) | Seçili öğelerin yollarını kopyala. Seçim yoksa geçerli klasörün yolunu kopyala |
| <kbd>Esc</kbd> (arama kutusunda) | Filtreyi temizle veya arama sonuçlarından çık |

## Komut satırı

```bash
explorer ~/Documents          # Klasörü aç
explorer --select ~/a.txt     # a.txt dosyasını klasöründe seçili göster
explorer --control-panel      # Denetim Masası’nı aç
```

## Neden Dolphin’den çatallanmadı?

Sürücüler arası kopyalama, ad çakışmaları, izinler, çöp kutusu ve geri alma işlemlerini
KDE’nin KIO kitaplığı yönetir. Dolphin de aynı kitaplığı kullanır. Gezgin, bu işlemleri
`src/model/FileOps.cpp` üzerinden KIO’ya iletir. Böylece proje Windows 7 arayüzüne odaklanabilir.

## WSL serisinin diğer projeleri

Bu seride WSL, *Windows-alike Software for Linux* adının kısaltmasıdır.

- [Linux Device Manager](https://github.com/actuallyaridan/linux-devmgmt)
- [Linux Minesweeper](https://github.com/actuallyaridan/linux-minesweeper)
