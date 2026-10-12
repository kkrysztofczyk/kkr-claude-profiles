// claude-profiles - uruchamia Claude Desktop na wskazanym profilu.
//
// Claude Desktop jest dystrybuowany jako pakiet MSIX, wiec jego katalog instalacyjny
// zawiera numer wersji i zmienia sie po kazdej aktualizacji. Sciezki nie da sie
// zapisac na sztywno, a katalogu C:\Program Files\WindowsApps nie da sie wylistowac
// (ACL blokuje enumeracje). Ustalamy ja wiec przez model pakietow (appmodel.h),
// ktory dziala niezaleznie od tego, czy proces jest w kontenerze MSIX.
//
//   claude-profiles.exe            -> okno wyboru konta
//   claude-profiles.exe 1          -> konto 1 (profil domyslny, aktywacja pakietu)
//   claude-profiles.exe N          -> konto N (profil Claude-kontoN)
//   claude-profiles.exe --profile X-> dowolny profil o nazwie X
//   claude-profiles.exe --name N "Praca" -> nadaje kontu N nazwe (pusta ja usuwa)
//
// Liczba kont nie jest zapisana na sztywno: launcher wykrywa istniejace profile
// i dokłada karte tworzaca kolejny. Uwaga - katalogi profili powstaja pod sciezka
// zwirtualizowana, nie tam, gdzie wskazuje --user-data-dir (patrz FINDINGS.md).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "chooser.h"

#include <appmodel.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kPackageFamilyName[] = L"Claude_pzs8sxrjxfjjc";
constexpr wchar_t kAppUserModelId[]    = L"Claude_pzs8sxrjxfjjc!Claude";
constexpr wchar_t kExeRelativePath[]   = L"app\\Claude.exe";
constexpr wchar_t kProfilePrefix[]     = L"Claude-konto";
constexpr wchar_t kTitle[]             = L"Profiles for Claude Desktop";
constexpr wchar_t kDownloadUrl[]       = L"https://claude.ai/download";

// Konto 1 to profil domyslny, wiec nie ma wlasnego katalogu - numeracja katalogow
// zaczyna sie od 2 (Claude-konto2).
constexpr int kFirstProfileNumber = 2;

// --- okna bledow -----------------------------------------------------------
// Tu TaskDialog jest na miejscu: to sa faktyczne komunikaty o bledzie, wiec maja
// wygladac jak komunikaty systemowe. Ekran wyboru konta rysujemy sami (chooser.cpp).
// Gdyby comctl32 v6 byl niedostepny, kazde wywolanie spada do MessageBox - lepiej
// pokazac brzydszy komunikat niz zaden.

std::wstring FormatHResult(HRESULT hr) {
    wchar_t buffer[16] = {};
    swprintf_s(buffer, L"0x%08X", static_cast<unsigned int>(hr));
    return buffer;
}

void ShowError(PCWSTR heading, const std::wstring& detail) {
    TASKDIALOGCONFIG config = {};
    config.cbSize             = sizeof(config);
    config.dwFlags            = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.dwCommonButtons    = TDCBF_CLOSE_BUTTON;
    config.pszWindowTitle     = kTitle;
    config.pszMainIcon        = TD_ERROR_ICON;
    config.pszMainInstruction = heading;
    config.pszContent         = detail.c_str();

    if (FAILED(TaskDialogIndirect(&config, nullptr, nullptr, nullptr))) {
        const std::wstring fallback = std::wstring(heading) + L"\n\n" + detail;
        MessageBoxW(nullptr, fallback.c_str(), kTitle, MB_ICONERROR | MB_OK);
    }
}

// Pokazywane raz, zaraz po utworzeniu nowego profilu - czyli dokladnie wtedy, gdy na
// ekranie pojawia sie okno logowania Claude. To najczestsza pulapka calego narzedzia:
// uzytkownik odruchowo klika "Kontynuuj z Google", a to nie moze zadzialac.
void ShowNewAccountHint() {
    TASKDIALOGCONFIG config = {};
    config.cbSize             = sizeof(config);
    config.dwFlags            = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.dwCommonButtons    = TDCBF_OK_BUTTON;
    config.pszWindowTitle     = kTitle;
    config.pszMainIcon        = TD_INFORMATION_ICON;
    config.pszMainInstruction = L"Zaloguj się adresem e-mail i kodem";
    config.pszContent =
        L"W nowym koncie wybierz logowanie adresem e-mail. Kod jednorazowy przyjdzie "
        L"pocztą i wpiszesz go w tym samym oknie.\n\n"
        L"Przycisk „Kontynuuj z Google” zadziała tylko na koncie 1. Windows rejestruje "
        L"odnośniki claude:// raz dla całego systemu, więc powrót z logowania Google "
        L"zawsze trafia do konta 1 — niezależnie od tego, w którym oknie zaczniesz.\n\n"
        L"Konto utworzone przez pomyłkę usuniesz, kasując jego folder: zamknij to okno "
        L"Claude, kliknij „Pokaż pliki profili” w oknie wyboru i usuń katalog o tej "
        L"nazwie. Taki sam katalog bywa też w %APPDATA% — skasuj oba.";

    if (FAILED(TaskDialogIndirect(&config, nullptr, nullptr, nullptr))) {
        MessageBoxW(nullptr,
                    L"Zaloguj się adresem e-mail i kodem.\n\n"
                    L"„Kontynuuj z Google” działa tylko na koncie 1 — powrót z logowania "
                    L"Google zawsze trafia do pierwszego konta.",
                    kTitle, MB_ICONINFORMATION | MB_OK);
    }
}

