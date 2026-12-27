# AslanAndırovit for Windows — Screen-Reader Accessible Android USB App Manager

**AslanAndırovit** (`v1.1.0`) is a single-file, zero-dependency Win32 desktop utility written in C++17 that lets blind, low-vision, and sighted Windows users inspect, disable, restore, and uninstall Android packages (including OEM bloatware) over USB Debugging without touching a command prompt or installing ADB manually.

Every control is built with native Win32 common controls, explicit MSAA (`IAccPropServices`) accessible names/help descriptions, mnemonic keyboard shortcuts, and live `ROLE_SYSTEM_ALERT` speech announcements for **NVDA**, **JAWS**, and **Windows Narrator**.

- **Pre-built standalone executable (`.exe`):** available on the **[Releases](../../releases)** page.
- **Linux / Debian / Ubuntu / Linux Mint edition (`.deb`, GTK 3 + ATK / Orca):** see **[aslan-andirovit-linux](https://github.com/osmankankilic2-dotcom/aslan-andirovit-linux)**.
- **Direct download, v1.1.0 (`.exe`):** [AslanAndirovit_v1.1.0_Windows_x64.exe](https://github.com/osmankankilic2-dotcom/aslan-andirovit-windows/releases/download/v1.1.0/AslanAndirovit_v1.1.0_Windows_x64.exe)
- **Doğrudan indirme, v1.1.0 (`.exe`):** [AslanAndirovit_v1.1.0_Windows_x64.exe](https://github.com/osmankankilic2-dotcom/aslan-andirovit-windows/releases/download/v1.1.0/AslanAndirovit_v1.1.0_Windows_x64.exe)

---

## Why This Exists

Most graphical Android debloaters on Windows are built with custom GPU-rendered toolkits or Electron wrappers without proper MSAA/UIA labelling, and several allow users to accidentally remove critical accessibility services (`TalkBack` / `Google Speech Services`), leaving a blind user's phone completely silent.

AslanAndırovit solves both problems:

1. **First-Class Screen Reader Design (NVDA / JAWS / Narrator):**
   - Standard Win32 `WC_LISTVIEW`, `WC_COMBOBOX`, `EDIT`, and `BUTTON` controls paired with `IAccPropServices::SetHwndPropStr` (`PROPID_ACC_NAME`, `PROPID_ACC_HELP`) and adjacent static labels.
   - Real-time `NotifyWinEvent(EVENT_SYSTEM_ALERT, ...)` live region notifications whenever an Android device connects, authorization is requested on the phone screen, the package list finishes loading, filters change, or uninstall/restore actions complete.
   - Dismissible startup splash screen (`Esc`, `Enter`, or `Space`).
2. **TalkBack & Critical System Guard:**
   - Built-in package safety allow/deny engine blocks accidental removal or disabling of core telephony/boot components **as well as Android screen readers (`com.google.android.marvin.talkback`, Samsung TalkBack/Voice Assistant) and TTS engines (`com.google.android.tts`, Samsung SMT, eSpeak)**.
3. **True Single-File Portable `.exe`:**
   - Official `adb.exe`, `AdbWinApi.dll`, and `AdbWinUsbApi.dll` are embedded directly as Win32 `RCDATA` resources and unpacked on demand. No separate SDK download, Java runtime, or `.NET` installer is needed.
4. **Friendly Package Dictionary & Recovery:**
   - Translates cryptic package IDs (`com.miui.*`, `com.samsung.*`, `com.facebook.appmanager`, etc.) into readable descriptions, supports one-click `pm uninstall -k --user 0`, `pm disable-user --user 0`, and `cmd package install-existing` restoration, and logs removed packages locally so any app can be restored later.

---

## Keyboard Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Alt + C` | Focus connected Android device selector |
| `F5` / `Alt + Y` | Refresh USB devices and installed package list |
| `F1` / `Alt + R` | Open step-by-step USB Debugging & keyboard guide |
| `Ctrl + F` / `Alt + A` | Focus instant package search box |
| `Alt + F` | Filter by category (*All*, *User Apps*, *System Apps*, *Disabled*) |
| `Alt + U` | Focus package list (`Up`/`Down` to browse, `Space` to check/uncheck) |
| `Alt + T` / `Alt + M` | Select all visible items / Clear selection |
| `Alt + K` / `Delete` | Uninstall checked packages for current user |
| `Alt + D` | Disable checked packages |
| `Alt + G` | Re-enable / restore previously removed system packages |
| `Alt + N` | Focus operation log for line-by-line screen reader review |

---

## Türkçe Açıklama (Turkish Overview)

**AslanAndırovit (`v1.1.0` — Windows Sürümü)**, komut satırı veya ADB kurulumuyla uğraşmadan Android telefonunuzdaki istenmeyen uygulamaları **USB Hata Ayıklama** üzerinden güvenle görüntüleyip kaldırmanızı, devre dışı bırakmanızı veya geri yüklemenizi sağlayan, **NVDA, JAWS ve Windows Ekran Okuyucusu** ile tam uyumlu tek dosyalık (`.exe`) masaüstü uygulamasıdır.

Hazır çalıştırılabilir **`.exe`** dosyasını sağ taraftaki **[Releases (Sürümler)](../../releases)** bölümünden indirebilirsiniz.

### Öne Çıkan Özellikler
- **Tam Ekran Okuyucu Uyumluluğu (`MSAA / IAccPropServices`):** Tüm düğme, liste ve arama alanlarında açık erişilebilirlik etiketleri ve `Alt+Harf` kısayolları tanımlıdır. Cihaz bağlandığında, yetki beklendiğinde, liste yüklendiğinde ve kaldırma işlemi tamamlandığında ekran okuyucuya otomatik sesli bildirim gönderilir.
- **TalkBack ve Ses Motoru Koruması:** Telefonun temel sistem bileşenlerinin yanı sıra **TalkBack** ve **Metin Okuma (TTS)** servislerinin yanlışlıkla silinmesini otomatik olarak engeller.
- **Kurulumsuz Tek Dosya:** Resmi `adb.exe` motoru doğrudan `.exe` içine gömülüdür; indirdiğiniz anda ek hiçbir kurulum yapmadan çalışır.

---

## Building from Source (Cross-Compile on Linux / WSL)

Requirements: `mingw-w64` (`x86_64-w64-mingw32-g++`, `x86_64-w64-mingw32-windres`), `python3-pil` (Pillow), `curl`, `unzip`.

```bash
sudo apt install g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64 python3-pil curl unzip
bash build.sh
```

`build.sh` automatically downloads Google's official Windows `platform-tools` archive if not already cached, compiles the Win32 resources, and links a standalone static `aslanandırovit.exe`.

---

## License

Released under the [MIT License](LICENSE).
