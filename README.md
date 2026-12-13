# OpenLightshot

**OpenLightshot**, Lightshot benzeri hafif, açık kaynaklı (MIT), saf C++17 ile geliştirilmiş bir ekran görüntüsü alma, düzenleme ve **Google Drive üzerinden Kilitli / Kilitsiz paylaşım linki oluşturma** aracıdır.

- **Windows:** Saf Win32 API + GDI+ ile tek `.exe` (**Windows 7 SP1, 8.1, 10, 11 — x64 & x86**; harici DLL/runtime gerektirmez).
- **Linux & BSD:** Yerel Qt6 (Qt5 uyumlu) arayüzü (**Debian / Ubuntu `.deb`**, **Arch Linux `.pkg.tar.zst`**, **FreeBSD `.pkg`**, **OpenBSD / NetBSD**).

---

## Özellikler / Features

- **Klasik & Tatlı Lightshot Araç Çubukları:**
  - Çizim araçları: Kalem, Çizgi, Ok, Dikdörtgen, Fosforlu Kalem, Metin, Bulanıklaştır (Sansür), Renk Paleti + Özel Renk Seçici, Geri Al (`Ctrl+Z`), fare tekerleği ile kalınlık ayarı (1–24 px).
  - Alt eylem çubuğu: **Google Drive'a Yükle (`Ctrl+D`)**, **Kilitli / Kilitsiz Paylaşım Geçişi**, **Paylaş (X, WhatsApp, Telegram, Facebook, E-posta)**, **Google Benzer Görsel Ara (`g`)**, Yazdır (`Ctrl+P`), Panoya Kopyala (`Ctrl+C`), Kaydet (`Ctrl+S`), Kapat (`ESC`).