// Brak Claude Desktop to nie awaria programu, tylko niespelniony warunek wstepny -
// najczestszy powod, dla ktorego nic sie nie dzieje. Dlatego osobne okno: ikona
// informacyjna zamiast bledu, jedno zdanie zamiast diagnostyki i przycisk, ktory
// prowadzi do rozwiazania. Szczegoly techniczne ida do logu, nie na ekran.
void ShowClaudeMissing(const std::wstring& diagnostic) {
    WriteLog(L"Claude Desktop nie znaleziony: " + diagnostic);

    constexpr int kGetClaudeButton = 101;
    const TASKDIALOG_BUTTON buttons[] = {{kGetClaudeButton, L"Pobierz Claude Desktop"}};

    TASKDIALOGCONFIG config = {};
    config.cbSize             = sizeof(config);
    config.dwFlags            = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.dwCommonButtons    = TDCBF_CLOSE_BUTTON;
    config.pszWindowTitle     = kTitle;
    config.pszMainIcon        = TD_INFORMATION_ICON;
    config.pszMainInstruction = L"Nie znaleziono Claude Desktop";
    config.pszContent =
        L"Ten program nie zawiera Claude Desktop — tylko go uruchamia, na osobnych "
        L"profilach, żeby kilka kont mogło być zalogowanych równocześnie.\n\n"
        L"Zainstaluj Claude Desktop, a potem uruchom ten program ponownie.";
    config.pButtons = buttons;
    config.cButtons = ARRAYSIZE(buttons);

    int pressed = 0;
    if (SUCCEEDED(TaskDialogIndirect(&config, &pressed, nullptr, nullptr))) {
        if (pressed == kGetClaudeButton) {
            ShellExecuteW(nullptr, L"open", kDownloadUrl, nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }

    const std::wstring fallback =
        L"Nie znaleziono Claude Desktop.\n\n"
        L"Ten program uruchamia Claude Desktop na osobnych profilach, "
        L"ale nie zawiera samej aplikacji.\n\n"
        L"Pobierz ją z " + std::wstring(kDownloadUrl) + L" i spróbuj ponownie.";
    MessageBoxW(nullptr, fallback.c_str(), kTitle, MB_ICONINFORMATION | MB_OK);
}

// --- ustalanie sciezek -----------------------------------------------------

// Rejestracja protokolu claude:// ma postac:  "C:\...\Claude.exe" "%1"
// Wyluskujemy z niej pierwszy argument, czyli sciezke do pliku wykonywalnego.
// diagnostic dostaje powod niepowodzenia - bez tego komunikat o bledzie nie mowi,
// na ktorym kroku sie wywrocilo.
std::wstring ExePathFromProtocolRegistration(std::wstring* diagnostic) {
    wchar_t value[MAX_PATH * 2] = {};
    DWORD size = sizeof(value);
    const LONG rc = RegGetValueW(HKEY_CURRENT_USER,
                                 L"Software\\Classes\\claude\\shell\\open\\command",
                                 nullptr, RRF_RT_REG_SZ, nullptr, value, &size);
    if (rc != ERROR_SUCCESS) {
        *diagnostic = L"Odczyt rejestru nie powiódł się (kod " + std::to_wstring(rc) + L").";
        return L"";
    }

    const std::wstring command(value);
    if (command.empty() || command.front() != L'"') {
        *diagnostic = L"Nieoczekiwany format wpisu w rejestrze:\n" + command;
        return L"";
    }
    const size_t closing = command.find(L'"', 1);
    if (closing == std::wstring::npos) {
        *diagnostic = L"Niedomknięty cudzysłów we wpisie rejestru:\n" + command;
        return L"";
    }
    return command.substr(1, closing - 1);
}

bool FileExists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// Nazwa profilu jest doklejana do %APPDATA%, wiec nie moze z tej sciezki wyprowadzac
// ani zawierac znakow niedozwolonych w nazwie katalogu.
bool IsValidProfileName(const std::wstring& name) {
    if (name.empty() || name.size() > 64) {
        return false;
    }
    if (name == L"." || name == L"..") {
        return false;
    }
    return name.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos;
}

struct PackageInfo {
    std::wstring fullName;  // pusty, gdy nie udalo sie odczytac z modelu pakietow
    std::wstring exePath;
};

// Podstawowe zrodlo: model pakietow. Dziala w kazdym procesie i nie zalezy od tego,
// czy aplikacja zdazyla juz zarejestrowac protokol.
PackageInfo PackageFromModel(std::wstring* diagnostic) {
    PackageInfo info;

    UINT32 count = 0;
    UINT32 bufferLength = 0;
    LONG rc = GetPackagesByPackageFamily(kPackageFamilyName, &count, nullptr, &bufferLength, nullptr);
    if (rc != ERROR_INSUFFICIENT_BUFFER || count == 0) {
        *diagnostic = L"nie znaleziono zainstalowanego pakietu (kod " + std::to_wstring(rc) + L")";
        return info;
    }

    std::vector<PWSTR> fullNames(count);
    std::vector<wchar_t> names(bufferLength);
    rc = GetPackagesByPackageFamily(kPackageFamilyName, &count, fullNames.data(),
                                    &bufferLength, names.data());
    if (rc != ERROR_SUCCESS || count == 0) {
        *diagnostic = L"odczyt listy pakietów nie powiódł się (kod " + std::to_wstring(rc) + L")";
        return info;
    }

    UINT32 pathLength = 0;
    rc = GetPackagePathByFullName(fullNames[0], &pathLength, nullptr);
    if (rc != ERROR_INSUFFICIENT_BUFFER) {
        *diagnostic = L"nie udało się ustalić katalogu pakietu (kod " + std::to_wstring(rc) + L")";
        return info;
    }

    std::wstring path(pathLength, L'\0');
    rc = GetPackagePathByFullName(fullNames[0], &pathLength, path.data());
    if (rc != ERROR_SUCCESS) {
        *diagnostic = L"odczyt katalogu pakietu nie powiódł się (kod " + std::to_wstring(rc) + L")";
        return info;
    }
    path.resize(pathLength > 0 ? pathLength - 1 : 0);  // bez koncowego NUL

    info.fullName = fullNames[0];
    info.exePath = path + L"\\" + kExeRelativePath;
    return info;
}

// Kolejnosc ma znaczenie. Rejestracja protokolu claude:// jest widoczna tylko wtedy,
// gdy proces dziala w kontenerze MSIX aplikacji - poza nim tego klucza po prostu nie
// ma. Model pakietow dziala zawsze, wiec jest zrodlem pierwszego wyboru, a rejestr
// zostaje jako awaryjny (i nie daje nazwy pakietu, tylko sciezke).
PackageInfo ResolvePackage(std::wstring* diagnostic) {
    std::wstring packageDiagnostic;
    PackageInfo info = PackageFromModel(&packageDiagnostic);
    if (!info.exePath.empty() && FileExists(info.exePath)) {
        return info;
    }

    std::wstring registryDiagnostic;
    const std::wstring fromRegistry = ExePathFromProtocolRegistration(&registryDiagnostic);
    if (!fromRegistry.empty() && FileExists(fromRegistry)) {
        return {L"", fromRegistry};
    }

    *diagnostic = L"Model pakietów: " + packageDiagnostic +
                  L"\nRejestracja protokołu: " + registryDiagnostic;
    return {};
}

std::wstring KnownFolder(REFKNOWNFOLDERID folder) {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(folder, 0, nullptr, &raw))) {
        return L"";
    }
    std::wstring result(raw);
    CoTaskMemFree(raw);
    return result;
}

