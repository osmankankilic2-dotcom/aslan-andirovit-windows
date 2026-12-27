#define _WIN32_WINNT 0x0601
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX

#include <initguid.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <ole2.h>
#include <oleacc.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "resource.h"

// ---------------------------------------------------------------------------
// Data Structures
// ---------------------------------------------------------------------------

struct DeviceInfo {
    std::wstring serial;
    std::wstring state;
    std::wstring modelName;
};

struct AppItem {
    std::wstring packageId;
    std::wstring friendlyName;
    bool isSystem = false;
    bool isDisabled = false;
    bool isCritical = false;
};

static const wchar_t* kAppVersion = L"2.0.4";

struct ActionResult {
    int successCount = 0;
    int failCount = 0;
    std::wstring summaryTitle;
    std::wstring summaryBody;
};

struct StorageScanReport {
    std::wstring serial;
    long long freeBeforeKb = -1;
    long long extCacheKb = 0;
    long long thumbKb = 0;
    long long tempKb = 0;
    long long orphanKb = 0;
    std::vector<std::wstring> orphans;
};

struct StorageCleanResult {
    long long freeBeforeKb = -1;
    long long freeAfterKb = -1;
    int removedOrphans = 0;
};

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------

static HINSTANCE g_hInst = nullptr;
static HWND g_hSplashWnd = nullptr;
static HWND g_hSplashAlert = nullptr;
static HWND g_hMainWnd = nullptr;

static HWND g_hLblDevices = nullptr;
static HWND g_hCmbDevices = nullptr;
static HWND g_hBtnRefreshDev = nullptr;
static HWND g_hBtnHelp = nullptr;
static HWND g_hLblStatus = nullptr;
static HWND g_hLblLiveAlert = nullptr;

static HWND g_hLblSearch = nullptr;
static HWND g_hEdtSearch = nullptr;
static HWND g_hLblFilter = nullptr;
static HWND g_hCmbFilter = nullptr;
static HWND g_hBtnSelectAll = nullptr;
static HWND g_hBtnClearSel = nullptr;

static HWND g_hLblList = nullptr;
static HWND g_hListApps = nullptr;
static HWND g_hLblCount = nullptr;

static HWND g_hBtnUninstall = nullptr;
static HWND g_hBtnDisable = nullptr;
static HWND g_hBtnRestore = nullptr;
static HWND g_hBtnClean = nullptr;
static HWND g_hProgress = nullptr;

static HWND g_hLblLog = nullptr;
static HWND g_hEdtLog = nullptr;

static HFONT g_hFontNormal = nullptr;
static HFONT g_hFontBold = nullptr;
static HFONT g_hFontTitle = nullptr;
static HFONT g_hFontMono = nullptr;
static HBRUSH g_hBrushBg = nullptr;
static HBRUSH g_hBrushBanner = nullptr;

static IAccPropServices* g_pAccPropServices = nullptr;
static ULONG_PTR g_gdiplusToken = 0;
static Gdiplus::Image* g_pSplashImage = nullptr;
static Gdiplus::Image* g_pHeaderImage = nullptr;

static int g_dpi = 96;
static std::wstring g_adbPath;
static std::wstring g_dataDir;

static std::vector<DeviceInfo> g_devices;
static std::wstring g_activeSerial;
static std::wstring g_loadedSerial;
static std::vector<AppItem> g_allApps;
static std::vector<int> g_visibleIndices;
static std::set<std::wstring> g_checkedPackages;

static std::atomic<bool> g_adbReady{false};
static std::atomic<bool> g_busy{false};
static bool g_splashActive = true;
static std::wstring g_pendingPostSplashAnnouncement;
static bool g_updatingList = false;
static int g_sortColumn = 0;
static bool g_sortAscending = true;

static int Scale(int px) {
    return MulDiv(px, g_dpi, 96);
}

// ---------------------------------------------------------------------------
// GDI+ Resource Image Loader
// ---------------------------------------------------------------------------

static Gdiplus::Image* LoadPngFromResource(int resourceId) {
    HRSRC hRes = FindResourceW(g_hInst, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!hRes) return nullptr;
    DWORD size = SizeofResource(g_hInst, hRes);
    HGLOBAL hResMem = LoadResource(g_hInst, hRes);
    if (!hResMem || size == 0) return nullptr;
    const void* pData = LockResource(hResMem);
    if (!pData) return nullptr;

    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hGlobal) return nullptr;
    void* pCopy = GlobalLock(hGlobal);
    if (!pCopy) {
        GlobalFree(hGlobal);
        return nullptr;
    }
    memcpy(pCopy, pData, size);
    GlobalUnlock(hGlobal);

    IStream* pStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hGlobal, TRUE, &pStream))) {
        GlobalFree(hGlobal);
        return nullptr;
    }

    Gdiplus::Image* img = Gdiplus::Image::FromStream(pStream);
    pStream->Release();
    if (img && img->GetLastStatus() != Gdiplus::Ok) {
        delete img;
        return nullptr;
    }
    return img;
}

// ---------------------------------------------------------------------------
// MSAA / Screen Reader Accessibility Helpers (NVDA, JAWS, Windows Narrator)
// ---------------------------------------------------------------------------

static void InitAccessibility() {
    CoCreateInstance(
        CLSID_AccPropServices,
        nullptr,
        CLSCTX_INPROC,
        IID_IAccPropServices,
        reinterpret_cast<void**>(&g_pAccPropServices)
    );
}

static void SetControlAccessibility(
    HWND hwnd,
    const wchar_t* accName,
    const wchar_t* accDesc = nullptr,
    DWORD accRole = 0
) {
    if (!hwnd || !g_pAccPropServices) return;
    if (accName && accName[0] != L'\0') {
        g_pAccPropServices->SetHwndPropStr(hwnd, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, accName);
    }
    if (accDesc && accDesc[0] != L'\0') {
        g_pAccPropServices->SetHwndPropStr(hwnd, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_DESCRIPTION, accDesc);
        g_pAccPropServices->SetHwndPropStr(hwnd, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_HELP, accDesc);
    }
    if (accRole != 0) {
        VARIANT varRole;
        VariantInit(&varRole);
        varRole.vt = VT_I4;
        varRole.lVal = (LONG)accRole;
        g_pAccPropServices->SetHwndProp(hwnd, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_ROLE, varRole);
    }
}

static void ClearControlAccessibility(HWND hwnd) {
    if (!hwnd || !g_pAccPropServices) return;
    MSAAPROPID props[] = {PROPID_ACC_NAME, PROPID_ACC_DESCRIPTION, PROPID_ACC_HELP, PROPID_ACC_ROLE};
    g_pAccPropServices->ClearHwndProps(hwnd, OBJID_CLIENT, CHILDID_SELF, props, 4);
}

// Speaks an important event aloud in NVDA, JAWS, and Windows Narrator without stealing focus
static void AnnounceToScreenReader(const std::wstring& message) {
    if (message.empty()) return;
    if (g_splashActive) {
        g_pendingPostSplashAnnouncement = message;
        return;
    }
    if (!g_hLblLiveAlert) return;

    SetWindowTextW(g_hLblLiveAlert, message.c_str());
    if (g_pAccPropServices) {
        g_pAccPropServices->SetHwndPropStr(
            g_hLblLiveAlert, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, message.c_str()
        );
    }
    NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, g_hLblLiveAlert, OBJID_CLIENT, CHILDID_SELF);
    NotifyWinEvent(EVENT_SYSTEM_ALERT, g_hLblLiveAlert, OBJID_CLIENT, CHILDID_SELF);
}

static void SetStatusAndAnnounce(const std::wstring& statusText, bool announce = true) {
    if (g_hLblStatus) {
        SetWindowTextW(g_hLblStatus, statusText.c_str());
        if (g_pAccPropServices) {
            g_pAccPropServices->SetHwndPropStr(
                g_hLblStatus, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, statusText.c_str()
            );
        }
    }
    if (announce) {
        AnnounceToScreenReader(statusText);
    }
}

// ---------------------------------------------------------------------------
// String & Turkish Normalization Helpers
// ---------------------------------------------------------------------------

static std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), nullptr, 0);
    if (needed <= 0) {
        needed = MultiByteToWideChar(CP_ACP, 0, str.data(), (int)str.size(), nullptr, 0);
        if (needed <= 0) return L"";
        std::wstring out(needed, L'\0');
        MultiByteToWideChar(CP_ACP, 0, str.data(), (int)str.size(), &out[0], needed);
        return out;
    }
    std::wstring out(needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), &out[0], needed);
    return out;
}

static std::string WideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int needed = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return "";
    std::string out(needed, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), (int)wstr.size(), &out[0], needed, nullptr, nullptr);
    return out;
}

static std::wstring Trim(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == L' ' || s[start] == L'\r' || s[start] == L'\n' || s[start] == L'\t')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == L' ' || s[end - 1] == L'\r' || s[end - 1] == L'\n' || s[end - 1] == L'\t')) {
        --end;
    }
    return s.substr(start, end - start);
}

