# Linux Explorer — Windows Explorer'a Karşı Tam Eksik Listesi

> **Durum:** Bu listedeki maddeler uygulandı (aşağıdaki maddelerdeki
> istisnalar dışında): P0 bug paketi, eksik kısayollar/jestler ve
> P2 özellik boşlukları kodda kapandı; 7/7 test geçiyor.
> Kalanlar: zip'i klasör gibi gezme (KIO archive olduğu gibi korundu),
> Esc ile drag iptali (Qt/Wayland sürükleme sırasında istemciden
> algılanamıyor — platform sınırı).

Durum: ✅ var · ⚠️ kısmi/bağlam sınırlı · ❌ yok · 🐛 bug/yarım

Kaynaklar: Microsoft Support File Explorer kısayol tablosu, Win11/Win7
davranış referansları ve kod denetimi (2026-12).

## 1. Klavye kısayolları

| Kısayol | Durum | Not |
|---|---|---|
| Ctrl+L, Alt+D, F4/Alt+Down adres | ✅ | Pencere geneli |
| Ctrl+E/F, F3 arama | ✅ | |
| Backspace, Alt+Left/Right, Alt+Up | ✅ | |
| Enter aç; Shift+Enter yeni pencere; Ctrl+Enter yeni sekme | ⚠️ | Yalnızca liste görünümlerinde; Alt+Enter tekrarında çoklu dialog 🐛 |
| Ctrl+A/C/X/V, Ctrl+Insert, Shift+Insert | ⚠️ | Yalnızca dosya görünümünde; nav-pane/Computer'da ölü |
| Ctrl+Space tekil seçim | ✅ (Qt mirası) | |
| Ctrl+Z geri al | ⚠️ | Pencere geneli — metin alanlarında da tetikleniyor (QLineEdit koruması yok) 🐛 |
| Ctrl+Y / Ctrl+Shift+Z yinele | ⚠️ | Yalnızca Ctrl+Y, dosya görünümü, KIO ≥6.17; Shift+Z yok ❌ |
| Ctrl+Shift+V (kısayol yapıştır) | ❌ | Explorer'da native TW de değil; menüden var, kısayolu yok |
| Ctrl+Shift+C yol kopyala | ⚠️ | Dosya listesi + Properties'te; nav-pane'de yok ❌ |
| Delete / Ctrl+D, Shift+Delete | ⚠️ | Dosya görünümü; nav/Computer'da yok |
| F2 yeniden adlandır | ⚠️ | Nav-pane'de yok; editörde F2 = uzantı/base döngüsü ✅ |
| F5, Ctrl+R yenile | ✅ | |
| F6 / Shift+F6 panel gezme | ✅ | |
| F10, Alt (menü), Alt+harf | ✅ | |
| F11 tam ekran | ✅ | |
| F1 | ⚠️ | Yardım yerine About açıyor |
| Ctrl+Shift+1..8 görünümler | ✅ | |
| Ctrl+tekerlek zoom | ⚠️ | Mod adım adım; sürekli ikon boyutu yok (yalnız Galeri'de) |
| Ctrl+Plus (Details: tüm sütunları sığdır) | ✅ | Explorer ile aynı; ikon modlarında yok |
| Ctrl+Minus / Ctrl+0 zoom | ❌ | Explorer native değil; istersek ekleriz |
| Ctrl+Shift+N yeni klasör | ✅ | |
| Ctrl+Shift+E ağacı genişlet | ✅ | |
| Ctrl+↑ üst klasör | ❌ | Yalnızca Alt+↑ var |
| Ctrl+N yeni pencere, Ctrl+T sekme, Ctrl+W kapat | ✅ | |
| Ctrl+Tab/Shift+Tab, Ctrl+1..9 | ✅ | |
| Ctrl+Shift+T kapalı sekmeyi aç | ✅ | Explorer'da native değil — bizde ekstra |
| Ctrl+Shift+K sekmeyi çoğalt | ✅ | Explorer'da kısayolsuz (menü) — bizde ekstra |
| Alt+P önizleme, Alt+Shift+P ayrıntılar | ✅ | |
| Alt+Home | ✅ | Home koleksiyonuna |
| Shift+F10 / Menu tuşu bağlam menüsü | ✅ | |
| Alt+F4 pencere kapat | ⚠️ | Kodda yok; WM'e güveniliyor |
| Esc (arama/adres/drag) | ⚠️ | Arama/adres ✅; drag iptali Wayland'da algılanamıyor ❌ |

## 2. Fare jestleri

| Jest | Durum | Not |
|---|---|---|
| Tek/çift tık açma (ayarlanabilir) | ✅ | Klasör Seçenekleri'nde |
| Ctrl+click tekil, Shift+click aralık seçim | ✅ (Qt) | |
| Lastik bant (marquee) | ✅ | Details özel, ikonlarda Qt |
| Sürükle-bırak: Ctrl=kopya, Shift=taşı, Alt=bağlantı, sürükle-sağ=bırak menüsü | ⚠️ | KIO DropJob'a delege; kodda görünür kural yok, çalışma zamanı doğrulaması gerekli |
| Sağ-drag menüsü (Copy/Move/Link here) | ❌ | Kodda yok |
| Kenar otomatik kaydırma (drag) | ⚠️ | Qt varsayılanı; açıkça ayarlı değil |
| Orta tık klasör = yeni sekme | ✅ | Dosya = hiçbir şey ❌ (Win11'de dosya orta tık uygulamayı açar) |
| Orta tık sekme = kapat | ✅ | |
| Orta tık boş şerit | ⚠️ | Pencere taşır (Win11'de yeni sekme değil — doğru) |
| Sekme üzerine dosya sürükleyip bekleme = sekmeyi aç | ✅ | 600ms |
| Boş şeride çift tık = yeni sekme | ✅ | IE mirası; Win11'de yok ama zararsız ekstra |
| Alt+çift tık = Özellikler | ⚠️/🐛 | Bkz. §11 |

## 3. Adres çubuğu

| Özellik | Durum |
|---|---|
| Breadcrumb'lar, » açılırları, taşma menüsü | ✅ |
| Boş alana tıklayınca metin modu, Esc iptal | ✅ |
| Yazılan yol geçmişi (F4/Alt+Down) | ✅ |
| Otomatik tamamlama | ⚠️ Yalnızca klasörler/sürücüler; dosya ve son yollar yok |
| Kırıntı sürükleme hedefleri | ⚠️ Ara kırıntılar var; son kırıntı/ikon/boş alan yok |
| Kırıntıya Ctrl/Shift+tık (yeni sekme/pencere) | ❌ Her ikisi de aynı sekmede açıyor |
| Orta tık kırıntı = yeni sekme | ✅ |
| ~user genişletme, gömülü tırnak ayrıştırma | ❌ |
| Windows yolları (wslpath) | ⚠️ wslpath yoksa sessizce göreli yola düşüyor |
| » menüsü senkron I/O | ⚠️ Yavaş diskte takılabilir |

## 4. Arama

| Özellik | Durum |
|---|---|
| Yazarken canlı filtre | ✅ |
| Enter = alt klasörler (Baloo) | ✅ Kapsam yeniden uygulanıyor |
| Filtreler: `kind:` `ext:` `size:` `date:` | ⚠️ Var ama chip/dropdown UI yok; `name:`, aralık `d1..d2`, içerik phrase yok |
| Özellik araması (`author:`, `tags:`) | ❌ |
| İçerik arama (Baloo) | ⚠️ Düz terim Baloo'ya, filtreler sonradan; içerik modu yalnızca opt-in |
| Son aramalar | ✅ Completer + kayıt |
| Arama seçenekleri menüsü (kapsam vb.) | ❌ "Search again" şeridi var ama Home/Kitaplık kapsamı yok |
| Computer sayfasında arama | ❌ Kutu devre dışı |

## 5. Görünümler

| Özellik | Durum |
|---|---|
| 8 görünüm modu | ✅ |
| Klasör başına bellek | ⚠️ Yalnızca mod; sıralama/grup/sütun/boyut klasör başına değil |
| Şablona uygula / Sıfırla | ⚠️ Yalnızca modu yayıyor |
| Sıralama menüsü + başlık tıklama | ✅ |
| Gruplama (İsim/Tarih/Tip/Boyut) | ✅ Tarihe erişim grubu menüde yok (kodda var) |
| Sütunlar (oluşturma/erişim dahil) | ✅ |
| Sütun sürükleme/sıralama/sığdırma menüsü | ✅ |
| Küçük resim üretimi | ✅ Ayarlarda kapatma/plugin seçimi yok ⚠️ |
| Dosya ucu araç ipuçları (info-tip) | ⚠️ Kısmi |

## 6. Paneller ve komut çubuğu

| Özellik | Durum |
|---|---|
| Gezinme bölmesi içeriği | ✅ Sık Kullanılanlar, Kitaplıklar, Bilgisayar, Ağ |
| Sabitleme | ⚠️ KDE yer imlerine yazıyor (paylaşımlı); uygulama-lokal değil |
| Kitaplıklar | ⚠️ Klasör listesi; sanal birleşim yok, varsayılan kayıt konumu değiştirilemiyor |
| Ağaç genişleme durumu kalıcılığı | ❌ Oturumluk |
| Önizleme bölmesi (Alt+P) | ✅ Görünürlük kalıcı değil ⚠️ |
| Ayrıntılar şeridi (Alt+Shift+P) | ✅ Düzenlenebilir metadata yok |
| Durum çubuğu | ❌ Kalıcı gizli (Win7'de göster/gizle seçeneği vardı) |
| Komut çubuğu/ribbon | ⚠️ Tek şerit + menüler; Win7 Organize/View grupları yok |
| Bağlam menüleri | ✅ Win7 tarzı tam liste (Win11 "daha fazla seçenek" yok — tasarım tercihi) |

## 7. Sekmeler

| Özellik | Durum |
|---|---|
| Yeni/kapat/sırala/koparma/birleştirme | ✅ |
| Koparmada bırakma noktası | ✅ Piksel hassasiyetinde |
| Çoğalt, kapalı sekmeyi aç, diğerlerini/sağı kapat | ✅ (Explorer'da yalnızca menüden; kısayollar bizde ekstra) |
| Sekme taşması | ✅ Küçülme + kaydırma + ▼ liste |
| Sekme kenarında otomatik kaydırma | ❌ Kenara sürükleyince şerit kaymıyor, koparma oluyor |
| Tek sekme sürükleme = pencere taşıma | ❌ `windowDragRequested` hiç yayılmıyor (ölü kod `followPointer`) |
| Orta tık boş şerit = yeni sekme | ❌ (pencere taşıyor; Explorer davranışına uygun) |
| SonRestore (oturum) | ✅ |

## 8. Dosya işlemleri

| Özellik | Durum |
|---|---|
| İlerleme penceresi (pause/resume/cancel, detaylar) | ✅ Kapatmak = iptal; arka plana simge durumuna küçültme ❌ |
| Çakışma penceresi | ⚠️ KDE varsayılanı; Win7 "her dosya için karar ver + ikisini de sakla" görünümü yok |
| Geri alma/yineleme | ⚠️ Yineleme KIO ≥6.17 koşullu; Shift+Delete geri alınamaz (doğru) |
| Geri Dönüşüm Kutusu | ✅ Geri yükle/boşalt |
| Yeniden adlandırma | ✅ F2 base/uzantı döngüsü, toplu adlandırma |
| Geçersiz isim doğrulama | ⚠️ KIO hatasına güveniliyor; Win7 tarzı ön uyarı yok |
| Kısayol oluşturma | ⚠️ Symlink (`.lnk` yok); adlandırma penceresi yok |
| Sıkıştır/Çıkar | ⚠️ Harici `ark`; ilerleme yok; zip'i klasör gibi gezme ❌ |
| Özellikler penceresi | ✅ Bkz. §11 (çökme riski) |
| Yolu kopyala | ⚠️ Düz (tırnaksız) yollar; Windows biçimi yalnızca menüden, wslpath yoksa yok |
| Gönder | ⚠️ Düzenlenebilir SendTo klasörü yok |

## 9. Home / Sık Kullanılanlar / Son Kullanılanlar / Kitaplıklar / Galeri

| Özellik | Durum |
|---|---|
| Home sayfası (Hızlı erişim + Favoriler + Son dosyalar) | ✅ |
| Son dosyalar | ⚠️ Yalnızca uygulama içinden açılanlar |
| Sık klasörler (skorlu) | ✅ |
| Favori dosyalar | ✅ Ayrı mekanizma (klasör sabitleme ≠ favori dosya) |
| Galeri | ⚠️ Yalnızca görseller; video yok |
| Kitaplık varsayılan kayıt konumu | ❌ Değiştirilemiyor (birincil kaldırılamıyor) |
| Kitaplık sanal birleşimi | ❌ |

## 10. Klasör Seçenekleri ve çeşitli

| Özellik | Durum |
|---|---|
| Genel: aynı/yeni pencere, tek/çift tık, gizlilik temizleme | ✅ Temizleme favori/galeri/kitaplıkları silmiyor ⚠️ |
| Görünüm: her zaman menüler, uzantılar, onay kutuları, sekmeler | ✅ |
| Görünüm eksikleri | ❌ Tam yolu başlıkta göster, korunan OS dosyalarını gizle, sürücü harfleri, ipucu türleri |
| Ara sekmesi (içerik adı) | ✅ |
| Otomatik yenileme (izleme) | ⚠️ KDirLister varsayılanına bırakılmış, açık ayar yok |
| Görev çubuğu entegrasyonu (ilerleme, jump list) | ❌ Yok (Linux tarafında karşılıksız) |

## 11. Buglar ve yarım işler (önce bunlar)

1. 🐛 **PropertiesDialog çökme kodu duruyor** (`extractDetailRows` + `QtConcurrent`, eski oturumda crash üretti; mevcut testler bu yolu kapsamıyor).
2. 🐛 **Alt+çift tık tam-eşleşme**: Alt+Shift/Alt+Ctrl/AltGr düşüyor, normal açılış yapıyor.
3. 🐛 **Alt+Enter tekrarında çoklu dialog** (`handleListKey` isAutoRepeat koruması yok).
4. 🐛 **Geçersiz hedeflerde Alt jesti düşüyor**: grup başlıkları genişliyor, boş alan seçim temizliyor.
5. 🐛 **Nav-pane yerelli olmayan satırlar**: Alt jesti yutulup hiçbir şey yapmıyor; kitaplık içi klasörler yanlışlıkla Kitaplık Özellikleri açıyor.
6. 🐛 **Kırıntı boşlukları**: son kırıntı, baş ikon, » okları, yerelsiz kırıntılar Alt jestinde gezinmeye gidiyor.
7. 🐛 **handleListKey ölü tuşları yutuyor** (devre dışı aksiyonda bile true dönüyor).
8. 🐛 **Ctrl+Z metin alanlarında**: pencere-geneli Undo'nun QLineEdit koruması yok.
9. 🐛 **Collection'da Tersini seç** gizli FileView'u sürüyor.
10. ⚠️ **Ölü kod**: `windowDragRequested` hiç yayılmıyor (`followPointer` erişilemez).
11. ⚠️ **Yinelenemezlik**: Undo pencere-geneli / Redo dosya-geneli asimetrisi.