std::wstring RoamingAppData() {
    return KnownFolder(FOLDERID_RoamingAppData);
}

// Claude dziala w kontenerze MSIX, wiec jego zapisy do %APPDATA% sa przekierowywane
// tutaj. Launcher startuje spoza kontenera i widzi sciezke rzeczywista, ktora
// w takim razie NIGDY nie powstaje - dlatego katalogow profili trzeba szukac
// w obu miejscach. Profil konta 2 lezy faktycznie pod
// ...\Packages\<pakiet>\LocalCache\Roaming\Claude-konto2, mimo ze --user-data-dir
// wskazywalo %APPDATA%\Claude-konto2. Szczegoly w FINDINGS.md.
std::wstring VirtualizedRoaming() {
    const std::wstring localAppData = KnownFolder(FOLDERID_LocalAppData);
    if (localAppData.empty()) {
        return L"";
    }
    return localAppData + L"\\Packages\\" + kPackageFamilyName + L"\\LocalCache\\Roaming";
}

bool ProfileDirExists(const std::wstring& profileDir, const std::wstring& profileName) {
    if (GetFileAttributesW(profileDir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    const std::wstring roaming = VirtualizedRoaming();
    if (roaming.empty()) {
        return false;
    }
    return GetFileAttributesW((roaming + L"\\" + profileName).c_str()) != INVALID_FILE_ATTRIBUTES;
}

// --- nazwy kont ------------------------------------------------------------
//
// Nazwa konta jest WYLACZNIE etykieta. Katalog profilu zostaje Claude-kontoN, bo
// jego przemianowanie wymagaloby przeniesienia danych w dwoch lokalizacjach naraz
// (rzeczywistej i zwirtualizowanej), zepsuloby dzialajaca instancje Claude i grozilo
// utrata zalogowanej sesji. Etykieta jest odwracalna i nie dotyka danych Claude.
//
// Format: jeden wiersz "klucz=nazwa" w UTF-8. Prosty na tyle, zeby dalo sie go
// poprawic w Notatniku, gdyby program kiedys przestal dzialac.

constexpr wchar_t kProfileNamesFile[] = L"profile-names.txt";

// Profil domyslny nie ma wlasnego katalogu, wiec potrzebuje klucza, ktory nigdy nie
// zderzy sie z nazwa katalogu - te zawsze zaczynaja sie od "Claude-konto".
constexpr wchar_t kDefaultProfileKey[] = L"default";

struct ProfileLabel {
    std::wstring key;
    std::wstring label;
};

// Katalog wlasnych danych programu: log i nazwy kont. Tworzy go, jesli nie istnieje.
std::wstring AppDataDir() {
    const std::wstring localAppData = KnownFolder(FOLDERID_LocalAppData);
    if (localAppData.empty()) {
        return L"";
    }
    const std::wstring kkrDir = localAppData + L"\\KKr";
    const std::wstring dir    = kkrDir + L"\\ClaudeProfiles";
    CreateDirectoryW(kkrDir.c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring ReadTextFileUtf8(const std::wstring& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return L"";
    }

    LARGE_INTEGER size = {};
    // Gorny limit chroni przed wczytaniem czegos, co nie jest naszym plikiem -
    // lista nazw kont nigdy nie urosnie nawet do kilku kilobajtow.
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 256 * 1024) {
        CloseHandle(file);
        return L"";
    }

    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok) {
        return L"";
    }
    bytes.resize(read);

    // Notatnik potrafi dopisac BOM; bez tego pierwszy klucz mialby go w nazwie.
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF) {
        bytes.erase(0, 3);
    }
    if (bytes.empty()) {
        return L"";
    }

    const int wide = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()),
                                         nullptr, 0);
    if (wide <= 0) {
        return L"";
    }
    std::wstring text(static_cast<size_t>(wide), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), wide);
    return text;
}

bool WriteTextFileUtf8(const std::wstring& path, const std::wstring& text) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool ok = true;
    if (!text.empty()) {
        const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                                   static_cast<int>(text.size()), nullptr, 0,
                                                   nullptr, nullptr);
        std::string utf8(static_cast<size_t>(utf8Length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(),
                            utf8Length, nullptr, nullptr);
        DWORD written = 0;
        ok = WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr) != FALSE;
    }
    CloseHandle(file);
    return ok;
}