static std::wstring NormalizeForSearch(const std::wstring& input) {
    std::wstring out;
    out.reserve(input.size());
    for (wchar_t ch : input) {
        switch (ch) {
            case L'İ': case L'I': case L'ı': case L'i': out.push_back(L'i'); break;
            case L'Ş': case L'ş': out.push_back(L's'); break;
            case L'Ğ': case L'ğ': out.push_back(L'g'); break;
            case L'Ü': case L'ü': out.push_back(L'u'); break;
            case L'Ö': case L'ö': out.push_back(L'o'); break;
            case L'Ç': case L'ç': out.push_back(L'c'); break;
            default: out.push_back((wchar_t)towlower(ch)); break;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Friendly App Name Dictionary & Package Classifier
// ---------------------------------------------------------------------------

static bool IsCriticalSystemPackage(const std::wstring& pkg) {
    static const std::set<std::wstring> kCritical = {
        L"android",
        L"com.android.systemui",
        L"com.android.settings",
        L"com.android.phone",
        L"com.android.server.telecom",
        L"com.android.providers.settings",
        L"com.android.providers.telephony",
        L"com.android.providers.contacts",
        L"com.android.providers.media",
        L"com.android.providers.downloads",
        L"com.android.packageinstaller",
        L"com.google.android.packageinstaller",
        L"com.google.android.permissioncontroller",
        L"com.android.permissioncontroller",
        L"com.android.inputdevices",
        L"com.android.shell",
        L"com.android.keychain",
        L"com.android.bluetooth",
        L"com.android.nfc",
        L"com.google.android.gms",
        L"com.google.android.gsf",
        L"com.android.vending",
        L"com.google.android.marvin.talkback",
        L"com.samsung.android.accessibility.talkback",
        L"com.google.android.tts",
        L"com.samsung.SMT",
        L"com.sec.android.app.launcher",
        L"com.miui.home",
        L"com.huawei.android.launcher",
        L"com.oppo.launcher",
        L"com.nirenr.talkman",
        L"com.google.android.accessibility.switchaccess",
        L"com.samsung.android.app.talkback",
        L"com.reecedunn.espeak",
        L"com.acapelagroup.android.tts",
        L"com.svox.pico"
    };
    return kCritical.count(pkg) > 0;
}

static bool IsCleanerSafeSkipPrefix(const std::wstring& pkg) {
    static const wchar_t* kPrefixes[] = {
        L"com.android.", L"com.google.", L"com.samsung.", L"com.sec.",
        L"com.miui.", L"com.xiaomi.", L"com.whatsapp", L"org.telegram"
    };
    for (const wchar_t* pref : kPrefixes) {
        if (pkg.rfind(pref, 0) == 0) return true;
    }
    return false;
}

static std::wstring FormatSizeKb(long long kb) {
    if (kb <= 0) return L"0 MB";
    wchar_t buf[64];
    if (kb >= 1024LL * 1024LL) {
        double gb = (double)kb / (1024.0 * 1024.0);
        swprintf(buf, 64, L"%.2f GB", gb);
    } else {
        double mb = (double)kb / 1024.0;
        swprintf(buf, 64, L"%.1f MB", mb);
    }
    return buf;
}

static std::wstring GetFriendlyAppName(const std::wstring& pkg) {
    static const std::map<std::wstring, std::wstring> kKnownApps = {
        // Accessibility Apps (Protected too!)
        {L"com.google.android.marvin.talkback", L"Android Erişilebilirlik Paketi (TalkBack)"},
        {L"com.samsung.android.accessibility.talkback", L"Samsung TalkBack Ekran Okuyucu"},
        {L"com.google.android.tts", L"Google Metin Okuma Motoru (TTS)"},
        {L"com.samsung.SMT", L"Samsung Metin Okuma Motoru"},

        // Social & Messaging
        {L"com.whatsapp", L"WhatsApp"},
        {L"com.whatsapp.w4b", L"WhatsApp Business"},
        {L"com.instagram.android", L"Instagram"},
        {L"com.facebook.katana", L"Facebook"},
        {L"com.facebook.lite", L"Facebook Lite"},
        {L"com.facebook.orca", L"Facebook Messenger"},
        {L"com.facebook.services", L"Facebook Arka Plan Servisi"},
        {L"com.facebook.system", L"Facebook Uygulama Yükleyici"},
        {L"com.facebook.appmanager", L"Facebook Uygulama Yöneticisi"},
        {L"com.zhiliaoapp.musically", L"TikTok"},
        {L"com.ss.android.ugc.trill", L"TikTok"},
        {L"org.telegram.messenger", L"Telegram"},
        {L"com.twitter.android", L"X (Twitter)"},
        {L"com.snapchat.android", L"Snapchat"},
        {L"com.linkedin.android", L"LinkedIn"},
        {L"com.discord", L"Discord"},
        {L"com.pinterest", L"Pinterest"},
        {L"com.reddit.frontpage", L"Reddit"},

        // Google Apps
        {L"com.android.chrome", L"Google Chrome"},
        {L"com.google.android.youtube", L"YouTube"},
        {L"com.google.android.apps.youtube.music", L"YouTube Music"},
        {L"com.google.android.apps.youtube.kids", L"YouTube Kids"},
        {L"com.google.android.gm", L"Gmail"},
        {L"com.google.android.apps.maps", L"Google Haritalar"},
        {L"com.google.android.apps.photos", L"Google Fotoğraflar"},
        {L"com.google.android.apps.docs", L"Google Drive"},
        {L"com.google.android.videos", L"Google TV (Filmler)"},
        {L"com.google.android.apps.tachyon", L"Google Meet (Duo)"},
        {L"com.google.android.music", L"Google Play Müzik"},
        {L"com.google.android.play.games", L"Google Play Oyunlar"},
        {L"com.google.android.apps.books", L"Google Play Kitaplar"},
        {L"com.google.android.apps.magazines", L"Google Haberler"},
        {L"com.google.android.apps.podcasts", L"Google Podcasts"},
        {L"com.google.android.apps.subscriptions.red", L"Google One"},
        {L"com.google.android.apps.walletnfcrel", L"Google Cüzdan"},
        {L"com.google.android.keep", L"Google Keep Notlar"},
        {L"com.google.android.calendar", L"Google Takvim"},
        {L"com.google.android.calculator", L"Google Hesap Makinesi"},
        {L"com.google.android.deskclock", L"Google Saat"},
        {L"com.google.android.contacts", L"Google Kişiler"},
        {L"com.google.android.dialer", L"Google Telefon"},
        {L"com.google.android.apps.messaging", L"Google Mesajlar"},
        {L"com.google.android.googlequicksearchbox", L"Google Arama ve Asistan"},
        {L"com.google.android.apps.nbu.files", L"Files by Google"},
        {L"com.google.android.apps.translate", L"Google Çeviri"},
        {L"com.google.ar.lens", L"Google Lens"},
        {L"com.android.vending", L"Google Play Store"},
        {L"com.google.android.gms", L"Google Play Hizmetleri"},

        // Microsoft & Preload Apps
        {L"com.microsoft.skydrive", L"Microsoft OneDrive"},
        {L"com.microsoft.office.word", L"Microsoft Word"},
        {L"com.microsoft.office.excel", L"Microsoft Excel"},
        {L"com.microsoft.office.powerpoint", L"Microsoft PowerPoint"},
        {L"com.microsoft.office.officehubrow", L"Microsoft 365 (Office)"},
        {L"com.microsoft.office.outlook", L"Microsoft Outlook"},
        {L"com.microsoft.appmanager", L"Telefon Bağlantısı (Windows)"},
        {L"com.skype.raider", L"Skype"},
        {L"com.netflix.mediaclient", L"Netflix"},
        {L"com.netflix.partner.activation", L"Netflix Ortak Aktivasyon"},
        {L"com.spotify.music", L"Spotify"},
        {L"com.amazon.mShop.android.shopping", L"Amazon Alışveriş"},
        {L"com.amazon.avod.thirdpartyclient", L"Amazon Prime Video"},
        {L"com.booking", L"Booking.com"},

        // Samsung Apps & Bloatware
        {L"com.sec.android.app.sbrowser", L"Samsung Internet Tarayıcı"},
        {L"com.samsung.android.bixby.agent", L"Samsung Bixby Sesli Asistan"},
        {L"com.samsung.android.app.spage", L"Samsung Free / Daily"},
        {L"com.samsung.android.game.gamehome", L"Samsung Game Launcher"},
        {L"com.samsung.android.game.gametools", L"Samsung Game Booster"},
        {L"com.samsung.android.arzone", L"Samsung AR Zone"},
        {L"com.samsung.android.aremoji", L"Samsung AR Emoji"},
        {L"com.samsung.android.spay", L"Samsung Pay / Wallet"},
        {L"com.samsung.android.scloud", L"Samsung Cloud"},
        {L"com.samsung.android.voc", L"Samsung Members"},
        {L"com.sec.android.app.samsungapps", L"Samsung Galaxy Store"},
        {L"com.samsung.android.app.notes", L"Samsung Notes"},
        {L"com.sec.android.app.shealth", L"Samsung Health"},
        {L"com.samsung.android.oneconnect", L"Samsung SmartThings"},
        {L"com.samsung.android.kidsinstaller", L"Samsung Kids"},
        {L"com.sec.android.app.popupcalculator", L"Samsung Hesap Makinesi"},
        {L"com.sec.android.gallery3d", L"Samsung Galeri"},
        {L"com.sec.android.app.myfiles", L"Samsung Dosyalarım"},

        // Xiaomi / MIUI / HyperOS Bloatware
        {L"com.miui.msa.global", L"Xiaomi MSA (Sistem Reklam Servisi)"},
        {L"com.miui.analytics", L"Xiaomi Analytics (Takip Servisi)"},
        {L"com.mi.globalbrowser", L"Mi Tarayıcı"},
        {L"com.android.browser", L"Sistem Tarayıcısı"},
        {L"com.miui.videoplayer", L"Mi Video"},
        {L"com.miui.player", L"Mi Müzik"},
        {L"com.xiaomi.mipicks", L"Xiaomi GetApps Mağazası"},
        {L"com.xiaomi.glgm", L"Xiaomi Oyun Merkezi"},
        {L"com.miui.Compass", L"Mi Pusula"},
        {L"com.miui.CleanMaster", L"Xiaomi Temizleyici"},
        {L"com.miui.bugreport", L"Xiaomi Geri Bildirim"},
        {L"com.miui.yellowpage", L"Xiaomi Sarı Sayfalar"},
        {L"com.xiaomi.midrop", L"Xiaomi ShareMe"},
        {L"com.xiaomi.scanner", L"Mi Barkod Tarayıcı"},
        {L"com.miui.fm", L"Mi FM Radyo"},
        {L"com.miui.notes", L"Mi Notlar"},
        {L"com.miui.weather2", L"Mi Hava Durumu"},
        {L"com.mi.android.globalminusscreen", L"Xiaomi App Vault (Sol Ekran)"},

        // Popular Turkish Apps
        {L"tr.gov.turkiye.edevlet.kapisi", L"e-Devlet Kapısı"},
        {L"tr.gov.saglik.enabiz", L"e-Nabız"},
        {L"tr.gov.saglik.mhrs", L"MHRS"},
        {L"trendyol.com", L"Trendyol"},
        {L"com.pozitron.hepsiburada", L"Hepsiburada"},
        {L"com.sahibinden", L"sahibinden.com"},
        {L"com.getir", L"Getir"},
        {L"com.yemeksepeti.android", L"Yemeksepeti"},
        {L"com.ziraat.ziraatmobil", L"Ziraat Mobil"},
        {L"com.garanti.cepsubesi", L"Garanti BBVA Mobil"},
        {L"com.pozitron.iscep", L"İşCep"},
        {L"com.akbank.android.apps.akbank_direkt", L"Akbank Mobil"},
        {L"com.ykb.android", L"Yapı Kredi Mobil"},
        {L"com.vakifbank.mobile", L"VakıfBank Mobil"},
        {L"com.turkcell.paycell", L"Paycell"},
        {L"com.turkcell.bip", L"BiP"},
        {L"com.turktelekom.onlineislemler", L"Türk Telekom"},
        {L"com.vodafone.selfservis", L"Vodafone Yanımda"}
    };

    auto it = kKnownApps.find(pkg);
    if (it != kKnownApps.end()) {
        return it->second;
    }

    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start < pkg.size()) {
        size_t dot = pkg.find(L'.', start);
        if (dot == std::wstring::npos) {
            parts.push_back(pkg.substr(start));
            break;
        }
        parts.push_back(pkg.substr(start, dot - start));
        start = dot + 1;
    }
    if (parts.empty()) return pkg;

    auto prettify = [](std::wstring word) {
        for (wchar_t& c : word) {
            if (c == L'_' || c == L'-') c = L' ';
        }
        if (!word.empty()) word[0] = (wchar_t)towupper(word[0]);
        return word;
    };

    std::wstring last = prettify(parts.back());
    if (parts.size() >= 2) {
        std::wstring vendor = parts[1];
        if (vendor != L"android" && vendor != L"example" && vendor != L"app" && vendor != L"apps" && vendor != parts.back()) {
            return last + L" (" + prettify(vendor) + L")";
        }
    }
    return last;
}

// ---------------------------------------------------------------------------
// Logging Helper
// ---------------------------------------------------------------------------

static void PostLog(const std::wstring& msg) {
    if (!g_hMainWnd) return;
    auto* copy = new std::wstring(msg);
    if (!PostMessageW(g_hMainWnd, WM_APP_LOG_LINE, 0, (LPARAM)copy)) {
        delete copy;
    }
}

static void AppendLogLineUI(const std::wstring& line) {
    if (!g_hEdtLog) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t timeBuf[32];
    wsprintfW(timeBuf, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
    std::wstring full = std::wstring(timeBuf) + line + L"\r\n";

    int len = GetWindowTextLengthW(g_hEdtLog);
    if (len > 24000) {
        SetWindowTextW(g_hEdtLog, L"");
        len = 0;
    }
    SendMessageW(g_hEdtLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(g_hEdtLog, EM_REPLACESEL, FALSE, (LPARAM)full.c_str());
    SendMessageW(g_hEdtLog, EM_SCROLLCARET, 0, 0);
}

// ---------------------------------------------------------------------------
// Embedded ADB Extraction & Silent Subprocess Runner
// ---------------------------------------------------------------------------

static bool ExtractResourceToFile(int resourceId, const std::wstring& targetPath) {
    HRSRC hRes = FindResourceW(g_hInst, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!hRes) return false;
    HGLOBAL hMem = LoadResource(g_hInst, hRes);
    if (!hMem) return false;
    DWORD resSize = SizeofResource(g_hInst, hRes);
    const void* resData = LockResource(hMem);
    if (!resData || resSize == 0) return false;

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(targetPath.c_str(), GetFileExInfoStandard, &fad)) {
        ULONGLONG existingSize = ((ULONGLONG)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        if (existingSize == resSize) {
            return true;
        }
    }

    HANDLE hFile = CreateFileW(
        targetPath.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (hFile == INVALID_HANDLE_VALUE) {
        return GetFileAttributesW(targetPath.c_str()) != INVALID_FILE_ATTRIBUTES;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, resData, resSize, &written, nullptr);
    CloseHandle(hFile);
    return ok && written == resSize;
}

static bool PrepareEmbeddedAdb(std::wstring& errOut) {
    wchar_t localAppData[MAX_PATH] = {0};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData)) || localAppData[0] == 0) {
        GetTempPathW(MAX_PATH, localAppData);
    }

    g_dataDir = std::wstring(localAppData);
    if (!g_dataDir.empty() && g_dataDir.back() != L'\\') g_dataDir += L'\\';
    g_dataDir += L"AslanAndirovit";
    CreateDirectoryW(g_dataDir.c_str(), nullptr);

    std::wstring adbDir = g_dataDir + L"\\adb";
    CreateDirectoryW(adbDir.c_str(), nullptr);

    std::wstring adbExe = adbDir + L"\\adb.exe";
    std::wstring apiDll = adbDir + L"\\AdbWinApi.dll";
    std::wstring usbDll = adbDir + L"\\AdbWinUsbApi.dll";

    if (!ExtractResourceToFile(IDR_ADB_EXE, adbExe) ||
        !ExtractResourceToFile(IDR_ADB_WIN_API, apiDll) ||
        !ExtractResourceToFile(IDR_ADB_WIN_USB_API, usbDll)) {
        errOut = L"Gömülü ADB dosyaları çıkartılamadı: " + adbDir;
        return false;
    }

    g_adbPath = adbExe;
    return true;
}

static bool RunAdbCommand(const std::wstring& args, std::wstring& output, DWORD& exitCode, DWORD timeoutMs = 25000) {
    output.clear();
    exitCode = (DWORD)-1;
    if (g_adbPath.empty()) return false;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hReadPipe = nullptr;
    HANDLE hWritePipe = nullptr;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        return false;
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    std::wstring cmdLine = L"\"" + g_adbPath + L"\" " + args;
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    std::wstring workDir = g_adbPath.substr(0, g_adbPath.find_last_of(L"\\/"));

    BOOL started = CreateProcessW(
        g_adbPath.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        workDir.c_str(),
        &si,
        &pi
    );

    CloseHandle(hWritePipe);
    if (!started) {
        CloseHandle(hReadPipe);
        return false;
    }

    std::string rawBytes;
    std::thread reader([&]() {
        char buf[4096];
        DWORD bytesRead = 0;
        while (ReadFile(hReadPipe, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0) {
            rawBytes.append(buf, bytesRead);
        }
    });

    DWORD waitRes = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (waitRes == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
    }

    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (reader.joinable()) reader.join();
    CloseHandle(hReadPipe);

    output = Utf8ToWide(rawBytes);
    return waitRes == WAIT_OBJECT_0;
}

// ---------------------------------------------------------------------------
// ADB Device & Package Queries
// ---------------------------------------------------------------------------

static std::vector<DeviceInfo> QueryConnectedDevices() {
    std::vector<DeviceInfo> result;
    std::wstring out;
    DWORD code = 0;
    if (!RunAdbCommand(L"devices -l", out, code, 12000)) {
        return result;
    }

    std::wistringstream iss(out);
    std::wstring line;
    while (std::getline(iss, line)) {
        line = Trim(line);
        if (line.empty() || line.find(L"List of devices") == 0 || line[0] == L'*') {
            continue;
        }
        std::wistringstream ls(line);
        std::wstring serial, state;
        ls >> serial >> state;
        if (serial.empty() || state.empty()) continue;

        DeviceInfo info;
        info.serial = serial;
        info.state = state;

        if (state == L"device") {
            std::wstring brand, model, ver;
            DWORD c2 = 0;
            RunAdbCommand(L"-s \"" + serial + L"\" shell getprop ro.product.manufacturer", brand, c2, 5000);
            RunAdbCommand(L"-s \"" + serial + L"\" shell getprop ro.product.model", model, c2, 5000);
            RunAdbCommand(L"-s \"" + serial + L"\" shell getprop ro.build.version.release", ver, c2, 5000);
            brand = Trim(brand);
            model = Trim(model);
            ver = Trim(ver);
            if (!brand.empty()) brand[0] = (wchar_t)towupper(brand[0]);
            std::wstring label = brand;
            if (!model.empty()) {
                if (!label.empty() && NormalizeForSearch(model).find(NormalizeForSearch(label)) == 0) {
                    label = model;
                } else if (!label.empty()) {
                    label += L" " + model;
                } else {
                    label = model;
                }
            }
            if (label.empty()) label = L"Android Telefon";
            if (!ver.empty()) label += L" (Android " + ver + L")";
            info.modelName = label;
        } else if (state == L"unauthorized") {
            info.modelName = L"İzin Bekleniyor — Telefon ekranından USB hata ayıklama iznini onaylayın";
        } else if (state == L"offline") {
            info.modelName = L"Çevrimdışı — USB kablosunu çıkarıp yeniden takın";
        } else {
            info.modelName = L"Durum: " + state;
        }

        result.push_back(info);
    }
    return result;
}

static std::set<std::wstring> ParsePackageLines(const std::wstring& text) {
    std::set<std::wstring> pkgs;
    std::wistringstream iss(text);
    std::wstring line;
    while (std::getline(iss, line)) {
        line = Trim(line);
        const std::wstring prefix = L"package:";
        size_t pos = line.find(prefix);
        if (pos != std::wstring::npos) {
            std::wstring pkg = Trim(line.substr(pos + prefix.size()));
            if (!pkg.empty()) pkgs.insert(pkg);
        }
    }
    return pkgs;
}

static std::vector<AppItem> QueryDevicePackages(const std::wstring& serial) {
    std::wstring outAll, outUser, outSys, outDis;
    DWORD code = 0;

    RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages --user 0", outAll, code, 20000);
    if (outAll.find(L"package:") == std::wstring::npos) {
        RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages", outAll, code, 20000);
    }
    RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages -3 --user 0", outUser, code, 15000);
    if (outUser.find(L"package:") == std::wstring::npos) {
        RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages -3", outUser, code, 15000);
    }
    RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages -s", outSys, code, 15000);
    RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages -d", outDis, code, 15000);

    auto allSet = ParsePackageLines(outAll);
    auto userSet = ParsePackageLines(outUser);
    auto sysSet = ParsePackageLines(outSys);
    auto disSet = ParsePackageLines(outDis);

    for (const auto& p : userSet) allSet.insert(p);

    std::vector<AppItem> items;
    items.reserve(allSet.size());
    for (const auto& pkg : allSet) {
        AppItem item;
        item.packageId = pkg;
        item.friendlyName = GetFriendlyAppName(pkg);
        item.isSystem = (userSet.count(pkg) == 0) && (sysSet.count(pkg) > 0 || !userSet.empty());
        item.isDisabled = disSet.count(pkg) > 0;
        item.isCritical = IsCriticalSystemPackage(pkg);
        items.push_back(item);
    }
    return items;
}

// ---------------------------------------------------------------------------
// UI Filtering, Sorting & Accessible ListView Population
// ---------------------------------------------------------------------------

static void UpdateCountLabel() {
    wchar_t buf[180];
    wsprintfW(
        buf,
        L"Seçilen: %d uygulama   |   Listelenen: %d / Toplam: %d uygulama",
        (int)g_checkedPackages.size(),
        (int)g_visibleIndices.size(),
        (int)g_allApps.size()
    );
    SetWindowTextW(g_hLblCount, buf);
    SetControlAccessibility(g_hLblCount, buf);
}

static void RefreshListView() {
    if (!g_hListApps) return;

    wchar_t searchBuf[256] = {0};
    GetWindowTextW(g_hEdtSearch, searchBuf, 255);
    std::wstring query = NormalizeForSearch(Trim(searchBuf));

    int filterIdx = (int)SendMessageW(g_hCmbFilter, CB_GETCURSEL, 0, 0);
    if (filterIdx < 0) filterIdx = 0;

    g_visibleIndices.clear();
    for (int i = 0; i < (int)g_allApps.size(); ++i) {
        const auto& app = g_allApps[i];
        if (filterIdx == 1 && app.isSystem) continue;
        if (filterIdx == 2 && !app.isSystem) continue;
        if (filterIdx == 3 && !app.isDisabled) continue;

        if (!query.empty()) {
            std::wstring hayName = NormalizeForSearch(app.friendlyName);
            std::wstring hayPkg = NormalizeForSearch(app.packageId);
            if (hayName.find(query) == std::wstring::npos && hayPkg.find(query) == std::wstring::npos) {
                continue;
            }
        }
        g_visibleIndices.push_back(i);
    }

    std::sort(g_visibleIndices.begin(), g_visibleIndices.end(), [](int a, int b) {
        const auto& A = g_allApps[a];
        const auto& B = g_allApps[b];
        int cmp = 0;
        switch (g_sortColumn) {
            case 0: cmp = _wcsicmp(A.friendlyName.c_str(), B.friendlyName.c_str()); break;
            case 1: cmp = _wcsicmp(A.packageId.c_str(), B.packageId.c_str()); break;
            case 2: cmp = (int)A.isSystem - (int)B.isSystem; break;
            case 3: cmp = (int)A.isDisabled - (int)B.isDisabled; break;
        }
        if (cmp == 0) cmp = _wcsicmp(A.packageId.c_str(), B.packageId.c_str());
        return g_sortAscending ? (cmp < 0) : (cmp > 0);
    });

    g_updatingList = true;
    SendMessageW(g_hListApps, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_hListApps);

    for (int row = 0; row < (int)g_visibleIndices.size(); ++row) {
        const auto& app = g_allApps[g_visibleIndices[row]];

        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = row;
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<wchar_t*>(app.friendlyName.c_str());
        lvi.lParam = g_visibleIndices[row];
        ListView_InsertItem(g_hListApps, &lvi);

        ListView_SetItemText(g_hListApps, row, 1, const_cast<wchar_t*>(app.packageId.c_str()));

        const wchar_t* typeStr = app.isSystem ? L"Sistem Uygulaması" : L"Kullanıcı Uygulaması";
        ListView_SetItemText(g_hListApps, row, 2, const_cast<wchar_t*>(typeStr));

        std::wstring statusStr = app.isDisabled ? L"Devre Dışı" : L"Aktif";
        if (app.isCritical) statusStr += L" (Kritik Sistem - Korumalı)";
        ListView_SetItemText(g_hListApps, row, 3, const_cast<wchar_t*>(statusStr.c_str()));

        if (g_checkedPackages.count(app.packageId) > 0) {
            ListView_SetCheckState(g_hListApps, row, TRUE);
        }
    }

    // Ensure first item has keyboard focus/selection anchor so screen readers read immediately on Tab
    if (!g_visibleIndices.empty()) {
        ListView_SetItemState(g_hListApps, 0, LVIS_FOCUSED | LVIS_SELECTED, LVIS_FOCUSED | LVIS_SELECTED);
    }

    SendMessageW(g_hListApps, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hListApps, nullptr, TRUE);
    g_updatingList = false;

    UpdateCountLabel();
}

static void SetControlsEnabled(bool enabled) {
    EnableWindow(g_hCmbDevices, enabled);
    EnableWindow(g_hBtnRefreshDev, enabled);
    EnableWindow(g_hEdtSearch, enabled);
    EnableWindow(g_hCmbFilter, enabled);
    EnableWindow(g_hBtnSelectAll, enabled);
    EnableWindow(g_hBtnClearSel, enabled);
    EnableWindow(g_hListApps, enabled);
    EnableWindow(g_hBtnUninstall, enabled);
    EnableWindow(g_hBtnDisable, enabled);
    EnableWindow(g_hBtnRestore, enabled);
    EnableWindow(g_hBtnClean, enabled);
}

// ---------------------------------------------------------------------------
// Background Workers
// ---------------------------------------------------------------------------

static void StartLoadPackagesAsync(const std::wstring& serial) {
    if (serial.empty() || g_busy.exchange(true)) return;
    SetControlsEnabled(false);
    SetStatusAndAnnounce(L"Telefondaki uygulamalar okunuyor, lütfen bekleyin...", true);
    SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(g_hProgress, PBM_SETPOS, 35, 0);

    std::thread([serial]() {
        auto apps = QueryDevicePackages(serial);
        auto* payload = new std::pair<std::wstring, std::vector<AppItem>>(serial, std::move(apps));
        if (!PostMessageW(g_hMainWnd, WM_APP_PACKAGES_READY, 0, (LPARAM)payload)) {
            delete payload;
            g_busy = false;
        }
    }).detach();
}

static void StartRefreshDevicesAsync(bool manualTrigger) {
    if (!g_adbReady.load() || g_busy.exchange(true)) return;
    if (manualTrigger) {
        SetStatusAndAnnounce(L"USB üzerinden bağlı Android telefon aranıyor...", true);
    }

    std::thread([manualTrigger]() {
        auto devs = QueryConnectedDevices();
        auto* payload = new std::pair<bool, std::vector<DeviceInfo>>(manualTrigger, std::move(devs));
        if (!PostMessageW(g_hMainWnd, WM_APP_DEVICES_READY, 0, (LPARAM)payload)) {
            delete payload;
            g_busy = false;
        }
    }).detach();
}

static void SaveRemovedPackageHistory(const std::wstring& pkg) {
    if (g_dataDir.empty()) return;
    std::wstring path = g_dataDir + L"\\kaldirilan_uygulamalar.txt";
    HANDLE hFile = CreateFileW(
        path.c_str(),
        FILE_APPEND_DATA,
        FILE_SHARE_READ,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (hFile != INVALID_HANDLE_VALUE) {
        std::string line = WideToUtf8(pkg) + "\n";
        DWORD written = 0;
        WriteFile(hFile, line.data(), (DWORD)line.size(), &written, nullptr);
        CloseHandle(hFile);
    }
}

enum class PackageOp {
    Uninstall,
    Disable,
    Restore
};

static void StartPackageOperationAsync(const std::wstring& serial, const std::vector<AppItem>& targets, PackageOp op) {
    if (serial.empty() || targets.empty() || g_busy.exchange(true)) return;

    SetControlsEnabled(false);
    SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, (int)targets.size()));
    SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);

    if (op == PackageOp::Uninstall) {
        AnnounceToScreenReader(L"Seçilen uygulamalar kaldırılıyor, lütfen bekleyin.");
    } else if (op == PackageOp::Disable) {
        AnnounceToScreenReader(L"Seçilen uygulamalar devre dışı bırakılıyor, lütfen bekleyin.");
    } else {
        AnnounceToScreenReader(L"Uygulamalar geri yükleniyor ve etkinleştiriliyor, lütfen bekleyin.");
    }

    std::thread([serial, targets, op]() {
        auto* res = new ActionResult();
        int step = 0;

        for (const auto& app : targets) {
            ++step;
            PostMessageW(g_hMainWnd, WM_APP_ACTION_PROG, (WPARAM)step, (LPARAM)targets.size());

            std::wstring out;
            DWORD code = 0;
            bool ok = false;

            if (op == PackageOp::Uninstall) {
                PostLog(L"Kaldırılıyor: " + app.friendlyName + L" (" + app.packageId + L")...");
                if (!app.isSystem) {
                    RunAdbCommand(L"-s \"" + serial + L"\" shell pm uninstall \"" + app.packageId + L"\"", out, code, 20000);
                    ok = (out.find(L"Success") != std::wstring::npos);
                }
                if (!ok) {
                    RunAdbCommand(L"-s \"" + serial + L"\" shell pm uninstall --user 0 \"" + app.packageId + L"\"", out, code, 20000);
                    ok = (out.find(L"Success") != std::wstring::npos);
                }
                if (!ok) {
                    RunAdbCommand(L"-s \"" + serial + L"\" shell pm uninstall -k --user 0 \"" + app.packageId + L"\"", out, code, 20000);
                    ok = (out.find(L"Success") != std::wstring::npos);
                }

                if (ok) {
                    res->successCount++;
                    SaveRemovedPackageHistory(app.packageId);
                    PostLog(L"Başarıyla kaldırıldı: " + app.friendlyName + L" (" + app.packageId + L")");
                } else {
                    res->failCount++;
                    PostLog(L"Kaldırılamadı: " + app.packageId + L" -> " + Trim(out));
                }
            } else if (op == PackageOp::Disable) {
                PostLog(L"Devre dışı bırakılıyor: " + app.friendlyName + L" (" + app.packageId + L")...");
                RunAdbCommand(L"-s \"" + serial + L"\" shell pm disable-user --user 0 \"" + app.packageId + L"\"", out, code, 15000);
                ok = (out.find(L"disabled-user") != std::wstring::npos || out.find(L"new state") != std::wstring::npos);
                if (ok) {
                    res->successCount++;
                    PostLog(L"Devre dışı bırakıldı: " + app.friendlyName);
                } else {
                    res->failCount++;
                    PostLog(L"Devre dışı bırakılamadı: " + app.packageId + L" -> " + Trim(out));
                }
            } else if (op == PackageOp::Restore) {
                PostLog(L"Etkinleştiriliyor / Geri yükleniyor: " + app.packageId + L"...");
                std::wstring out1, out2;
                RunAdbCommand(L"-s \"" + serial + L"\" shell cmd package install-existing \"" + app.packageId + L"\"", out1, code, 15000);
                RunAdbCommand(L"-s \"" + serial + L"\" shell pm enable \"" + app.packageId + L"\"", out2, code, 15000);
                ok = (out1.find(L"installed for user") != std::wstring::npos ||
                      out2.find(L"enabled") != std::wstring::npos ||
                      out2.find(L"new state") != std::wstring::npos);
                if (ok) {
                    res->successCount++;
                    PostLog(L"Etkinleştirildi / Geri yüklendi: " + app.packageId);
                } else {
                    res->failCount++;
                    PostLog(L"İşlem başarısız: " + app.packageId + L" -> " + Trim(out1 + L" " + out2));
                }
            }
        }

        wchar_t summary[256];
        if (op == PackageOp::Uninstall) {
            res->summaryTitle = L"Kaldırma İşlemi Tamamlandı";
            wsprintfW(summary, L"Başarıyla kaldırılan: %d uygulama.\nBaşarısız olan: %d uygulama.", res->successCount, res->failCount);
        } else if (op == PackageOp::Disable) {
            res->summaryTitle = L"Devre Dışı Bırakma Tamamlandı";
            wsprintfW(summary, L"Devre dışı bırakılan: %d uygulama.\nBaşarısız olan: %d uygulama.", res->successCount, res->failCount);
        } else {
            res->summaryTitle = L"Geri Yükleme ve Etkinleştirme Tamamlandı";
            wsprintfW(summary, L"Geri yüklenen veya etkinleştirilen: %d uygulama.\nBaşarısız olan: %d uygulama.", res->successCount, res->failCount);
        }
        res->summaryBody = summary;

        if (!PostMessageW(g_hMainWnd, WM_APP_ACTION_DONE, 0, (LPARAM)res)) {
            delete res;
            g_busy = false;
        }
    }).detach();
}

// ---------------------------------------------------------------------------
// Dialogs & User Actions
// ---------------------------------------------------------------------------

static void ShowUsbHelpDialog(HWND hParent) {
    const wchar_t* helpText =
        L"Telefonunuzu AslanAndırovit'e bağlamak için şu 3 adımı izleyin:\n\n"
        L"1. Geliştirici Seçeneklerini Açın:\n"
        L"   - Telefonda Ayarlar, ardından Telefon Hakkında bölümüne girin.\n"
        L"   - Derleme Numarası'na (Xiaomi cihazlarda MIUI veya HyperOS Sürümü'ne) arka arkaya 7 kez dokunun.\n"
        L"   - Artık bir geliştiricisiniz uyarısını duyacaksınız.\n\n"
        L"2. USB Hata Ayıklamayı Açın:\n"
        L"   - Ayarlar, ardından Sistem veya Ek Ayarlar içinden Geliştirici Seçenekleri'ne girin.\n"
        L"   - USB Hata Ayıklama anahtarını Açık konuma getirin.\n"
        L"   - Xiaomi ve POCO telefonlarda ek olarak USB Hata Ayıklama Güvenlik Ayarları seçeneğini de açın.\n\n"
        L"3. USB Kablosuyla Bağlayın ve İzin Verin:\n"
        L"   - Telefonu USB kablosuyla bilgisayara takın.\n"
        L"   - Telefon ekranında çıkan USB hata ayıklamaya izin verilsin mi penceresinde,\n"
        L"     Bu bilgisayara her zaman izin ver kutusunu işaretleyip İzin Ver düğmesine dokunun.\n\n"
        L"Klavye Kısayolları:\n"
        L"   - Alt+U: Uygulama listesine git (Yukarı/Aşağı ok ile gezin, Boşluk ile işaretleyin)\n"
        L"   - Ctrl+F veya Alt+A: Uygulama arama kutusuna git\n"
        L"   - Alt+F: Kategori filtresini değiştir\n"
        L"   - Alt+K veya Delete: Seçilen uygulamaları kaldır\n"
        L"   - Alt+E: Güvenli depolama, önbellek ve kalıntı temizliği\n"
        L"   - F5 veya Alt+Y: Cihazı ve listeyi yenile";

    MessageBoxW(hParent, helpText, L"AslanAndırovit — USB Bağlantı ve Klavye Rehberi", MB_OK | MB_ICONINFORMATION);
}

static std::vector<AppItem> CollectCheckedApps() {
    std::vector<AppItem> out;
    for (const auto& app : g_allApps) {
        if (g_checkedPackages.count(app.packageId) > 0) {
            out.push_back(app);
        }
    }
    return out;
}

static void HandleUninstallOrDisable(PackageOp op) {
    if (g_activeSerial.empty()) {
        MessageBoxW(
            g_hMainWnd,
            L"Lütfen önce USB hata ayıklaması açık bir Android telefon bağlayın. Yardım için F1 tuşuna basabilirsiniz.",
            L"Telefon Bağlı Değil",
            MB_OK | MB_ICONWARNING
        );
        return;
    }

    auto selected = CollectCheckedApps();
    if (selected.empty()) {
        MessageBoxW(
            g_hMainWnd,
            L"Hiçbir uygulama seçilmedi. Lütfen uygulama listesinde (Alt+U) yön tuşlarıyla ilerleyip Boşluk tuşuyla kaldırmak istediğiniz uygulamaları işaretleyin.",
            L"Uygulama Seçilmedi",
            MB_OK | MB_ICONINFORMATION
        );
        SetFocus(g_hListApps);
        return;
    }

    std::vector<std::wstring> criticalFound;
    for (const auto& a : selected) {
        if (a.isCritical) {
            criticalFound.push_back(a.friendlyName + L" (" + a.packageId + L")");
        }
    }

    if (!criticalFound.empty()) {
        std::wstring warn =
            L"Dikkat! Seçtiğiniz uygulamalar arasında telefonun veya TalkBack ekran okuyucusunun çalışması için kritik sistem bileşenleri var:\n\n";
        for (size_t i = 0; i < criticalFound.size() && i < 6; ++i) {
            warn += L"  - " + criticalFound[i] + L"\n";
        }
        warn += L"\nTelefonun veya erişilebilirlik servislerinin zarar görmemesi için bu kritik paketlerin seçimi otomatik olarak kaldırıldı.";
        for (const auto& a : selected) {
            if (a.isCritical) g_checkedPackages.erase(a.packageId);
        }
        RefreshListView();
        MessageBoxW(g_hMainWnd, warn.c_str(), L"Kritik Sistem ve Erişilebilirlik Koruması", MB_OK | MB_ICONWARNING);
        return;
    }

    std::wstring preview;
    for (size_t i = 0; i < selected.size() && i < 10; ++i) {
        preview += L"  - " + selected[i].friendlyName + L" (" + selected[i].packageId + L")\n";
    }
    if (selected.size() > 10) {
        wchar_t more[64];
        wsprintfW(more, L"  ... ve %d uygulama daha\n", (int)(selected.size() - 10));
        preview += more;
    }

    wchar_t header[160];
    if (op == PackageOp::Uninstall) {
        wsprintfW(header, L"Seçilen %d uygulamayı telefondan kaldırmak istediğinize emin misiniz?\n\n", (int)selected.size());
    } else {
        wsprintfW(header, L"Seçilen %d uygulamayı devre dışı bırakmak istediğinize emin misiniz?\n\n", (int)selected.size());
    }

    std::wstring prompt = std::wstring(header) + preview;
    int ans = MessageBoxW(
        g_hMainWnd,
        prompt.c_str(),
        op == PackageOp::Uninstall ? L"Uygulama Kaldırma Onayı" : L"Devre Dışı Bırakma Onayı",
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
    );
    if (ans != IDYES) return;

    StartPackageOperationAsync(g_activeSerial, selected, op);
}

static void HandleRestoreApps() {
    if (g_activeSerial.empty()) {
        MessageBoxW(
            g_hMainWnd,
            L"Lütfen önce USB hata ayıklaması açık bir Android telefon bağlayın.",
            L"Telefon Bağlı Değil",
            MB_OK | MB_ICONWARNING
        );
        return;
    }

    auto selected = CollectCheckedApps();
    if (!selected.empty()) {
        StartPackageOperationAsync(g_activeSerial, selected, PackageOp::Restore);
        return;
    }

    std::vector<AppItem> fromHistory;
    if (!g_dataDir.empty()) {
        std::wstring path = g_dataDir + L"\\kaldirilan_uygulamalar.txt";
        HANDLE hFile = CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (hFile != INVALID_HANDLE_VALUE) {
            std::string raw;
            char buf[4096];
            DWORD readBytes = 0;
            while (ReadFile(hFile, buf, sizeof(buf), &readBytes, nullptr) && readBytes > 0) {
                raw.append(buf, readBytes);
            }
            CloseHandle(hFile);
            std::istringstream iss(raw);
            std::set<std::wstring> uniquePkgs;
            std::string line;
            while (std::getline(iss, line)) {
                std::wstring pkg = Trim(Utf8ToWide(line));
                if (!pkg.empty()) uniquePkgs.insert(pkg);
            }
            for (const auto& pkg : uniquePkgs) {
                AppItem item;
                item.packageId = pkg;
                item.friendlyName = GetFriendlyAppName(pkg);
                fromHistory.push_back(item);
            }
        }
    }

    if (fromHistory.empty()) {
        MessageBoxW(
            g_hMainWnd,
            L"Etkinleştirmek istediğiniz devre dışı uygulamaları listeden işaretleyin.\n\n"
            L"Bu bilgisayarda AslanAndırovit ile daha önce kaldırılmış bir sistem uygulaması kaydı bulunamadı.",
            L"Geri Yükleme ve Etkinleştirme",
            MB_OK | MB_ICONINFORMATION
        );
        return;
    }

    wchar_t msg[320];
    wsprintfW(
        msg,
        L"Daha önce bu programla kaldırdığınız %d sistem uygulamasını telefona geri yüklemek ister misiniz?",
        (int)fromHistory.size()
    );
    if (MessageBoxW(g_hMainWnd, msg, L"Kaldırılan Uygulamaları Geri Yükle", MB_YESNO | MB_ICONQUESTION) == IDYES) {
        StartPackageOperationAsync(g_activeSerial, fromHistory, PackageOp::Restore);
    }
}


// ---------------------------------------------------------------------------
// Safe Storage, Cache & Uninstalled App Residual Cleaner
// ---------------------------------------------------------------------------

static long long QueryFreeSpaceKb(const std::wstring& serial) {
    std::wstring out;
    DWORD code = 0;
    RunAdbCommand(
        L"-s \"" + serial + L"\" shell sh -c \"df -k /data 2>/dev/null || df -k /sdcard 2>/dev/null\"",
        out, code, 10000
    );
    std::wistringstream iss(out);
    std::wstring line;
    while (std::getline(iss, line)) {
        std::wistringstream ls(line);
        std::wstring c1, c2, c3, c4;
        if (ls >> c1 >> c2 >> c3 >> c4) {
            bool allDigits = !c4.empty();
            for (wchar_t ch : c4) {
                if (ch < L'0' || ch > L'9') { allDigits = false; break; }
            }
            if (allDigits) {
                try { return std::stoll(c4); } catch (...) {}
            }
        }
    }
    return -1;
}

static long long QueryDuKb(const std::wstring& serial, const std::wstring& shellExpr) {
    std::wstring out;
    DWORD code = 0;
    RunAdbCommand(L"-s \"" + serial + L"\" shell sh -c \"" + shellExpr + L"\"", out, code, 18000);
    long long total = 0;
    std::wistringstream iss(out);
    std::wstring line;
    while (std::getline(iss, line)) {
        std::wistringstream ls(line);
        std::wstring first;
        if (ls >> first) {
            bool allDigits = !first.empty();
            for (wchar_t ch : first) {
                if (ch < L'0' || ch > L'9') { allDigits = false; break; }
            }
            if (allDigits) {
                try { total += std::stoll(first); } catch (...) {}
            }
        }
    }
    return total;
}

static void HandleStorageClean() {
    if (g_activeSerial.empty()) {
        MessageBoxW(
            g_hMainWnd,
            L"Lütfen önce USB hata ayıklaması açık bir Android telefon bağlayın. Yardım için F1 tuşuna basabilirsiniz.",
            L"Telefon Bağlı Değil",
            MB_OK | MB_ICONWARNING
        );
        return;
    }
    if (g_busy.exchange(true)) return;

    SetControlsEnabled(false);
    SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(g_hProgress, PBM_SETPOS, 25, 0);
    SetStatusAndAnnounce(L"Telefondaki önbellekler ve gereksiz kalıntılar taranıyor, lütfen bekleyin...", true);
    AppendLogLineUI(L"Depolama ve kalıntı taraması başlatıldı...");

    std::wstring serial = g_activeSerial;
    std::set<std::wstring> fallbackInstalled;
    for (const auto& a : g_allApps) fallbackInstalled.insert(a.packageId);

    std::thread([serial, fallbackInstalled]() {
        auto* rep = new StorageScanReport();
        rep->serial = serial;
        rep->freeBeforeKb = QueryFreeSpaceKb(serial);
        rep->extCacheKb = QueryDuKb(serial, L"du -sk /sdcard/Android/data/*/cache /sdcard/Android/data/*/code_cache 2>/dev/null");
        rep->thumbKb = QueryDuKb(serial, L"du -sk /sdcard/DCIM/.thumbnails /sdcard/Pictures/.thumbnails /sdcard/Movies/.thumbnails 2>/dev/null");
        rep->tempKb = QueryDuKb(serial, L"du -sk /sdcard/MIUI/debug_log /sdcard/temp /sdcard/tmp 2>/dev/null");

        std::wstring outPkgs;
        DWORD code = 0;
        RunAdbCommand(L"-s \"" + serial + L"\" shell pm list packages -u", outPkgs, code, 15000);
        auto installedAll = ParsePackageLines(outPkgs);
        if (installedAll.empty()) installedAll = fallbackInstalled;

        if (!installedAll.empty()) {
            std::wstring outDirs;
            RunAdbCommand(
                L"-s \"" + serial + L"\" shell ls -1 /sdcard/Android/data 2>/dev/null",
                outDirs, code, 12000
            );
            auto collectOrphans = [&](const std::wstring& baseDir, const std::wstring& lsOut) {
                std::wistringstream iss(lsOut);
                std::wstring name;
                while (std::getline(iss, name)) {
                    name = Trim(name);
                    if (name.empty() || name.find(L'.') == std::wstring::npos) continue;
                    if (name.find(L'/') != std::wstring::npos || name.find(L' ') != std::wstring::npos || name.find(L"..") != std::wstring::npos) continue;
                    if (installedAll.count(name) > 0 || IsCriticalSystemPackage(name) || IsCleanerSafeSkipPrefix(name)) continue;
                    rep->orphans.push_back(baseDir + L"/" + name);
                }
            };
            collectOrphans(L"/sdcard/Android/data", outDirs);

            std::wstring outObb;
            RunAdbCommand(
                L"-s \"" + serial + L"\" shell ls -1 /sdcard/Android/obb 2>/dev/null",
                outObb, code, 12000
            );
            collectOrphans(L"/sdcard/Android/obb", outObb);

            if (!rep->orphans.empty()) {
                std::wstring duCmd = L"du -sk";
                size_t limit = std::min<size_t>(rep->orphans.size(), 120);
                for (size_t i = 0; i < limit; ++i) {
                    duCmd += L" '" + rep->orphans[i] + L"'";
                }
                duCmd += L" 2>/dev/null";
                rep->orphanKb = QueryDuKb(serial, duCmd);
            }
        }

        if (!PostMessageW(g_hMainWnd, WM_APP_CLEAN_SCAN_DONE, 0, (LPARAM)rep)) {
            delete rep;
            g_busy = false;
        }
    }).detach();
}

static void StartStorageCleanExecutionAsync(const StorageScanReport& rep) {
    if (rep.serial.empty() || g_busy.exchange(true)) return;
    SetControlsEnabled(false);
    SendMessageW(g_hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 5));
    SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
    SetStatusAndAnnounce(L"Gereksiz dosyalar ve önbellekler temizleniyor, lütfen bekleyin...", true);

    std::thread([rep]() {
        DWORD code = 0;
        std::wstring out;

        PostMessageW(g_hMainWnd, WM_APP_ACTION_PROG, 1, 5);
        PostLog(L"1/5: Sistem ve dahili uygulama önbellekleri temizleniyor (pm trim-caches)...");
        RunAdbCommand(L"-s \"" + rep.serial + L"\" shell pm trim-caches 999999999999", out, code, 35000);

        PostMessageW(g_hMainWnd, WM_APP_ACTION_PROG, 2, 5);
        PostLog(L"2/5: Harici uygulama önbellek klasörleri temizleniyor...");
        RunAdbCommand(
            L"-s \"" + rep.serial + L"\" shell sh -c \"for d in /sdcard/Android/data/*/cache /sdcard/Android/data/*/code_cache; do [ -d \\\"$d\\\" ] && rm -rf \\\"$d\\\"/* 2>/dev/null; done\"",
            out, code, 30000
        );

        PostMessageW(g_hMainWnd, WM_APP_ACTION_PROG, 3, 5);
        PostLog(L"3/5: Galeri küçük resim önbellekleri (.thumbnails) temizleniyor...");
        RunAdbCommand(
            L"-s \"" + rep.serial + L"\" shell sh -c \"for d in /sdcard/DCIM/.thumbnails /sdcard/Pictures/.thumbnails /sdcard/Movies/.thumbnails; do [ -d \\\"$d\\\" ] && rm -rf \\\"$d\\\"/* 2>/dev/null; done\"",
            out, code, 25000
        );

        PostMessageW(g_hMainWnd, WM_APP_ACTION_PROG, 4, 5);
        PostLog(L"4/5: Geçici dosyalar ve hata günlükleri temizleniyor...");
        RunAdbCommand(
            L"-s \"" + rep.serial + L"\" shell sh -c \"for d in /sdcard/MIUI/debug_log /sdcard/temp /sdcard/tmp; do [ -d \\\"$d\\\" ] && rm -rf \\\"$d\\\"/* 2>/dev/null; done\"",
            out, code, 20000
        );

        PostMessageW(g_hMainWnd, WM_APP_ACTION_PROG, 5, 5);
        int removed = 0;
        if (!rep.orphans.empty()) {
            PostLog(L"5/5: " + std::to_wstring(rep.orphans.size()) + L" adet kaldırılmış uygulama kalıntısı siliniyor...");
            for (const auto& dpath : rep.orphans) {
                if (dpath.rfind(L"/sdcard/Android/data/", 0) == 0 || dpath.rfind(L"/sdcard/Android/obb/", 0) == 0) {
                    if (RunAdbCommand(L"-s \"" + rep.serial + L"\" shell rm -rf \"" + dpath + L"\"", out, code, 12000) && code == 0) {
                        ++removed;
                    }
                }
            }
        } else {
            PostLog(L"5/5: Kaldırılmış uygulama kalıntısı bulunmadı.");
        }

        auto* res = new StorageCleanResult();
        res->freeBeforeKb = rep.freeBeforeKb;
        res->freeAfterKb = QueryFreeSpaceKb(rep.serial);
        res->removedOrphans = removed;

        if (!PostMessageW(g_hMainWnd, WM_APP_CLEAN_DONE, 0, (LPARAM)res)) {
            delete res;
            g_busy = false;
        }
    }).detach();
}