- **Google Drive Kilitli / Kilitsiz Paylaşım (2 Ayrı Bağlantı Yöntemi):**
  - **Yöntem 1 — Tarayıcıdan Google OAuth 2.0 (+ PKCE):** Tek tıkla varsayılan tarayıcı açılır ve Google hesabınızla bağlanır (`drive.file` kapsamı). GitHub Secrets (`GDRIVE_CLIENT_ID` / `GDRIVE_CLIENT_SECRET`) tanımlı derlemelerde veya kendi `client_secret_*.json` dosyanızla çalışır.
  - **Yöntem 2 — Google Apps Script Köprüsü (Cloud Console'suz):** Google Cloud Console / kredi kartı / API projesi gerektirmeden `script.google.com` üzerinden kendi Drive'ınıza yükleme yapar. Ayarlar içinde hazır 3 butonla gelir (`1. Kodu Kopyala`, `2. script.google.com Aç`, `3. Bağlantıyı Test Et`).
  - **Kilitsiz (Herkese Açık):** Dosyaya otomatik `anyone / reader` izni verir (`drive.google.com/file/d/{id}/view?usp=sharing` veya `lh3.googleusercontent.com/d/{id}`).
  - **Kilitli (Özel):** Yalnızca sizin Drive hesabınız / izin verdikleriniz görebilir.
- **5 Sekmeli Seçenekler Penceresi:**
  - **Genel:** Otomatik link kopyala, yükleme penceresini otomatik kapat, kopyalama/kaydetme bildirimi, seçilen alanı hatırla, imleci göster, başlangıçta çalıştır, Dil (`Turkish - Türkçe` / `English`).
  - **Google Drive:** **Yöntem 1 (OAuth)** ve **Yöntem 2 (Apps Script)** arasında geçiş radyo butonları + her yöntem için ayrı kontrol paneli, Drive klasörü, Kilitli/Kilitsiz paylaşım, link formatı.
  - **Klavye Kısayolları:** Genel kısayol, anında tam ekran kaydetme ve anında yükleme için etkileşimli tuş kaydedici kutuları.
  - **Dosya Türü:** Varsayılan format (`PNG` / `JPEG` / `BMP`), JPEG kalitesi (`%10–%100`), varsayılan klasör.
  - **Vekil Sunucu (Proxy):** Yok / Sistem / Manuel HTTP/HTTPS proxy + kimlik doğrulama.

---

## Kurulum / İndirme

Hazır paketleri [GitHub Releases](https://github.com/said19605353gemini-cell/OpenLightshot/releases) sayfasından indirebilirsiniz:

### Windows (7 / 8.1 / 10 / 11)
- `OpenLightshot-Windows-x64.zip` veya `OpenLightshot-Windows-x86.zip` dosyasını indirip `OpenLightshot.exe`'yi doğrudan çalıştırın.
- *Not (Windows 7 SP1):* Google API HTTPS TLS 1.2 için **KB3140245** güncellemesinin yüklü olması gerekir.

### Debian / Ubuntu
```sh
sudo apt install ./OpenLightshot-Debian-Ubuntu-amd64.deb
```

### Arch Linux
```sh
sudo pacman -U OpenLightshot-ArchLinux-x86_64.pkg.tar.zst
# veya PKGBUILD ile:
cd packaging/arch && makepkg -si
```

### FreeBSD / OpenBSD / NetBSD
```sh
# FreeBSD hazır paket:
sudo pkg add OpenLightshot-FreeBSD-amd64.pkg
```
Diğer BSD derleme ve port talimatları için [packaging/bsd/README.md](packaging/bsd/README.md) dosyasına bakın.

---

## Google Drive Bağlantı Kurulumu (2 Yöntem)

### Yöntem 1: Tarayıcıdan Google OAuth 2.0 (Tek Tıkla)
- Derleme sırasında GitHub Repository Secrets (`GDRIVE_CLIENT_ID` ve `GDRIVE_CLIENT_SECRET`) tanımlıysa doğrudan **Seçenekler → Google Drive → Google Hesabını Bağla** (veya tepsi menüsü) ile varsayılan tarayıcı açılır ve ek dosya gerekmeden bağlanır.
- Kendi OAuth istemcinizi kullanmak isterseniz:
  1. [Google Cloud Console](https://console.cloud.google.com/) adresinden yeni bir proje oluşturun.
  2. **APIs & Services → Library** sayfasından **Google Drive API**'yi etkinleştirin.
  3. **OAuth consent screen** bölümünde **External** seçip kendi Gmail adresinizi **Test users** listesine ekleyin.
  4. **Credentials → Create Credentials → OAuth client ID → Desktop app** oluşturup `client_secret_*.json` dosyasını indirin.
  5. Sistem tepsisindeki ikona sağ tıklayın → **Seçenekler... → Google Drive** → **OAuth JSON Yükle...** ile dosyayı seçip **Google Hesabını Bağla**'ya tıklayın.

### Yöntem 2: Google Apps Script Köprüsü (Google Cloud Console Olmadan)
Cloud Console açmak istemiyorsanız tamamen ücretsiz kendi Google Apps Script köprünüzü 1 dakikada kurabilirsiniz:
1. Sistem tepsisindeki ikona sağ tıklayın → **Apps Script Köprüsü Kur...** (veya **Seçenekler... → Google Drive → Yöntem 2: Apps Script (Console'suz)**).
2. **1. Kodu Kopyala** butonuna tıklayın (kod ayrıca [tools/google_apps_script.gs](tools/google_apps_script.gs) dosyasında da yer alır).
3. **2. script.google.com Aç** butonuna tıklayıp Google hesabınızla yeni bir proje oluşturun ve kopyaladığınız kodu `Code.gs` içine yapıştırın.
4. Sağ üstten **Dağıt (Deploy) → Yeni dağıtım (New deployment) → Tür: Web uygulaması (Web app)** seçin:
   - **Yürütme (Execute as):** *Ben (Me)*
   - **Erişimi olanlar (Who has access):** *Herkes (Anyone)*
5. İzin onayını verip çıkan `/exec` URL'sini OpenLightshot'taki **Web App URL (`/exec`)** kutusuna yapıştırın, **3. Bağlantıyı Test Et**'e basın ve **Tamam** ile kaydedin.

---

## Kaynaktan Derleme / Build

### Windows (CMake + Visual Studio 2022)
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\OpenLightshotTests.exe
.\build\Release\OpenLightshot.exe --self-test
```

### Linux & BSD (CMake + Qt6)
```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/OpenLightshotTests
QT_QPA_PLATFORM=offscreen ./build/openlightshot --self-test
```

---

## Lisans / License

[MIT License](LICENSE)