// Nazwa trafia do pliku "klucz=nazwa", wiec znak rownosci i konce wierszy
// rozbilyby format. Usuwamy je zamiast odrzucac cala nazwe - uzytkownik nie ma
// powodu domyslac sie, jak plik jest zbudowany.
std::wstring SanitizeLabel(std::wstring label) {
    label.erase(std::remove_if(label.begin(), label.end(),
                               [](wchar_t c) {
                                   return c == L'=' || c == L'\r' || c == L'\n' || c == L'\t';
                               }),
                label.end());

    const size_t first = label.find_first_not_of(L' ');
    if (first == std::wstring::npos) {
        return L"";
    }
    label = label.substr(first, label.find_last_not_of(L' ') - first + 1);

    if (label.size() > static_cast<size_t>(kMaxLabelLength)) {
        label.resize(static_cast<size_t>(kMaxLabelLength));
    }
    return label;
}

std::vector<ProfileLabel> LoadProfileLabels() {
    std::vector<ProfileLabel> labels;
    const std::wstring dir = AppDataDir();
    if (dir.empty()) {
        return labels;
    }

    const std::wstring text = ReadTextFileUtf8(dir + L"\\" + kProfileNamesFile);
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) {
            end = text.size();
        }
        std::wstring line = text.substr(start, end - start);
        start = end + 1;

        if (!line.empty() && line.back() == L'\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == L'#') {
            continue;
        }
        const size_t separator = line.find(L'=');
        if (separator == std::wstring::npos || separator == 0) {
            continue;
        }
        const std::wstring label = SanitizeLabel(line.substr(separator + 1));
        if (!label.empty()) {
            labels.push_back({line.substr(0, separator), label});
        }
    }
    return labels;
}

std::wstring LabelFor(const std::vector<ProfileLabel>& labels, const std::wstring& key) {
    for (const ProfileLabel& entry : labels) {
        if (entry.key == key) {
            return entry.label;
        }
    }
    return L"";
}

// Pusta nazwa usuwa wpis, czyli przywraca nazwe domyslna.
bool StoreProfileLabel(const std::wstring& key, const std::wstring& rawLabel) {
    const std::wstring dir = AppDataDir();
    if (dir.empty() || key.empty()) {
        return false;
    }

    const std::wstring label = SanitizeLabel(rawLabel);
    std::vector<ProfileLabel> labels = LoadProfileLabels();

    auto existing = std::find_if(labels.begin(), labels.end(),
                                 [&key](const ProfileLabel& entry) { return entry.key == key; });
    if (label.empty()) {
        if (existing != labels.end()) {
            labels.erase(existing);
        }
    } else if (existing != labels.end()) {
        existing->label = label;
    } else {
        labels.push_back({key, label});
    }

    std::wstring text =
        L"# Nazwy kont dla Profiles for Claude Desktop.\r\n"
        L"# Format: klucz=nazwa. Klucz to nazwa katalogu profilu albo \"default\"\r\n"
        L"# dla konta domyslnego. Plik mozna bezpiecznie usunac - wrocą nazwy \"Konto N\".\r\n";
    for (const ProfileLabel& entry : labels) {
        text += entry.key + L"=" + entry.label + L"\r\n";
    }
    return WriteTextFileUtf8(dir + L"\\" + kProfileNamesFile, text);
}

// --- wykrywanie profili ----------------------------------------------------