// ---------------------------------------------------------------------------
// Splash Screen Window (Açılış Logosu)
// ---------------------------------------------------------------------------

static void CloseSplashAndActivateMain() {
    if (!g_splashActive) return;
    g_splashActive = false;

    if (g_hSplashWnd) {
        KillTimer(g_hSplashWnd, IDT_SPLASH_CLOSE);
        if (g_hSplashAlert) ClearControlAccessibility(g_hSplashAlert);
        DestroyWindow(g_hSplashWnd);
        g_hSplashWnd = nullptr;
        g_hSplashAlert = nullptr;
    }

    if (g_hMainWnd) {
        ShowWindow(g_hMainWnd, SW_SHOW);
        UpdateWindow(g_hMainWnd);
        SetForegroundWindow(g_hMainWnd);
        SetFocus(!g_allApps.empty() ? g_hListApps : g_hCmbDevices);

        if (!g_pendingPostSplashAnnouncement.empty()) {
            std::wstring pending = g_pendingPostSplashAnnouncement;
            g_pendingPostSplashAnnouncement.clear();
            AnnounceToScreenReader(pending);
        } else {
            AnnounceToScreenReader(
                L"AslanAndırovit hazır. Android telefonunuzu USB hata ayıklaması açık şekilde bilgisayara bağlayın. Rehber için F1 tuşuna basın."
            );
        }
    }
}