// Numer z nazwy katalogu profilu; 0, gdy nazwa nie konczy sie sama cyframi.
int ProfileNumber(const std::wstring& name) {
    const size_t prefix = wcslen(kProfilePrefix);
    if (name.size() <= prefix) {
        return 0;
    }
    const std::wstring suffix = name.substr(prefix);
    if (!std::all_of(suffix.begin(), suffix.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) {
        return 0;
    }
    return _wtoi(suffix.c_str());
}

void CollectProfiles(const std::wstring& root, std::vector<std::wstring>* out) {
    if (root.empty()) {
        return;
    }
    WIN32_FIND_DATAW data = {};
    const HANDLE find = FindFirstFileW((root + L"\\" + kProfilePrefix + L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            continue;
        }
        const std::wstring name = data.cFileName;
        if (std::find(out->begin(), out->end(), name) == out->end()) {
            out->push_back(name);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

// Lista profili dodatkowych, posortowana po numerze. Szukamy w obu lokalizacjach,
// bo w zaleznosci od tego, jak Claude byl uruchamiany, katalog moze byc w kazdej
// z nich - a uzytkownik ma prawo zobaczyc wszystkie swoje konta.
std::vector<std::wstring> EnumerateProfiles() {
    std::vector<std::wstring> profiles;
    CollectProfiles(RoamingAppData(), &profiles);
    CollectProfiles(VirtualizedRoaming(), &profiles);

    std::sort(profiles.begin(), profiles.end(), [](const std::wstring& a, const std::wstring& b) {
        const int na = ProfileNumber(a);
        const int nb = ProfileNumber(b);
        return (na != nb) ? (na < nb) : (a < b);
    });
    return profiles;
}

// Pierwszy wolny numer profilu - uzywany przez karte "Nowe konto".
std::wstring NextProfileName(const std::vector<std::wstring>& profiles) {
    int highest = kFirstProfileNumber - 1;
    for (const std::wstring& profile : profiles) {
        highest = (std::max)(highest, ProfileNumber(profile));
    }
    return kProfilePrefix + std::to_wstring(highest + 1);
}

bool IsPositiveNumber(const std::wstring& text) {
    return !text.empty() && text.size() <= 3 &&
           std::all_of(text.begin(), text.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

// Nazwa zastepcza karty, gdy uzytkownik nie nadal wlasnej.
std::wstring DefaultCardTitle(const std::wstring& key) {
    const int number = (key == kDefaultProfileKey) ? 1 : ProfileNumber(key);
    return number > 0 ? L"Konto " + std::to_wstring(number) : key;
}

// Jedyne miejsce, w ktorym powstaja teksty karty. Uzywane i przy budowaniu listy,
// i po zmianie nazwy w oknie - dzieki temu obie drogi daja ten sam wynik, a regula
// nie jest powielona w chooser.cpp.
void FormatCard(const std::wstring& key, const std::wstring& label,
                std::wstring* title, std::wstring* detail) {
    const std::wstring fallback = DefaultCardTitle(key);
    *title = label.empty() ? fallback : label;

    *detail = (key == kDefaultProfileKey)
                  ? L"To samo, które otwiera się z menu Start i z paska zadań"
                  : L"Osobne logowanie, własne okno i ustawienia";

    // Wlasna nazwa wypiera numer z tytulu, a numer jest potrzebny - to nim uruchamia
    // sie konto z wiersza polecen. Dopisujemy go wiec na poczatek opisu.
    if (!label.empty()) {
        *detail = fallback + L" · " + *detail;
    }
}

// Handler przekazywany do okna wyboru: zapisuje nazwe i oddaje nowe teksty karty.
bool ApplyProfileLabel(const std::wstring& key, const std::wstring& label,
                       std::wstring* title, std::wstring* detail) {
    if (!StoreProfileLabel(key, label)) {
        return false;
    }
    FormatCard(key, SanitizeLabel(label), title, detail);
    return true;
}

// Karty ekranu wyboru: profil domyslny, potem po jednej na wykryty profil,
// na koncu "Nowe konto". Kolejnosc odpowiada indeksom obslugiwanym w wWinMain.
std::vector<ChooserItem> BuildChooserItems(const std::vector<std::wstring>& profiles,
                                           const std::vector<ProfileLabel>& labels) {
    std::vector<ChooserItem> items;
    items.reserve(profiles.size() + 2);

    // Konto 1 jest profilem domyslnym: to ono startuje przy uruchomieniu Claude
    // z menu Start, z paska zadan i przy otwarciu linku claude://.
    ChooserItem defaultItem;
    defaultItem.isDefault  = true;
    defaultItem.profileKey = kDefaultProfileKey;
    FormatCard(kDefaultProfileKey, LabelFor(labels, kDefaultProfileKey), &defaultItem.title,
               &defaultItem.detail);
    items.push_back(defaultItem);

    for (const std::wstring& profile : profiles) {
        ChooserItem item;
        item.profileKey = profile;
        FormatCard(profile, LabelFor(labels, profile), &item.title, &item.detail);
        items.push_back(item);
    }

    // Sposob logowania jest tu podany wprost, bo to najczestsza pulapka: link
    // claude:// jest zarejestrowany w systemie raz, wiec przekierowanie z Google
    // zawsze wraca do konta 1 i logowanie przez Google w nowym profilu nie zadziala.
    // Karta nie ma klucza profilu - nie ma jeszcze czego nazywac.
    ChooserItem newItem;
    newItem.title  = L"Nowe konto";
    newItem.detail = L"Logowanie tylko mailem i kodem, nie przez Google";
    items.push_back(newItem);

    return items;
}

// --- uruchamianie ----------------------------------------------------------

// Atrybut nadaje procesowi potomnemu tozsamosc wskazanego pakietu MSIX. Nie ma go
// w publicznej czesci naglowkow SDK (siedzi za _USE_FULL_PROC_THREAD_ATTRIBUTE),
// wiec numer trzeba podac recznie.
//
// Wartosc 8, a nie 23. Publiczny enum PROC_THREAD_ATTRIBUTE_NUM wylicza
// 0,2,3,4,5,6,7,9,11,13 - luka pod 8 to wlasnie ten atrybut. Wczesniejsza wersja
// uzywala 23, co trafialo w zupelnie inny atrybut oczekujacy pola stalej dlugosci:
// UpdateProcThreadAttribute zwracalo wtedy blad 24 (ERROR_BAD_LENGTH), bo dostawalo
// dlugi ciag znakow. Potwierdzone w logu launchera na maszynie uzytkownika.
#ifndef PROC_THREAD_ATTRIBUTE_PACKAGE_FULL_NAME
#define ProcThreadAttributePackageFullName 8
#define PROC_THREAD_ATTRIBUTE_PACKAGE_FULL_NAME \
    ProcThreadAttributeValue(ProcThreadAttributePackageFullName, FALSE, TRUE, FALSE)
#endif

// Uruchamia proces z tozsamoscia wskazanego pakietu MSIX.
bool CreateProcessWithPackageIdentity(const std::wstring& exePath, std::wstring& commandLine,
                                      const std::wstring& packageFullName,
                                      PROCESS_INFORMATION* processInfo) {
    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    if (attributeSize == 0) {
        return false;
    }

    std::vector<BYTE> storage(attributeSize);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize)) {
        return false;
    }

    // Bufor z nazwa pakietu musi zyc az do CreateProcess - atrybut trzyma wskaznik.
    std::wstring fullName = packageFullName;
    bool created = false;

    if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_PACKAGE_FULL_NAME,
                                  fullName.data(), (fullName.size() + 1) * sizeof(wchar_t),
                                  nullptr, nullptr)) {
        STARTUPINFOEXW startupInfo = {};
        startupInfo.StartupInfo.cb = sizeof(startupInfo);
        startupInfo.lpAttributeList = attributes;

        created = CreateProcessW(exePath.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                                 EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                 &startupInfo.StartupInfo, processInfo) != FALSE;
    }

    DeleteProcThreadAttributeList(attributes);
    return created;
}

// Aktywacja pakietu zachowuje tozsamosc MSIX: powiadomienia systemowe i obsluga
// linkow claude:// dzialaja normalnie. Parametr "arguments" API ActivateApplication
// nalezy do kontraktu aktywacji WinRT (Windows.Launch, patrz dokumentacja
// IApplicationActivationManager::ActivateApplication) - Electron, jako zwykla
// aplikacja Win32, go nie odczytuje. Sprawdzone i odrzucone: wczesniejsza wersja
// probowala przekazac tak --user-data-dir dla konta 2, co konczylo sie cichym
// powrotem do profilu domyslnego (Electron odsylal zadanie do istniejacej
// instancji i konczyl proces - dokladnie objaw zgloszony przez uzytkownika).
// Dlatego ta funkcja sluzy wylacznie do profilu domyslnego, bez argumentow.
HRESULT ActivatePackage(DWORD* processId) {
    IApplicationActivationManager* manager = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ApplicationActivationManager, nullptr,
                                  CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&manager));
    if (FAILED(hr)) {
        return hr;
    }
    hr = manager->ActivateApplication(kAppUserModelId, nullptr, AO_NONE, processId);
    manager->Release();
    return hr;
}

bool LaunchDefaultProfile() {
    DWORD processId = 0;
    const HRESULT hr = ActivatePackage(&processId);
    if (FAILED(hr)) {
        WriteLog(L"LaunchDefaultProfile: ActivatePackage nie powiodlo sie, HRESULT=" + FormatHResult(hr));
        ShowError(L"Nie udało się otworzyć Claude Desktop",
                  L"Windows odmówił uruchomienia aplikacji.\n\n"
                  L"Spróbuj otworzyć Claude Desktop normalnie — z menu Start. Jeśli tam "
                  L"też nie działa, problem jest po stronie samej aplikacji, nie tego "
                  L"programu; pomaga zwykle jej ponowna instalacja.\n\n"
                  L"Szczegóły techniczne: HRESULT " + FormatHResult(hr) +
                  L", AppUserModelId " + kAppUserModelId + L".");
        return false;
    }
    WriteLog(L"LaunchDefaultProfile: OK, processId=" + std::to_wstring(processId));
    return true;
}

// Kazdy dodatkowy profil to osobny --user-data-dir. Electron trzyma blokade
// pojedynczej instancji per katalog danych, wiec powtorne uruchomienie tego samego
// profilu tylko przywola istniejace okno - wlasnej synchronizacji nie potrzebujemy.
bool LaunchWithProfile(const std::wstring& profileName) {
    WriteLog(L"LaunchWithProfile: profil=" + profileName);

    if (!IsValidProfileName(profileName)) {
        WriteLog(L"LaunchWithProfile: nieprawidlowa nazwa profilu");
        ShowError(L"Nieprawidłowa nazwa profilu",
                  L"Podano: " + profileName + L"\n\n"
                  L"Nazwa profilu to nazwa jednego katalogu — bez ukośników, dwukropków "
                  L"i znaków < > : \" | ? *");
        return false;
    }

    std::wstring diagnostic;
    const PackageInfo package = ResolvePackage(&diagnostic);
    if (package.exePath.empty()) {
        // W praktyce nieosiagalne - wWinMain sprawdza to wczesniej. Zostaje na wypadek
        // odinstalowania Claude w trakcie dzialania programu.
        ShowClaudeMissing(diagnostic);
        return false;
    }
    WriteLog(L"LaunchWithProfile: exePath=" + package.exePath + L"  fullName=" +
             (package.fullName.empty() ? std::wstring(L"<brak>") : package.fullName));

    const std::wstring appData = RoamingAppData();
    if (appData.empty()) {
        ShowError(L"Nie udało się znaleźć folderu danych aplikacji",
                  L"Windows nie podał ścieżki do folderu AppData, w którym trzymane są "
                  L"profile kont.\n\n"
                  L"To nietypowa awaria systemu — zwykle pomaga ponowne zalogowanie się "
                  L"do Windows.");
        return false;
    }

    const std::wstring profileDir = appData + L"\\" + profileName;
    std::wstring commandLine = L"\"" + package.exePath + L"\" --user-data-dir=\"" + profileDir + L"\"";

    // Dwie strategie w kolejnosci od najpewniejszej. Kazda nieudana zostawia slad,
    // zeby komunikat o bledzie mowil, ktora odpadla i z jakim kodem. Trzecia
    // strategia uzywana wczesniej (aktywacja pakietu z argumentem --user-data-dir)
    // zostala usunieta: "arguments" w ActivateApplication to kontrakt WinRT
    // Windows.Launch, ktorego Electron nie odczytuje - patrz komentarz przy
    // ActivatePackage().
    HANDLE process = nullptr;
    std::wstring strategy;
    std::wstring attempts;

    if (!package.fullName.empty()) {
        PROCESS_INFORMATION processInfo = {};
        if (CreateProcessWithPackageIdentity(package.exePath, commandLine,
                                             package.fullName, &processInfo)) {
            CloseHandle(processInfo.hThread);
            process = processInfo.hProcess;
            strategy = L"CreateProcess z tożsamością pakietu";
            WriteLog(L"LaunchWithProfile: tozsamosc pakietu OK, pid=" + std::to_wstring(processInfo.dwProcessId));
        } else {
            const DWORD error = GetLastError();
            attempts += L"• tożsamość pakietu: błąd " + std::to_wstring(error) + L"\n";
            WriteLog(L"LaunchWithProfile: tozsamosc pakietu nie powiodla sie, blad=" + std::to_wstring(error));
        }
    } else {
        attempts += L"• tożsamość pakietu: pominięta, nieznana pełna nazwa pakietu\n";
        WriteLog(L"LaunchWithProfile: tozsamosc pakietu pominieta - brak fullName");
    }

    if (process == nullptr) {
        // Zwykly CreateProcess wystarcza tylko wtedy, gdy sam launcher dziala juz
        // z tozsamoscia pakietu - proces potomny ja wtedy dziedziczy.
        STARTUPINFOW startupInfo = {};
        startupInfo.cb = sizeof(startupInfo);
        PROCESS_INFORMATION processInfo = {};
        if (CreateProcessW(package.exePath.c_str(), commandLine.data(), nullptr, nullptr,
                           FALSE, 0, nullptr, nullptr, &startupInfo, &processInfo)) {
            CloseHandle(processInfo.hThread);
            process = processInfo.hProcess;
            strategy = L"zwykły CreateProcess";
            WriteLog(L"LaunchWithProfile: zwykly CreateProcess OK, pid=" + std::to_wstring(processInfo.dwProcessId));
        } else {
            const DWORD error = GetLastError();
            attempts += L"• zwykły CreateProcess: błąd " + std::to_wstring(error) + L"\n";
            WriteLog(L"LaunchWithProfile: zwykly CreateProcess nie powiodl sie, blad=" + std::to_wstring(error));
        }
    }

    if (process == nullptr) {
        WriteLog(L"LaunchWithProfile: zadna metoda nie zadzialala");
        ShowError(L"Nie udało się otworzyć dodatkowego konta",
                  L"Windows nie pozwolił uruchomić Claude Desktop z osobnym profilem.\n\n"
                  L"Konto domyślne powinno nadal działać — wybierz je w oknie startowym "
                  L"albo otwórz Claude Desktop z menu Start.\n\n"
                  L"Pełny przebieg zapisano w logu:\n"
                  L"%LOCALAPPDATA%\\KKr\\ClaudeProfiles\\claude-profiles.log\n\n"
                  L"Szczegóły techniczne:\n" + attempts);
        return false;
    }

    // Samo powodzenie CreateProcess niczego nie dowodzi: Claude uruchomiony bez
    // tozsamosci pakietu moglby wystartowac i zniknac, ignorujac --user-data-dir.
    // Czekamy wiec chwile i sprawdzamy, czy proces przezyl.
    const DWORD waitResult = WaitForSingleObject(process, 5000);
    DWORD exitCode = STILL_ACTIVE;
    if (waitResult == WAIT_OBJECT_0) {
        GetExitCodeProcess(process, &exitCode);
    }
    CloseHandle(process);

    if (waitResult != WAIT_OBJECT_0) {
        WriteLog(L"LaunchWithProfile: OK (" + strategy + L"), proces nadal zyje po 5s");
        return true;  // proces zyje - to normalny, udany start
    }

    // Proces zakonczyl sie od razu. To jest normalne: Claude.exe z pakietu MSIX
    // przekazuje uruchomienie procesowi w kontenerze i sam konczy sie z kodem 0.
    // Dowodem faktycznego startu jest katalog profilu - ale moze powstac z niewielkim
    // opoznieniem, wiec odpytujemy go przez chwile zamiast sprawdzac raz.
    bool profileDirExists = false;
    for (int attempt = 0; attempt < 10 && !profileDirExists; ++attempt) {
        profileDirExists = ProfileDirExists(profileDir, profileName);
        if (!profileDirExists) {
            Sleep(500);
        }
    }

    WriteLog(L"LaunchWithProfile: proces (" + strategy + L") zakonczyl sie natychmiast, kod=" +
             std::to_wstring(exitCode) + L", katalog profilu istnieje=" + (profileDirExists ? L"tak" : L"nie"));

    if (profileDirExists) {
        return true;
    }

    ShowError(L"Konto nie otworzyło się",
              L"Claude Desktop wystartował, ale zamknął się od razu i nie utworzył "
              L"profilu dla tego konta.\n\n"
              L"Najczęstsza przyczyna to trwająca aktualizacja Claude Desktop — otwórz go "
              L"raz normalnie z menu Start, poczekaj aż się uruchomi, i spróbuj ponownie.\n\n"
              L"Pełny przebieg zapisano w logu:\n"
              L"%LOCALAPPDATA%\\KKr\\ClaudeProfiles\\claude-profiles.log\n\n"
              L"Szczegóły techniczne: metoda „" + strategy + L"”, kod wyjścia " +
              std::to_wstring(exitCode) + L", oczekiwany profil " + profileDir +
              (attempts.empty() ? L"" : L"\nWcześniejsze próby:\n" + attempts));
    return false;
}

}  // namespace