static LRESULT CALLBACK SplashWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_hSplashAlert = CreateWindowExW(
                0, L"STATIC",
                L"AslanAndırovit açılıyor, Aslan Technologies. Lütfen bekleyin...",
                WS_CHILD | WS_VISIBLE,
                0, 0, 1, 1, hWnd, nullptr, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hSplashAlert,
                L"AslanAndırovit açılıyor, Aslan Technologies. Lütfen bekleyin...",
                nullptr,
                ROLE_SYSTEM_ALERT
            );
            NotifyWinEvent(EVENT_SYSTEM_ALERT, g_hSplashAlert, OBJID_CLIENT, CHILDID_SELF);
            SetTimer(hWnd, IDT_SPLASH_CLOSE, 2300, nullptr);
            return 0;
        }

        case WM_TIMER: {
            if (wParam == IDT_SPLASH_CLOSE) {
                CloseSplashAndActivateMain();
            }
            return 0;
        }

        case WM_KEYDOWN: {
            if (wParam == VK_ESCAPE || wParam == VK_RETURN || wParam == VK_SPACE) {
                CloseSplashAndActivateMain();
                return 0;
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            CloseSplashAndActivateMain();
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc{};
            GetClientRect(hWnd, &rc);
            int W = rc.right - rc.left;
            int H = rc.bottom - rc.top;
            int footerH = Scale(46);
            int imgH = std::max(1, H - footerH);

            HBRUSH darkBg = CreateSolidBrush(RGB(18, 21, 26));
            FillRect(hdc, &rc, darkBg);
            DeleteObject(darkBg);

            if (g_pSplashImage) {
                Gdiplus::Graphics g(hdc);
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                g.DrawImage(g_pSplashImage, 0, 0, W, imgH);
            }

            // Crimson accent bar
            HBRUSH redBrush = CreateSolidBrush(RGB(196, 36, 48));
            RECT accentRc = {0, imgH, W, imgH + Scale(3)};
            FillRect(hdc, &accentRc, redBrush);
            DeleteObject(redBrush);

            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ oldFont = SelectObject(hdc, g_hFontBold);
            SetTextColor(hdc, RGB(235, 238, 244));
            RECT txtRc = {Scale(16), imgH + Scale(4), W - Scale(16), H};
            DrawTextW(
                hdc,
                L"AslanAndırovit v2.0.4 başlatılıyor — Android USB Uygulama Yöneticisi",
                -1,
                &txtRc,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE
            );
            SelectObject(hdc, oldFont);

            EndPaint(hWnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Layout Management
// ---------------------------------------------------------------------------

static void LayoutControls(HWND hWnd) {
    RECT rc{};
    GetClientRect(hWnd, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;

    int pad = Scale(14);
    int bannerH = Scale(66);
    int rowH = Scale(28);

    // Keep invisible screen-reader live alert positioned cleanly at 0,0 (1x1 visible child)
    MoveWindow(g_hLblLiveAlert, 0, 0, 1, 1, FALSE);

    // Row 1: Device label + Combo + Refresh + Help
    int y = bannerH + Scale(10);
    int lblDevW = Scale(52);
    int btnHelpW = Scale(195);
    int btnRefW = Scale(145);
    int cmbDevW = std::max(Scale(180), W - 2 * pad - lblDevW - btnRefW - btnHelpW - Scale(22));

    MoveWindow(g_hLblDevices, pad, y + Scale(5), lblDevW, Scale(20), TRUE);
    MoveWindow(g_hCmbDevices, pad + lblDevW + Scale(4), y, cmbDevW, Scale(240), TRUE);
    MoveWindow(g_hBtnRefreshDev, pad + lblDevW + Scale(4) + cmbDevW + Scale(8), y - Scale(1), btnRefW, rowH, TRUE);
    MoveWindow(g_hBtnHelp, pad + lblDevW + Scale(4) + cmbDevW + Scale(8) + btnRefW + Scale(8), y - Scale(1), btnHelpW, rowH, TRUE);

    // Status line
    y += rowH + Scale(6);
    MoveWindow(g_hLblStatus, pad, y, W - 2 * pad, Scale(20), TRUE);

    // Row 2: Search label + Search edit + Filter label + Filter combo + Select All + Clear
    y += Scale(26);
    int lblSearchW = Scale(36);
    int lblFilW = Scale(46);
    int cmbFilW = Scale(220);
    int btnSelW = Scale(112);
    int btnClrW = Scale(122);
    int searchW = std::max(
        Scale(140),
        W - 2 * pad - lblSearchW - lblFilW - cmbFilW - btnSelW - btnClrW - Scale(34)
    );

    int x = pad;
    MoveWindow(g_hLblSearch, x, y + Scale(5), lblSearchW, Scale(20), TRUE);
    x += lblSearchW + Scale(4);
    MoveWindow(g_hEdtSearch, x, y, searchW, rowH, TRUE);
    x += searchW + Scale(10);
    MoveWindow(g_hLblFilter, x, y + Scale(5), lblFilW, Scale(20), TRUE);
    x += lblFilW + Scale(4);
    MoveWindow(g_hCmbFilter, x, y, cmbFilW, Scale(200), TRUE);
    x += cmbFilW + Scale(8);
    MoveWindow(g_hBtnSelectAll, x, y - Scale(1), btnSelW, rowH, TRUE);
    x += btnSelW + Scale(8);
    MoveWindow(g_hBtnClearSel, x, y - Scale(1), btnClrW, rowH, TRUE);

    // Bottom section heights
    int logH = Scale(96);
    int lblLogH = Scale(18);
    int progH = Scale(15);
    int actionH = Scale(38);
    int countH = Scale(20);

    int logY = H - pad - logH;
    int lblLogY = logY - Scale(3) - lblLogH;
    int progY = lblLogY - Scale(6) - progH;
    int actionY = progY - Scale(9) - actionH;
    int countY = actionY - Scale(6) - countH;

    // List header label + ListView
    int lblListY = y + rowH + Scale(8);
    int listTop = lblListY + Scale(20);
    int listH = std::max(Scale(110), countY - Scale(6) - listTop);

    MoveWindow(g_hLblList, pad, lblListY, W - 2 * pad, Scale(18), TRUE);
    MoveWindow(g_hListApps, pad, listTop, W - 2 * pad, listH, TRUE);
    MoveWindow(g_hLblCount, pad, countY, W - 2 * pad, countH, TRUE);

    int btnUninstW = Scale(245);
    int btnDisW = Scale(155);
    int btnResW = Scale(195);
    int btnCleanW = Scale(180);
    int gap = Scale(8);
    int ax = pad;
    MoveWindow(g_hBtnUninstall, ax, actionY, btnUninstW, actionH, TRUE);
    ax += btnUninstW + gap;
    MoveWindow(g_hBtnDisable, ax, actionY, btnDisW, actionH, TRUE);
    ax += btnDisW + gap;
    MoveWindow(g_hBtnRestore, ax, actionY, btnResW, actionH, TRUE);
    ax += btnResW + gap;
    MoveWindow(g_hBtnClean, ax, actionY, btnCleanW, actionH, TRUE);

    MoveWindow(g_hProgress, pad, progY, W - 2 * pad, progH, TRUE);
    MoveWindow(g_hLblLog, pad, lblLogY, W - 2 * pad, lblLogH, TRUE);
    MoveWindow(g_hEdtLog, pad, logY, W - 2 * pad, logH, TRUE);

    int lvW = W - 2 * pad - Scale(24);
    if (lvW > Scale(300)) {
        ListView_SetColumnWidth(g_hListApps, 0, (int)(lvW * 0.33));
        ListView_SetColumnWidth(g_hListApps, 1, (int)(lvW * 0.35));
        ListView_SetColumnWidth(g_hListApps, 2, (int)(lvW * 0.16));
        ListView_SetColumnWidth(g_hListApps, 3, (int)(lvW * 0.16));
    }
}

// ---------------------------------------------------------------------------
// Main Window Procedure
// ---------------------------------------------------------------------------

static LRESULT CALLBACK MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_hBrushBg = CreateSolidBrush(RGB(245, 246, 249));
            g_hBrushBanner = CreateSolidBrush(RGB(22, 25, 31));

            // Dedicated MSAA live alert label for screen readers
            g_hLblLiveAlert = CreateWindowExW(
                0, L"STATIC", L"",
                WS_CHILD | WS_VISIBLE,
                0, 0, 1, 1, hWnd, (HMENU)IDC_LBL_LIVE_ALERT, g_hInst, nullptr
            );
            SetControlAccessibility(g_hLblLiveAlert, L"Bildirim alanı", nullptr, ROLE_SYSTEM_ALERT);

            // 1. Device selector group (Label immediately precedes ComboBox for MSAA association)
            g_hLblDevices = CreateWindowExW(
                0, L"STATIC", L"&Cihaz:",
                WS_CHILD | WS_VISIBLE,
                0, 0, 50, 20, hWnd, (HMENU)IDC_LBL_DEVICES, g_hInst, nullptr
            );
            g_hCmbDevices = CreateWindowExW(
                0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                0, 0, 100, 200, hWnd, (HMENU)IDC_CMB_DEVICES, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hCmbDevices,
                L"Bağlı Android Cihaz Seçimi",
                L"USB ile bağlı Android telefonu seçin. Kısayol Alt+C."
            );

            g_hBtnRefreshDev = CreateWindowExW(
                0, L"BUTTON", L"Cihazı &Yenile (F5)",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 28, hWnd, (HMENU)IDC_BTN_REFRESH_DEV, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnRefreshDev,
                L"Cihazı ve Uygulama Listesini Yenile",
                L"USB bağlantısını ve telefondaki uygulama listesini yeniler. Kısayol F5 veya Alt+Y."
            );

            g_hBtnHelp = CreateWindowExW(
                0, L"BUTTON", L"USB Bağlantı &Rehberi (F1)",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 28, hWnd, (HMENU)IDC_BTN_HELP, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnHelp,
                L"USB Hata Ayıklama Bağlantı ve Klavye Rehberi",
                L"Telefonu bağlama adımlarını ve ekran okuyucu kısayollarını gösterir. Kısayol F1 veya Alt+R."
            );

            g_hLblStatus = CreateWindowExW(
                0, L"STATIC", L"Gömülü ADB motoru hazırlanıyor...",
                WS_CHILD | WS_VISIBLE,
                0, 0, 400, 20, hWnd, (HMENU)IDC_LBL_STATUS, g_hInst, nullptr
            );
            SetControlAccessibility(g_hLblStatus, L"Durum bilgisi", nullptr, ROLE_SYSTEM_STATUSBAR);

            // 2. Search & Category Filter group
            g_hLblSearch = CreateWindowExW(
                0, L"STATIC", L"&Ara:",
                WS_CHILD | WS_VISIBLE,
                0, 0, 40, 20, hWnd, (HMENU)IDC_LBL_SEARCH, g_hInst, nullptr
            );
            g_hEdtSearch = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                0, 0, 200, 28, hWnd, (HMENU)IDC_EDT_SEARCH, g_hInst, nullptr
            );
            SendMessageW(g_hEdtSearch, EM_SETCUEBANNER, FALSE, (LPARAM)L"Uygulama adı veya paket kimliği yazın...");
            SetControlAccessibility(
                g_hEdtSearch,
                L"Uygulama Ara",
                L"Aramak istediğiniz uygulamanın adını veya paket kimliğini yazın. Kısayol Ctrl+F veya Alt+A."
            );

            g_hLblFilter = CreateWindowExW(
                0, L"STATIC", L"&Filtre:",
                WS_CHILD | WS_VISIBLE,
                0, 0, 46, 20, hWnd, (HMENU)IDC_LBL_FILTER, g_hInst, nullptr
            );
            g_hCmbFilter = CreateWindowExW(
                0, WC_COMBOBOXW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                0, 0, 200, 200, hWnd, (HMENU)IDC_CMB_FILTER, g_hInst, nullptr
            );
            SendMessageW(g_hCmbFilter, CB_ADDSTRING, 0, (LPARAM)L"Tüm Uygulamalar");
            SendMessageW(g_hCmbFilter, CB_ADDSTRING, 0, (LPARAM)L"Kullanıcı Uygulamaları (İndirilen)");
            SendMessageW(g_hCmbFilter, CB_ADDSTRING, 0, (LPARAM)L"Sistem ve Önyüklü Uygulamalar");
            SendMessageW(g_hCmbFilter, CB_ADDSTRING, 0, (LPARAM)L"Devre Dışı Bırakılanlar");
            SendMessageW(g_hCmbFilter, CB_SETCURSEL, 0, 0);
            SetControlAccessibility(
                g_hCmbFilter,
                L"Uygulama Kategori Filtresi",
                L"Tüm uygulamalar, kullanıcı uygulamaları veya sistem uygulamaları arasında filtreleme yapar. Kısayol Alt+F."
            );

            g_hBtnSelectAll = CreateWindowExW(
                0, L"BUTTON", L"&Tümünü Seç",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 28, hWnd, (HMENU)IDC_BTN_SELECT_ALL, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnSelectAll,
                L"Listedeki Tüm Uygulamaları Seç",
                L"Ekranda listelenen kritik olmayan tüm uygulamaları işaretler. Kısayol Alt+T."
            );

            g_hBtnClearSel = CreateWindowExW(
                0, L"BUTTON", L"Seçimi Te&mizle",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 28, hWnd, (HMENU)IDC_BTN_CLEAR_SEL, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnClearSel,
                L"Tüm Seçimleri Temizle",
                L"İşaretlenmiş tüm uygulamaların seçimini kaldırır. Kısayol Alt+M."
            );

            // 3. Accessible App ListView
            g_hLblList = CreateWindowExW(
                0, L"STATIC", L"Telefondaki &Uygulamalar (Yön tuşlarıyla gezin, Boşluk tuşuyla işaretleyin):",
                WS_CHILD | WS_VISIBLE,
                0, 0, 500, 18, hWnd, (HMENU)IDC_LBL_LIST, g_hInst, nullptr
            );
            g_hListApps = CreateWindowExW(
                WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
                0, 0, 400, 300, hWnd, (HMENU)IDC_LIST_APPS, g_hInst, nullptr
            );
            ListView_SetExtendedListViewStyle(
                g_hListApps,
                LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER
            );
            SetControlAccessibility(
                g_hListApps,
                L"Telefondaki Uygulamalar Listesi",
                L"Yukarı ve aşağı ok tuşlarıyla uygulamalar arasında gezin, Boşluk tuşuyla işaretleyin, Alt+K veya Delete ile seçilenleri kaldırın."
            );

            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            col.pszText = const_cast<wchar_t*>(L"Uygulama Adı");
            col.cx = Scale(260);
            ListView_InsertColumn(g_hListApps, 0, &col);

            col.pszText = const_cast<wchar_t*>(L"Paket Kimliği (ID)");
            col.cx = Scale(300);
            ListView_InsertColumn(g_hListApps, 1, &col);

            col.pszText = const_cast<wchar_t*>(L"Tür");
            col.cx = Scale(140);
            ListView_InsertColumn(g_hListApps, 2, &col);

            col.pszText = const_cast<wchar_t*>(L"Durum");
            col.cx = Scale(130);
            ListView_InsertColumn(g_hListApps, 3, &col);

            g_hLblCount = CreateWindowExW(
                0, L"STATIC", L"Seçilen: 0 uygulama   |   Toplam: 0 uygulama",
                WS_CHILD | WS_VISIBLE,
                0, 0, 400, 20, hWnd, (HMENU)IDC_LBL_COUNT, g_hInst, nullptr
            );
            SetControlAccessibility(g_hLblCount, L"Seçilen: 0 uygulama, Toplam: 0 uygulama");

            // 4. Action Buttons
            g_hBtnUninstall = CreateWindowExW(
                0, L"BUTTON", L"Seçilen Uygulamaları &Kaldır (Delete)",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 245, 36, hWnd, (HMENU)IDC_BTN_UNINSTALL, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnUninstall,
                L"Seçilen Uygulamaları Telefondan Kaldır",
                L"İşaretlediğiniz uygulamaları onay alarak telefondan kaldırır. Kısayol Alt+K veya listede Delete."
            );

            g_hBtnDisable = CreateWindowExW(
                0, L"BUTTON", L"&Devre Dışı Bırak",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 160, 36, hWnd, (HMENU)IDC_BTN_DISABLE, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnDisable,
                L"Seçilen Uygulamaları Devre Dışı Bırak",
                L"İşaretlediğiniz uygulamaları silmeden dondurur. Kısayol Alt+D."
            );

            g_hBtnRestore = CreateWindowExW(
                0, L"BUTTON", L"&Geri Yükle / Etkinleştir",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 180, 36, hWnd, (HMENU)IDC_BTN_RESTORE, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnRestore,
                L"Uygulamaları Geri Yükle veya Etkinleştir",
                L"Devre dışı bırakılan veya daha önce kaldırılan sistem uygulamalarını geri yükler. Kısayol Alt+G."
            );

            g_hBtnClean = CreateWindowExW(
                0, L"BUTTON", L"Depolama T&emizle",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 180, 36, hWnd, (HMENU)IDC_BTN_CLEAN, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hBtnClean,
                L"Depolama ve Kalıntı Temizliği",
                L"Kişisel dosyalara dokunmadan uygulama önbelleklerini, küçük resimleri ve kaldırılmış uygulama kalıntılarını güvenli şekilde temizler. Kısayol Alt+E."
            );

            g_hProgress = CreateWindowExW(
                0, PROGRESS_CLASSW, nullptr,
                WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                0, 0, 400, 16, hWnd, (HMENU)IDC_PROGRESS, g_hInst, nullptr
            );
            SetControlAccessibility(g_hProgress, L"İşlem İlerleme Çubuğu");

            // 5. Accessible Read-Only Log (WS_TABSTOP enabled so screen reader users can read log lines)
            g_hLblLog = CreateWindowExW(
                0, L"STATIC", L"İşlem Gü&nlüğü:",
                WS_CHILD | WS_VISIBLE,
                0, 0, 200, 18, hWnd, (HMENU)IDC_LBL_LOG, g_hInst, nullptr
            );
            g_hEdtLog = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                0, 0, 400, 96, hWnd, (HMENU)IDC_EDT_LOG, g_hInst, nullptr
            );
            SetControlAccessibility(
                g_hEdtLog,
                L"İşlem Günlüğü",
                L"Yapılan işlemlerin saatli kaydı. Yukarı ve aşağı yön tuşlarıyla satır satır okuyabilirsiniz. Kısayol Alt+N."
            );

            HWND normalCtrls[] = {
                g_hLblDevices, g_hCmbDevices, g_hBtnRefreshDev, g_hBtnHelp,
                g_hLblSearch, g_hEdtSearch, g_hLblFilter, g_hCmbFilter,
                g_hBtnSelectAll, g_hBtnClearSel, g_hLblList, g_hListApps,
                g_hLblCount, g_hBtnDisable, g_hBtnRestore, g_hBtnClean, g_hLblLog
            };
            for (HWND h : normalCtrls) {
                SendMessageW(h, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
            }
            SendMessageW(g_hLblStatus, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);
            SendMessageW(g_hBtnUninstall, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);
            SendMessageW(g_hEdtLog, WM_SETFONT, (WPARAM)g_hFontMono, TRUE);

            SendMessageW(g_hCmbDevices, CB_ADDSTRING, 0, (LPARAM)L"Telefon aranıyor...");
            SendMessageW(g_hCmbDevices, CB_SETCURSEL, 0, 0);

            LayoutControls(hWnd);
            AppendLogLineUI(L"AslanAndırovit başlatıldı. Gömülü ADB bileşenleri hazırlanıyor...");

            std::thread([]() {
                std::wstring err;
                bool ok = PrepareEmbeddedAdb(err);
                if (ok) {
                    std::wstring out;
                    DWORD code = 0;
                    RunAdbCommand(L"start-server", out, code, 15000);
                }
                auto* errCopy = new std::wstring(err);
                if (!PostMessageW(g_hMainWnd, WM_APP_ADB_READY, (WPARAM)(ok ? 1 : 0), (LPARAM)errCopy)) {
                    delete errCopy;
                }
            }).detach();

            SetTimer(hWnd, IDT_AUTO_POLL, 3500, nullptr);
            return 0;
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = Scale(860);
            mmi->ptMinTrackSize.y = Scale(600);
            return 0;
        }

        case WM_SIZE: {
            if (wParam != SIZE_MINIMIZED) {
                LayoutControls(hWnd);
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc{};
            GetClientRect(hWnd, &rc);

            int bannerH = Scale(66);
            RECT bannerRc = {0, 0, rc.right, bannerH};
            FillRect(hdc, &bannerRc, g_hBrushBanner);

            // Aslan Technologies crimson accent bar
            HBRUSH hAccent = CreateSolidBrush(RGB(196, 36, 48));
            RECT accentRc = {0, bannerH - Scale(3), rc.right, bannerH};
            FillRect(hdc, &accentRc, hAccent);
            DeleteObject(hAccent);

            int textLeft = Scale(16);
            if (g_pHeaderImage) {
                Gdiplus::Graphics g(hdc);
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                int iconSz = Scale(48);
                g.DrawImage(g_pHeaderImage, Scale(14), Scale(8), iconSz, iconSz);
                textLeft = Scale(14) + iconSz + Scale(12);
            }

            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ oldFont = SelectObject(hdc, g_hFontTitle);
            SetTextColor(hdc, RGB(255, 255, 255));
            RECT titleRc = {textLeft, Scale(9), rc.right - Scale(16), Scale(36)};
            DrawTextW(hdc, L"AslanAndırovit v2.0.4  —  Aslan Technologies", -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, g_hFontNormal);
            SetTextColor(hdc, RGB(210, 216, 226));
            RECT subRc = {textLeft, Scale(36), rc.right - Scale(16), Scale(59)};
            DrawTextW(
                hdc,
                L"Ekran okuyucu uyumlu Android USB uygulama yöneticisi ve temizleyici (Rehber: F1 | Yenile: F5 | Ara: Ctrl+F)",
                -1,
                &subRc,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS
            );

            SelectObject(hdc, oldFont);
            EndPaint(hWnd, &ps);
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdcStatic = (HDC)wParam;
            SetBkMode(hdcStatic, TRANSPARENT);
            if ((HWND)lParam == g_hLblStatus) {
                SetTextColor(hdcStatic, RGB(155, 22, 34));
            } else {
                SetTextColor(hdcStatic, RGB(35, 42, 52));
            }
            return (LRESULT)g_hBrushBg;
        }

        case WM_TIMER: {
            if (wParam == IDT_AUTO_POLL && g_adbReady.load() && !g_busy.load()) {
                StartRefreshDevicesAsync(false);
            } else if (wParam == IDT_SEARCH_ANNOUNCE) {
                KillTimer(hWnd, IDT_SEARCH_ANNOUNCE);
                wchar_t msgBuf[128];
                if (g_visibleIndices.empty()) {
                    wsprintfW(msgBuf, L"Aramayla eşleşen uygulama bulunamadı.");
                } else {
                    wsprintfW(msgBuf, L"%d uygulama listelendi.", (int)g_visibleIndices.size());
                }
                AnnounceToScreenReader(msgBuf);
            }
            return 0;
        }

        case WM_NOTIFY: {
            auto* nmhdr = reinterpret_cast<LPNMHDR>(lParam);
            if (nmhdr->hwndFrom == g_hListApps) {
                if (nmhdr->code == LVN_ITEMCHANGED && !g_updatingList) {
                    auto* nmlv = reinterpret_cast<LPNMLISTVIEW>(lParam);
                    if ((nmlv->uChanged & LVIF_STATE) &&
                        ((nmlv->uNewState & LVIS_STATEIMAGEMASK) != (nmlv->uOldState & LVIS_STATEIMAGEMASK))) {
                        int appIdx = (int)nmlv->lParam;
                        if (appIdx >= 0 && appIdx < (int)g_allApps.size()) {
                            bool checked = ListView_GetCheckState(g_hListApps, nmlv->iItem) != 0;
                            if (checked) {
                                g_checkedPackages.insert(g_allApps[appIdx].packageId);
                            } else {
                                g_checkedPackages.erase(g_allApps[appIdx].packageId);
                            }
                            UpdateCountLabel();
                            NotifyWinEvent(EVENT_OBJECT_STATECHANGE, g_hListApps, OBJID_CLIENT, nmlv->iItem + 1);
                        }
                    }
                } else if (nmhdr->code == LVN_COLUMNCLICK) {
                    auto* nmlv = reinterpret_cast<LPNMLISTVIEW>(lParam);
                    if (g_sortColumn == nmlv->iSubItem) {
                        g_sortAscending = !g_sortAscending;
                    } else {
                        g_sortColumn = nmlv->iSubItem;
                        g_sortAscending = true;
                    }
                    RefreshListView();
                    AnnounceToScreenReader(g_sortAscending ? L"Artan sırayla sıralandı." : L"Azalan sırayla sıralandı.");
                } else if (nmhdr->code == NM_DBLCLK) {
                    auto* nmia = reinterpret_cast<LPNMITEMACTIVATE>(lParam);
                    if (nmia->iItem >= 0) {
                        BOOL cur = ListView_GetCheckState(g_hListApps, nmia->iItem);
                        ListView_SetCheckState(g_hListApps, nmia->iItem, !cur);
                    }
                } else if (nmhdr->code == LVN_KEYDOWN) {
                    auto* nmkd = reinterpret_cast<LPNMLVKEYDOWN>(lParam);
                    if (nmkd->wVKey == VK_DELETE) {
                        HandleUninstallOrDisable(PackageOp::Uninstall);
                    }
                }
            }
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == IDC_BTN_HELP || id == ID_ACCEL_HELP) {
                ShowUsbHelpDialog(hWnd);
            } else if (id == IDC_BTN_REFRESH_DEV || id == ID_ACCEL_REFRESH) {
                g_loadedSerial.clear();
                StartRefreshDevicesAsync(true);
            } else if (id == ID_ACCEL_SEARCH) {
                SetFocus(g_hEdtSearch);
                SendMessageW(g_hEdtSearch, EM_SETSEL, 0, -1);
            } else if (id == ID_ACCEL_DELETE) {
                if (GetFocus() == g_hListApps) {
                    HandleUninstallOrDisable(PackageOp::Uninstall);
                }
            } else if (id == IDC_CMB_DEVICES && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(g_hCmbDevices, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)g_devices.size()) {
                    const auto& d = g_devices[sel];
                    if (d.state == L"device") {
                        g_activeSerial = d.serial;
                        g_checkedPackages.clear();
                        StartLoadPackagesAsync(d.serial);
                    } else {
                        g_activeSerial.clear();
                        g_loadedSerial.clear();
                        g_allApps.clear();
                        RefreshListView();
                        SetStatusAndAnnounce(d.modelName, true);
                    }
                }
            } else if (id == IDC_EDT_SEARCH && code == EN_CHANGE) {
                RefreshListView();
                KillTimer(hWnd, IDT_SEARCH_ANNOUNCE);
                SetTimer(hWnd, IDT_SEARCH_ANNOUNCE, 550, nullptr);
            } else if (id == IDC_CMB_FILTER && code == CBN_SELCHANGE) {
                RefreshListView();
                wchar_t msgBuf[128];
                wsprintfW(msgBuf, L"Filtre uygulandı: %d uygulama listeleniyor.", (int)g_visibleIndices.size());
                AnnounceToScreenReader(msgBuf);
            } else if (id == IDC_BTN_SELECT_ALL) {
                for (int idx : g_visibleIndices) {
                    if (!g_allApps[idx].isCritical) {
                        g_checkedPackages.insert(g_allApps[idx].packageId);
                    }
                }
                RefreshListView();
                wchar_t msgBuf[128];
                wsprintfW(msgBuf, L"%d uygulama seçildi.", (int)g_checkedPackages.size());
                AnnounceToScreenReader(msgBuf);
            } else if (id == IDC_BTN_CLEAR_SEL) {
                g_checkedPackages.clear();
                RefreshListView();
                AnnounceToScreenReader(L"Tüm seçimler temizlendi.");
            } else if (id == IDC_BTN_UNINSTALL) {
                HandleUninstallOrDisable(PackageOp::Uninstall);
            } else if (id == IDC_BTN_DISABLE) {
                HandleUninstallOrDisable(PackageOp::Disable);
            } else if (id == IDC_BTN_RESTORE) {
                HandleRestoreApps();
            } else if (id == IDC_BTN_CLEAN) {
                HandleStorageClean();
            }
            return 0;
        }

        case WM_APP_LOG_LINE: {
            auto* msgPtr = reinterpret_cast<std::wstring*>(lParam);
            if (msgPtr) {
                AppendLogLineUI(*msgPtr);
                delete msgPtr;
            }
            return 0;
        }

        case WM_APP_ADB_READY: {
            auto* errPtr = reinterpret_cast<std::wstring*>(lParam);
            std::wstring err = errPtr ? *errPtr : L"";
            delete errPtr;

            if (wParam == 1) {
                g_adbReady = true;
                AppendLogLineUI(L"ADB motoru hazır: " + g_adbPath);
                SetStatusAndAnnounce(
                    L"Hazır — Android telefonunuzu USB hata ayıklaması açık şekilde bilgisayara bağlayın.",
                    false
                );
                StartRefreshDevicesAsync(false);
            } else {
                AppendLogLineUI(L"HATA: " + err);
                SetStatusAndAnnounce(L"Hata: ADB motoru başlatılamadı! Detaylar işlem günlüğünde.", true);
            }
            return 0;
        }

        case WM_APP_DEVICES_READY: {
            auto* payload = reinterpret_cast<std::pair<bool, std::vector<DeviceInfo>>*>(lParam);
            bool manual = payload->first;
            auto newDevs = std::move(payload->second);
            delete payload;
            g_busy = false;

            bool changed = (newDevs.size() != g_devices.size());
            if (!changed) {
                for (size_t i = 0; i < newDevs.size(); ++i) {
                    if (newDevs[i].serial != g_devices[i].serial || newDevs[i].state != g_devices[i].state) {
                        changed = true;
                        break;
                    }
                }
            }

            if (!changed && !manual) {
                return 0;
            }

            g_devices = std::move(newDevs);
            SendMessageW(g_hCmbDevices, CB_RESETCONTENT, 0, 0);

            if (g_devices.empty()) {
                SendMessageW(g_hCmbDevices, CB_ADDSTRING, 0, (LPARAM)L"Bağlı Android telefon bulunamadı (USB ile bağlayın)");
                SendMessageW(g_hCmbDevices, CB_SETCURSEL, 0, 0);
                bool hadDevice = !g_activeSerial.empty();
                g_activeSerial.clear();
                g_loadedSerial.clear();
                g_allApps.clear();
                g_checkedPackages.clear();
                RefreshListView();

                std::wstring msgText = L"Bağlı telefon bulunamadı. USB kablosunu takın ve telefonda USB Hata Ayıklama'yı açın.";
                if (hadDevice || manual) {
                    AppendLogLineUI(msgText);
                    SetStatusAndAnnounce(msgText, true);
                } else {
                    SetStatusAndAnnounce(msgText, false);
                }
                return 0;
            }

            int selectIdx = 0;
            for (int i = 0; i < (int)g_devices.size(); ++i) {
                std::wstring itemText = g_devices[i].modelName + L"  [" + g_devices[i].serial + L"]";
                SendMessageW(g_hCmbDevices, CB_ADDSTRING, 0, (LPARAM)itemText.c_str());
                if (g_devices[i].serial == g_activeSerial) {
                    selectIdx = i;
                }
            }
            SendMessageW(g_hCmbDevices, CB_SETCURSEL, selectIdx, 0);

            const auto& chosen = g_devices[selectIdx];
            if (chosen.state == L"device") {
                g_activeSerial = chosen.serial;
                if (g_loadedSerial != chosen.serial || manual) {
                    AppendLogLineUI(L"Telefon bağlandı: " + chosen.modelName + L" [" + chosen.serial + L"]");
                    StartLoadPackagesAsync(chosen.serial);
                }
            } else {
                g_activeSerial.clear();
                g_loadedSerial.clear();
                g_allApps.clear();
                RefreshListView();
                SetStatusAndAnnounce(chosen.modelName, true);
                AppendLogLineUI(chosen.modelName + L" [" + chosen.serial + L"]");
            }
            return 0;
        }

        case WM_APP_PACKAGES_READY: {
            auto* payload = reinterpret_cast<std::pair<std::wstring, std::vector<AppItem>>*>(lParam);
            std::wstring serial = payload->first;
            g_allApps = std::move(payload->second);
            delete payload;

            g_loadedSerial = serial;
            g_busy = false;
            SetControlsEnabled(true);
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);

            RefreshListView();

            wchar_t statusBuf[280];
            wsprintfW(
                statusBuf,
                L"Telefon bağlandı: %d uygulama listelendi. Alt+U ile listeye geçip Boşluk tuşuyla seçim yapabilirsiniz.",
                (int)g_allApps.size()
            );
            SetStatusAndAnnounce(statusBuf, true);

            wchar_t logBuf[160];
            wsprintfW(logBuf, L"Telefondan %d adet uygulama başarıyla yüklendi.", (int)g_allApps.size());
            AppendLogLineUI(logBuf);

            if (!g_splashActive && !g_allApps.empty()) {
                SetFocus(g_hListApps);
            }
            return 0;
        }

        case WM_APP_ACTION_PROG: {
            int cur = (int)wParam;
            int total = (int)lParam;
            SendMessageW(g_hProgress, PBM_SETPOS, cur, 0);
            wchar_t buf[128];
            wsprintfW(buf, L"İşlem yürütülüyor: %d / %d", cur, total);
            SetStatusAndAnnounce(buf, false);
            return 0;
        }

        case WM_APP_ACTION_DONE: {
            auto* res = reinterpret_cast<ActionResult*>(lParam);
            g_busy = false;
            SetControlsEnabled(true);
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);

            if (res) {
                AnnounceToScreenReader(res->summaryTitle + L". " + res->summaryBody);
                MessageBoxW(
                    hWnd,
                    res->summaryBody.c_str(),
                    res->summaryTitle.c_str(),
                    res->failCount == 0 ? (MB_OK | MB_ICONINFORMATION) : (MB_OK | MB_ICONWARNING)
                );
                delete res;
            }

            g_checkedPackages.clear();
            if (!g_activeSerial.empty()) {
                StartLoadPackagesAsync(g_activeSerial);
            }
            return 0;
        }

        case WM_APP_CLEAN_SCAN_DONE: {
            auto* repPtr = reinterpret_cast<StorageScanReport*>(lParam);
            g_busy = false;
            SetControlsEnabled(true);
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
            if (!repPtr) return 0;
            StorageScanReport rep = std::move(*repPtr);
            delete repPtr;

            long long totalMeasuredKb = rep.extCacheKb + rep.thumbKb + rep.tempKb + rep.orphanKb;
            std::wstring freeStr = (rep.freeBeforeKb >= 0) ? FormatSizeKb(rep.freeBeforeKb) : L"Bilinmiyor";

            AppendLogLineUI(
                L"Tarama bitti — Boş alan: " + freeStr +
                L" | Harici önbellek: " + FormatSizeKb(rep.extCacheKb) +
                L" | Küçük resimler: " + FormatSizeKb(rep.thumbKb) +
                L" | Kalıntı klasör: " + std::to_wstring(rep.orphans.size()) +
                L" adet (" + FormatSizeKb(rep.orphanKb) + L")"
            );

            std::wstring body =
                L"Telefondaki mevcut boş alan: " + freeStr + L"\n\n"
                L"Güvenle temizlenecek alanlar:\n"
                L"  - Android sistem ve tüm uygulama içi önbellekleri (pm trim-caches)\n"
                L"  - Harici uygulama önbellekleri: " + FormatSizeKb(rep.extCacheKb) + L"\n"
                L"  - Galeri küçük resim önbelleği (.thumbnails): " + FormatSizeKb(rep.thumbKb) + L"\n"
                L"  - Geçici ve hata günlüğü klasörleri: " + FormatSizeKb(rep.tempKb) + L"\n"
                L"  - Kaldırılmış uygulama kalıntıları: " + std::to_wstring(rep.orphans.size()) + L" klasör (" + FormatSizeKb(rep.orphanKb) + L")\n"
                L"  - Ölçülebilen harici toplam: " + FormatSizeKb(totalMeasuredKb) + L" (+ dahili uygulama önbellekleri)\n\n"
                L"Güvenlik garantisi: Fotoğraflarınız, videolarınız, belgeleriniz, indirilenler, WhatsApp/Telegram verileri ve TalkBack kesinlikle silinmez.\n\n"
                L"Temizliği başlatmak ister misiniz?";

            SetStatusAndAnnounce(L"Depolama taraması tamamlandı. Onay bekleniyor.", true);
            int ans = MessageBoxW(
                hWnd,
                body.c_str(),
                L"Depolama ve Kalıntı Temizliği Onayı",
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2
            );
            if (ans == IDYES) {
                StartStorageCleanExecutionAsync(rep);
            } else {
                SetStatusAndAnnounce(L"Depolama temizliği iptal edildi.", true);
            }
            return 0;
        }

        case WM_APP_CLEAN_DONE: {
            auto* resPtr = reinterpret_cast<StorageCleanResult*>(lParam);
            g_busy = false;
            SetControlsEnabled(true);
            SendMessageW(g_hProgress, PBM_SETPOS, 0, 0);
            if (!resPtr) return 0;
            StorageCleanResult res = *resPtr;
            delete resPtr;

            std::wstring summary;
            std::wstring logLine;
            if (res.freeBeforeKb >= 0 && res.freeAfterKb >= 0) {
                long long gainedKb = std::max(0LL, res.freeAfterKb - res.freeBeforeKb);
                summary =
                    L"Depolama temizliği tamamlandı!\n\n"
                    L"Açılan tahmini alan: " + FormatSizeKb(gainedKb) + L"\n"
                    L"Yeni boş alan: " + FormatSizeKb(res.freeAfterKb) + L"\n"
                    L"Silinen kaldırılmış uygulama kalıntısı: " + std::to_wstring(res.removedOrphans) + L" klasör";
                logLine =
                    L"Temizlik tamamlandı — Açılan alan: " + FormatSizeKb(gainedKb) +
                    L" | Yeni boş alan: " + FormatSizeKb(res.freeAfterKb) +
                    L" | Silinen kalıntı: " + std::to_wstring(res.removedOrphans);
            } else {
                summary =
                    L"Depolama temizliği tamamlandı!\n\n"
                    L"Önbellekler, küçük resimler ve " + std::to_wstring(res.removedOrphans) + L" adet uygulama kalıntısı temizlendi.";
                logLine = L"Temizlik tamamlandı — Silinen kalıntı klasör: " + std::to_wstring(res.removedOrphans);
            }

            AppendLogLineUI(logLine);
            SetStatusAndAnnounce(L"Depolama ve kalıntı temizliği başarıyla tamamlandı.", false);
            AnnounceToScreenReader(summary);
            MessageBoxW(hWnd, summary.c_str(), L"Depolama Temizliği Tamamlandı", MB_OK | MB_ICONINFORMATION);
            return 0;
        }

        case WM_DESTROY: {
            KillTimer(hWnd, IDT_AUTO_POLL);
            KillTimer(hWnd, IDT_SEARCH_ANNOUNCE);

            HWND accCtrls[] = {
                g_hLblLiveAlert, g_hCmbDevices, g_hBtnRefreshDev, g_hBtnHelp,
                g_hLblStatus, g_hEdtSearch, g_hCmbFilter, g_hBtnSelectAll,
                g_hBtnClearSel, g_hListApps, g_hLblCount, g_hBtnUninstall,
                g_hBtnDisable, g_hBtnRestore, g_hBtnClean, g_hProgress, g_hEdtLog
            };
            for (HWND h : accCtrls) ClearControlAccessibility(h);

            if (g_hFontNormal) DeleteObject(g_hFontNormal);
            if (g_hFontBold) DeleteObject(g_hFontBold);
            if (g_hFontTitle) DeleteObject(g_hFontTitle);
            if (g_hFontMono) DeleteObject(g_hFontMono);
            if (g_hBrushBg) DeleteObject(g_hBrushBg);
            if (g_hBrushBanner) DeleteObject(g_hBrushBanner);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Entry Point
// ---------------------------------------------------------------------------

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    g_hInst = hInstance;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    InitAccessibility();

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr);

    g_pSplashImage = LoadPngFromResource(IDR_SPLASH_PNG);
    g_pHeaderImage = LoadPngFromResource(IDR_HEADER_PNG);

    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    HDC hdc = GetDC(nullptr);
    g_dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    if (g_dpi <= 0) g_dpi = 96;
    ReleaseDC(nullptr, hdc);

    g_hFontNormal = CreateFontW(
        -Scale(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
    );
    g_hFontBold = CreateFontW(
        -Scale(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
    );
    g_hFontTitle = CreateFontW(
        -Scale(19), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
    );
    g_hFontMono = CreateFontW(
        -Scale(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas"
    );

    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);

    // Register Splash Window Class
    WNDCLASSEXW wcSplash{};
    wcSplash.cbSize = sizeof(wcSplash);
    wcSplash.style = CS_HREDRAW | CS_VREDRAW;
    wcSplash.lpfnWndProc = SplashWndProc;
    wcSplash.hInstance = hInstance;
    wcSplash.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wcSplash.hCursor = LoadCursorW(nullptr, IDC_APPSTARTING);
    wcSplash.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wcSplash.lpszClassName = L"AslanAndirovitSplashWnd";
    RegisterClassExW(&wcSplash);

    // Register Main Window Class
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(245, 246, 249));
    wc.lpszClassName = L"AslanAndirovitMainWnd";

    if (!RegisterClassExW(&wc)) {
        MessageBoxW(nullptr, L"Pencere sınıfı oluşturulamadı!", L"AslanAndırovit Hatası", MB_OK | MB_ICONERROR);
        return 1;
    }

    int winW = Scale(1000);
    int winH = Scale(700);
    int posX = std::max(0, (screenW - winW) / 2);
    int posY = std::max(0, (screenH - winH) / 2);

    // Create Main Window hidden initially while splash screen is displayed (ADB warms up in parallel!)
    g_hMainWnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"AslanAndırovit v2.0.4 — Erişilebilir Android USB Uygulama Yöneticisi",
        WS_OVERLAPPEDWINDOW,
        posX, posY, winW, winH,
        nullptr,
        nullptr,
        hInstance,
        nullptr
    );

    if (!g_hMainWnd) {
        MessageBoxW(nullptr, L"Ana pencere oluşturulamadı!", L"AslanAndırovit Hatası", MB_OK | MB_ICONERROR);
        return 1;
    }

    // Create & show Splash Screen with Aslan Technologies logo
    int splashW = Scale(680);
    int splashH = Scale(417);
    int splashX = std::max(0, (screenW - splashW) / 2);
    int splashY = std::max(0, (screenH - splashH) / 2);

    g_hSplashWnd = CreateWindowExW(
        WS_EX_TOPMOST,
        wcSplash.lpszClassName,
        L"AslanAndırovit Açılıyor — Aslan Technologies",
        WS_POPUP | WS_VISIBLE | WS_BORDER,
        splashX, splashY, splashW, splashH,
        nullptr,
        nullptr,
        hInstance,
        nullptr
    );
    ShowWindow(g_hSplashWnd, SW_SHOW);
    UpdateWindow(g_hSplashWnd);
    SetForegroundWindow(g_hSplashWnd);

    // Keyboard Accelerators (F1, F5, Ctrl+F — Delete is handled in ListView LVN_KEYDOWN so Search Edit keeps Delete!)
    ACCEL accels[] = {
        {FVIRTKEY, VK_F1, ID_ACCEL_HELP},
        {FVIRTKEY, VK_F5, ID_ACCEL_REFRESH},
        {FVIRTKEY | FCONTROL, 'F', ID_ACCEL_SEARCH}
    };
    HACCEL hAccel = CreateAcceleratorTableW(accels, 3);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (g_hSplashWnd && IsWindow(g_hSplashWnd)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            continue;
        }
        if (hAccel && TranslateAcceleratorW(g_hMainWnd, hAccel, &msg)) {
            continue;
        }
        if (!IsDialogMessageW(g_hMainWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (hAccel) DestroyAcceleratorTable(hAccel);
    delete g_pSplashImage;
    delete g_pHeaderImage;
    if (g_gdiplusToken) Gdiplus::GdiplusShutdown(g_gdiplusToken);
    if (g_pAccPropServices) {
        g_pAccPropServices->Release();
        g_pAccPropServices = nullptr;
    }
    CoUninitialize();
    return (int)msg.wParam;
}