// Dopisuje wiersz ze znacznikiem czasu do
// %LOCALAPPDATA%\KKr\ClaudeProfiles\claude-profiles.log.
// Zapisujemy UTF-8 (nie surowe UTF-16), zeby plik dalo sie otworzyc w dowolnym
// edytorze bez zgadywania kodowania. Kazde niepowodzenie po drodze (brak
// %LOCALAPPDATA%, brak dostepu do pliku) jest cicho ignorowane - logowanie nie
// moze samo w sobie wywalic uruchamiania Claude.
//
// Po to, zeby diagnozowanie nie wymagalo pytania uzytkownika, co dokladnie
// pokazalo okno bledu: kazda decyzja i kazdy kod bledu z LaunchWithProfile /
// LaunchDefaultProfile trafia tutaj, wiec wystarczy przeczytac ten plik.
void WriteLog(const std::wstring& message) {
    const std::wstring dir = AppDataDir();
    if (dir.empty()) {
        return;
    }

    const HANDLE file = CreateFileW((dir + L"\\claude-profiles.log").c_str(), FILE_APPEND_DATA,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    SYSTEMTIME time = {};
    GetLocalTime(&time);
    wchar_t timestamp[24] = {};
    swprintf_s(timestamp, L"%04u-%02u-%02u %02u:%02u:%02u  ", time.wYear, time.wMonth, time.wDay,
              time.wHour, time.wMinute, time.wSecond);
    const std::wstring line = std::wstring(timestamp) + message + L"\r\n";

    const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, line.c_str(),
                                               static_cast<int>(line.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(utf8Length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), utf8.data(),
                       utf8Length, nullptr, nullptr);

    DWORD written = 0;
    WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(file);
}

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    WriteLog(L"=== start ===  " + std::wstring(GetCommandLineW()));

    INITCOMMONCONTROLSEX controls = {};
    controls.dwSize = sizeof(controls);
    controls.dwICC  = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) {
        WriteLog(L"CommandLineToArgvW nie powiodlo sie, blad=" + std::to_wstring(GetLastError()));
        ShowError(L"Nie udało się odczytać argumentów",
                  L"Windows zwrócił błąd " + std::to_wstring(GetLastError()) +
                  L" przy odczycie sposobu uruchomienia programu.\n\n"
                  L"Spróbuj uruchomić go ponownie, bez dodatkowych argumentów.");
        return 1;
    }

    std::wstring profile;  // pusty = profil domyslny
    bool hasTarget = false;
    bool help = false;
    bool invalid = false;

    // --name nadaje nazwe i konczy prace, nie uruchamiajac Claude. Dzieki temu
    // nazwy da sie ustawiac skryptem, a sama funkcja jest sprawdzalna bez okna.
    std::wstring nameKey;
    std::wstring nameValue;
    bool renaming = false;

    for (int i = 1; i < argc && !help && !invalid; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--profile" && i + 1 < argc) {
            profile = argv[++i];
            hasTarget = true;
        } else if (arg == L"--name" && i + 2 < argc) {
            const std::wstring target = argv[++i];
            nameValue = argv[++i];
            // Numer jest tu wygodniejszy niz nazwa katalogu, bo tak samo wskazuje
            // sie konto przy uruchamianiu: "--name 2 Praca".
            if (IsPositiveNumber(target)) {
                const int number = _wtoi(target.c_str());
                nameKey = (number <= 1) ? kDefaultProfileKey
                                        : kProfilePrefix + std::to_wstring(number);
            } else {
                nameKey = target;
            }
            renaming = true;
        } else if (arg == L"--help" || arg == L"-h" || arg == L"/?") {
            help = true;
        } else if (IsPositiveNumber(arg)) {
            // "1" to profil domyslny, kazdy kolejny numer to katalog Claude-kontoN.
            const int number = _wtoi(arg.c_str());
            profile = (number <= 1) ? L"" : kProfilePrefix + std::to_wstring(number);
            hasTarget = true;
        } else {
            invalid = true;
        }
    }

    LocalFree(argv);

    WriteLog(renaming ? L"tryb: --name " + nameKey
             : help ? L"tryb: --help" : invalid ? L"tryb: nieprawidlowe argumenty"
             : hasTarget ? L"tryb: bezposredni, profil=" + (profile.empty() ? std::wstring(L"<domyslny>") : profile)
             : L"tryb: okno wyboru konta");

    // Nadanie nazwy konczy prace od razu. Nie wymaga ani COM, ani obecnosci Claude -
    // to tylko wpis w pliku tekstowym, wiec dziala takze przed instalacja aplikacji.
    if (renaming) {
        const bool stored = StoreProfileLabel(nameKey, nameValue);
        WriteLog(stored ? L"nazwa zapisana: " + nameKey + L"=" + nameValue
                        : L"nie udalo sie zapisac nazwy " + nameKey);
        if (!stored) {
            ShowError(L"Nie udało się zapisać nazwy",
                      L"Nazwy kont są trzymane w pliku\n"
                      L"%LOCALAPPDATA%\\KKr\\ClaudeProfiles\\profile-names.txt\n\n"
                      L"Sprawdź, czy nie jest otwarty w innym programie.");
        }
        WriteLog(L"=== koniec ===  kod wyjscia=" + std::to_wstring(stored ? 0 : 1));
        return stored ? 0 : 1;
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
        WriteLog(L"CoInitializeEx nie powiodlo sie");
        ShowError(L"Nie udało się uruchomić programu",
                  L"Windows nie pozwolił zainicjować mechanizmu COM, którego ten program "
                  L"potrzebuje do uruchomienia Claude Desktop.\n\n"
                  L"Zwykle pomaga ponowne uruchomienie komputera.");
        return 1;
    }

    // Brak Claude Desktop sprawdzamy TU, przed pokazaniem czegokolwiek. Wczesniej
    // uzytkownik najpierw wybieral konto, a dopiero potem dowiadywal sie, ze nie ma
    // czego uruchomic - i to komunikatem z nazwa pakietu zamiast wyjasnienia.
    std::wstring resolveDiagnostic;
    if (ResolvePackage(&resolveDiagnostic).exePath.empty()) {
        ShowClaudeMissing(resolveDiagnostic);
        CoUninitialize();
        WriteLog(L"=== koniec ===  kod wyjscia=3");
        return 3;
    }

    // Bez argumentow pokazujemy okno wyboru - dzieki temu jeden skrot na pulpicie
    // obsluguje wszystkie konta. Numer konta pomija okno i uruchamia od razu.
    int exitCode = 0;
    if (help || invalid || !hasTarget) {
        const std::vector<std::wstring> profiles = EnumerateProfiles();
        WriteLog(L"wykryte profile: " + std::to_wstring(profiles.size()));

        // Katalog, w ktorym dane profili leza NAPRAWDE. Przez wirtualizacje kontenera
        // nie jest to sciezka z --user-data-dir, wiec bez tego przycisku uzytkownik
        // nie ma jak znalezc swoich danych.
        std::wstring profilesFolder = VirtualizedRoaming();
        if (profilesFolder.empty()) {
            profilesFolder = RoamingAppData();
        }

        const std::vector<ProfileLabel> labels = LoadProfileLabels();
        const int choice = ShowChooser(instance, BuildChooserItems(profiles, labels), profilesFolder,
                                       &ApplyProfileLabel);
        if (choice == kNoChoice) {
            exitCode = invalid ? 2 : 0;
        } else if (choice == 0) {
            exitCode = LaunchDefaultProfile() ? 0 : 1;
        } else if (static_cast<size_t>(choice) <= profiles.size()) {
            exitCode = LaunchWithProfile(profiles[static_cast<size_t>(choice) - 1]) ? 0 : 1;
        } else {
            // Ostatnia karta: nowe konto. Katalog utworzy sam Claude przy starcie.
            const bool started = LaunchWithProfile(NextProfileName(profiles));
            if (started) {
                ShowNewAccountHint();
            }
            exitCode = started ? 0 : 1;
        }
    } else {
        const bool ok = profile.empty() ? LaunchDefaultProfile() : LaunchWithProfile(profile);
        exitCode = ok ? 0 : 1;
    }

    CoUninitialize();
    WriteLog(L"=== koniec ===  kod wyjscia=" + std::to_wstring(exitCode));
    return exitCode;
}
