// Okno wyboru konta.
//
// Swiadomie nie uzywamy TaskDialog: z ikona systemowa i ukladem komunikatu
// wyglada jak blad Windows. To jest ekran startowy, wiec rysujemy go sami -
// karty do klikniecia, kolory z motywu systemowego, zaokraglone rogi na Win11.
//
// Liczba kart jest znana dopiero w czasie uruchomienia (launcher wykrywa istniejace
// profile), wiec wysokosc okna liczymy z liczby pozycji.

#define WIN32_LEAN_AND_MEAN
#include "chooser.h"

#include "resource.h"

#include <objidl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <dwmapi.h>
#include <gdiplus.h>

#include <cwchar>
#include <string>
#include <vector>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

// __DATE__/__TIME__ sa literalami waskimi; L##x wymaga posredniego makra, zeby x
// (czyli juz rozwiniete __DATE__) zdazylo sie rozwinac przed sklejeniem z L.
#define WIDEN2(x) L##x
#define WIDEN(x) WIDEN2(x)

namespace {

constexpr wchar_t kWindowClass[] = L"KKrClaudeProfilesChooser";
// Nazwa wyswietlana: rzeczownik generyczny jest glowa, znak towarowy Anthropic
// wystepuje jako okreslenie zgodnosci. Odwrotny szyk ("Claude Desktop Profiles")
// czytalby sie jak nazwa funkcji Anthropic, a nie cudzego narzedzia.
constexpr wchar_t kWindowTitle[] = L"Profiles for Claude Desktop";

// Wymiary w jednostkach niezaleznych od DPI; skalowane przez Scale().
constexpr int kWidth        = 470;
constexpr int kMargin       = 24;
constexpr int kIconSize     = 40;
constexpr int kCardHeight   = 68;
constexpr int kCardGap      = 10;
constexpr int kCardsTop     = 92;
constexpr int kFooterSpace  = 62;  // miejsce pod ostatnia karta na stopke
constexpr int kCornerRadius = 8;
constexpr int kBadgeRadius  = 7;

// Wysokosc okna zalezy od liczby kart - stalej kHeight juz nie ma.
int ContentHeight(size_t cardCount) {
    const int cards = static_cast<int>(cardCount);
    return kCardsTop + cards * kCardHeight + (cards - 1) * kCardGap + kFooterSpace;
}

struct Palette {
    Gdiplus::Color background;
    Gdiplus::Color card;
    Gdiplus::Color cardHover;
    Gdiplus::Color border;
    Gdiplus::Color borderFocus;
    Gdiplus::Color badge;
    COLORREF       text;
    COLORREF       textSecondary;
    COLORREF       badgeText;
};

// Kolor wiodacy zgodny z identyfikacja Claude; reszta dobrana pod motyw systemu.
Palette MakePalette(bool dark) {
    if (dark) {
        return {Gdiplus::Color(255, 31, 30, 29),
                Gdiplus::Color(255, 43, 42, 40),
                Gdiplus::Color(255, 55, 53, 47),
                Gdiplus::Color(255, 61, 58, 53),
                Gdiplus::Color(255, 217, 119, 87),
                Gdiplus::Color(64, 217, 119, 87),
                RGB(245, 244, 242), RGB(166, 160, 153), RGB(226, 145, 114)};
    }
    return {Gdiplus::Color(255, 250, 249, 247),
            Gdiplus::Color(255, 255, 255, 255),
            Gdiplus::Color(255, 244, 241, 236),
            Gdiplus::Color(255, 227, 222, 214),
            Gdiplus::Color(255, 217, 119, 87),
            Gdiplus::Color(38, 217, 119, 87),
            RGB(31, 30, 29), RGB(107, 101, 96), RGB(180, 84, 54)};
}

bool SystemUsesDarkMode() {
    DWORD value = 1;  // brak wpisu traktujemy jak motyw jasny
    DWORD size = sizeof(value);
    const LONG rc = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    if (rc != ERROR_SUCCESS) {
        return false;
    }
    return value == 0;
}

struct Card {
    RECT         bounds = {};
    RECT         badge  = {};  // pusty, gdy karta nie ma odznaki
    RECT         renameButton = {};
    std::wstring title;
    std::wstring detail;
    bool         isDefault = false;
    std::wstring profileKey;  // pusty = karty nie da sie nazwac
};

struct State {
    int               result = kNoChoice;
    Palette           palette;
    UINT              dpi = 96;
    int               height = 0;  // wysokosc obszaru klienta w jednostkach logicznych
    int               hovered = -1;
    int               focused = 0;
    bool              tracking = false;
    HICON             icon = nullptr;
    HFONT             fontTitle = nullptr;
    HFONT             fontCardTitle = nullptr;
    HFONT             fontBody = nullptr;
    HFONT             fontBadge = nullptr;
    HFONT             fontGlyph = nullptr;
    std::vector<Card> cards;

    // Przycisk otwierajacy katalog z danymi profili. Prostokat liczymy przy
    // rysowaniu, bo zalezy od szerokosci tekstu; pusty = przycisku nie ma.
    std::wstring folderPath;
    RECT         folderButton = {};
    bool         folderHovered = false;

    HINSTANCE     instance = nullptr;  // potrzebny do zaladowania szablonu okienka nazwy
    RenameHandler onRename = nullptr;  // nullptr = nadawanie nazw wylaczone
    int           renameHovered = -1;  // indeks karty, nad ktorej olowkiem jest mysz

    // Karta z fokusem istnieje od pierwszej klatki, wiec pokazywanie przy niej olowka
    // od razu sprawialo, ze na pierwszej karcie wisial on na stale, a na pozostalych
    // nie - mylace. Pokazujemy go przy fokusie dopiero, gdy ktos naprawde siegnal
    // po klawiature.
    bool keyboardUsed = false;
};

constexpr wchar_t kBadgeText[]        = L"DOMYŚLNY";
constexpr wchar_t kFolderButtonText[] = L"Pokaż pliki profili";
// Olowek zamiast napisu: mniejszy cel to mniejsza szansa trafienia w niego przy
// celowaniu w karte, a sam symbol jest powszechnie rozumiany jako "zmien nazwe".
// Rysujemy go krojem Segoe UI Symbol, bo w samym Segoe UI tego znaku moze zabraknac.
constexpr wchar_t kRenameGlyph[] = L"✎";

int Scale(int value, UINT dpi) {
    return MulDiv(value, static_cast<int>(dpi), 96);
}

HFONT MakeFont(int pointSize, int weight, UINT dpi, PCWSTR face = L"Segoe UI") {
    LOGFONTW font = {};
    font.lfHeight  = -MulDiv(pointSize, static_cast<int>(dpi), 72);
    font.lfWeight  = weight;
    font.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(font.lfFaceName, face);
    return CreateFontIndirectW(&font);
}

void ReleaseFonts(State* state) {
    if (state->fontTitle) DeleteObject(state->fontTitle);
    if (state->fontCardTitle) DeleteObject(state->fontCardTitle);
    if (state->fontBody) DeleteObject(state->fontBody);
    if (state->fontBadge) DeleteObject(state->fontBadge);
    if (state->fontGlyph) DeleteObject(state->fontGlyph);
    state->fontTitle = state->fontCardTitle = state->fontBody = state->fontBadge = nullptr;
    state->fontGlyph = nullptr;
}

void RebuildForDpi(State* state) {
    ReleaseFonts(state);
    state->fontTitle     = MakeFont(15, FW_SEMIBOLD, state->dpi);
    state->fontCardTitle = MakeFont(11, FW_SEMIBOLD, state->dpi);
    state->fontBody      = MakeFont(9, FW_NORMAL, state->dpi);
    state->fontBadge     = MakeFont(7, FW_SEMIBOLD, state->dpi);
    state->fontGlyph     = MakeFont(11, FW_NORMAL, state->dpi, L"Segoe UI Symbol");

    const int left   = Scale(kMargin, state->dpi);
    const int right  = Scale(kWidth - kMargin, state->dpi);
    const int height = Scale(kCardHeight, state->dpi);
    int top = Scale(kCardsTop, state->dpi);

    for (Card& card : state->cards) {
        card.bounds = {left, top, right, top + height};
        top += height + Scale(kCardGap, state->dpi);
    }
}

int CardAtPoint(const State* state, POINT point) {
    for (size_t i = 0; i < state->cards.size(); ++i) {
        if (PtInRect(&state->cards[i].bounds, point)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Przycisk zmiany nazwy pokazuje sie tylko na karcie wskazanej mysza albo fokusem,
// wiec i trafic w niego mozna tylko wtedy - inaczej klikniecie w niewidoczny
// element otwieraloby okienko zamiast uruchomic konto.
bool RenameButtonVisible(const State* state, size_t index) {
    const Card& card = state->cards[index];
    if (card.profileKey.empty() || state->onRename == nullptr || IsRectEmpty(&card.renameButton)) {
        return false;
    }
    const int i = static_cast<int>(index);
    return state->hovered == i || (state->keyboardUsed && state->focused == i);
}

int RenameButtonAtPoint(const State* state, POINT point) {
    for (size_t i = 0; i < state->cards.size(); ++i) {
        if (RenameButtonVisible(state, i) && PtInRect(&state->cards[i].renameButton, point)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

SIZE MeasureText(HDC dc, PCWSTR text, HFONT font) {
    HGDIOBJ previous = SelectObject(dc, font);
    SIZE size = {};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &size);
    SelectObject(dc, previous);
    return size;
}

void FillRoundedRect(Gdiplus::Graphics* graphics, const RECT& rect, int radius,
                     const Gdiplus::Color& fill, const Gdiplus::Color* stroke) {
    const int diameter = radius * 2;

    Gdiplus::GraphicsPath path;
    path.AddArc(rect.left, rect.top, diameter, diameter, 180.0f, 90.0f);
    path.AddArc(rect.right - diameter, rect.top, diameter, diameter, 270.0f, 90.0f);
    path.AddArc(rect.right - diameter, rect.bottom - diameter, diameter, diameter, 0.0f, 90.0f);
    path.AddArc(rect.left, rect.bottom - diameter, diameter, diameter, 90.0f, 90.0f);
    path.CloseFigure();

    Gdiplus::SolidBrush brush(fill);
    graphics->FillPath(&brush, &path);

    if (stroke != nullptr) {
        Gdiplus::Pen pen(*stroke, 1.0f);
        graphics->DrawPath(&pen, &path);
    }
}

// Nazwa DrawText jest zajeta przez makro z windows.h, stad DrawLabel.
void DrawLabel(HDC dc, PCWSTR text, RECT rect, HFONT font, COLORREF color, UINT format) {
    HGDIOBJ previous = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text, -1, &rect, format);
    SelectObject(dc, previous);
}

// Odznaka trafia obok tytulu karty, wiec jej polozenie zalezy od szerokosci tekstu.
void LayoutBadges(HDC dc, State* state) {
    for (Card& card : state->cards) {
        card.badge = {};
        if (!card.isDefault) {
            continue;
        }
        const SIZE title = MeasureText(dc, card.title.c_str(), state->fontCardTitle);
        const SIZE badge = MeasureText(dc, kBadgeText, state->fontBadge);

        const int padding = Scale(7, state->dpi);
        const int left    = card.bounds.left + Scale(16, state->dpi) + title.cx + Scale(10, state->dpi);
        const int top     = card.bounds.top + Scale(13, state->dpi);

        card.badge = {left, top, left + badge.cx + padding * 2, top + badge.cy + Scale(3, state->dpi)};
    }

    // Przycisk "Zmień nazwę" przy prawej krawedzi karty. Liczymy go dla kazdej karty,
    // ktora da sie nazwac; o tym, czy jest widoczny, decyduje RenameButtonVisible().
    for (Card& card : state->cards) {
        card.renameButton = {};
        if (card.profileKey.empty() || state->onRename == nullptr) {
            continue;
        }
        // Rog, a nie srodek karty: uzytkownik celuje w tytul i opis po lewej, wiec
        // przypadkowe trafienie w olowek jest tam najmniej prawdopodobne.
        const int size  = Scale(26, state->dpi);
        const int right = card.bounds.right - Scale(10, state->dpi);
        const int top   = card.bounds.top + Scale(8, state->dpi);

        card.renameButton = {right - size, top, right, top + size};
    }

    // Przycisk "Pokaz pliki profili" - dosuniety do prawej krawedzi stopki.
    state->folderButton = {};
    if (!state->folderPath.empty()) {
        const SIZE text    = MeasureText(dc, kFolderButtonText, state->fontBody);
        const int  padX    = Scale(12, state->dpi);
        const int  padY    = Scale(6, state->dpi);
        const int  right   = Scale(kWidth - kMargin, state->dpi);
        const int  bottom  = Scale(state->height - 14, state->dpi);

        state->folderButton = {right - text.cx - padX * 2, bottom - text.cy - padY * 2,
                               right, bottom};
    }
}

void Paint(HWND window, State* state) {
    PAINTSTRUCT paint = {};
    HDC screenDc = BeginPaint(window, &paint);

    RECT client = {};
    GetClientRect(window, &client);

    // Rysujemy do bufora w pamieci - inaczej karty migocza przy najechaniu mysza.
    HDC dc = CreateCompatibleDC(screenDc);
    HBITMAP buffer = CreateCompatibleBitmap(screenDc, client.right, client.bottom);
    HGDIOBJ previousBitmap = SelectObject(dc, buffer);

    LayoutBadges(dc, state);

    {
        Gdiplus::Graphics graphics(dc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

        Gdiplus::SolidBrush background(state->palette.background);
        graphics.FillRectangle(&background, 0, 0, client.right, client.bottom);

        for (size_t i = 0; i < state->cards.size(); ++i) {
            const Card& card = state->cards[i];
            const bool hovered = (state->hovered == static_cast<int>(i));
            const bool focused = (state->focused == static_cast<int>(i));

            FillRoundedRect(&graphics, card.bounds, Scale(kCornerRadius, state->dpi),
                            hovered ? state->palette.cardHover : state->palette.card,
                            focused ? &state->palette.borderFocus : &state->palette.border);

            if (card.isDefault) {
                FillRoundedRect(&graphics, card.badge, Scale(kBadgeRadius, state->dpi),
                                state->palette.badge, nullptr);
            }

            if (RenameButtonVisible(state, i)) {
                const bool over = (state->renameHovered == static_cast<int>(i));
                FillRoundedRect(&graphics, card.renameButton, Scale(kBadgeRadius, state->dpi),
                                over ? state->palette.card : state->palette.cardHover,
                                &state->palette.border);
            }
        }

        // Przycisk stopki. Bez wypelnienia dopoki nie ma na nim myszy - to akcja
        // poboczna i nie ma konkurowac uwaga z kartami kont.
        if (!IsRectEmpty(&state->folderButton)) {
            FillRoundedRect(&graphics, state->folderButton, Scale(kBadgeRadius, state->dpi),
                            state->folderHovered ? state->palette.cardHover : state->palette.background,
                            &state->palette.border);
        }
    }

    const int margin   = Scale(kMargin, state->dpi);
    const int iconSize = Scale(kIconSize, state->dpi);

    if (state->icon) {
        DrawIconEx(dc, margin, margin, state->icon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    }

    const int textLeft  = margin + iconSize + Scale(14, state->dpi);
    const int textRight = Scale(kWidth - kMargin, state->dpi);

    RECT titleRect = {textLeft, margin - Scale(2, state->dpi), textRight, margin + Scale(24, state->dpi)};
    DrawLabel(dc, kWindowTitle, titleRect, state->fontTitle, state->palette.text,
              DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

    RECT subtitleRect = {textLeft, margin + Scale(22, state->dpi), textRight, margin + Scale(44, state->dpi)};
    DrawLabel(dc, L"Wybierz konto do uruchomienia", subtitleRect, state->fontBody,
              state->palette.textSecondary, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

    for (size_t i = 0; i < state->cards.size(); ++i) {
        const Card& card = state->cards[i];

        RECT cardTitle = card.bounds;
        cardTitle.left += Scale(16, state->dpi);
        cardTitle.top  += Scale(11, state->dpi);
        // Olowek siedzi w gornym rogu, wiec to tytul - a nie opis - trzeba przed nim
        // zatrzymac. Miejsce rezerwujemy zawsze, zeby tekst nie skakal przy najechaniu.
        if (!IsRectEmpty(&card.renameButton)) {
            cardTitle.right = card.renameButton.left - Scale(8, state->dpi);
        }
        DrawLabel(dc, card.title.c_str(), cardTitle, state->fontCardTitle, state->palette.text,
                  DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        if (card.isDefault) {
            DrawLabel(dc, kBadgeText, card.badge, state->fontBadge, state->palette.badgeText,
                      DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        }

        RECT cardDetail = card.bounds;
        cardDetail.left  += Scale(16, state->dpi);
        cardDetail.right -= Scale(14, state->dpi);
        cardDetail.top   += Scale(33, state->dpi);
        DrawLabel(dc, card.detail.c_str(), cardDetail, state->fontBody, state->palette.textSecondary,
                  DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

        if (RenameButtonVisible(state, i)) {
            DrawLabel(dc, kRenameGlyph, card.renameButton, state->fontGlyph,
                      state->renameHovered == static_cast<int>(i) ? state->palette.text
                                                                  : state->palette.textSecondary,
                      DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        }
    }

    // Tekst stopki konczy sie przed przyciskiem, zeby sie z nim nie zachodzily.
    RECT footer = {margin, Scale(state->height - 44, state->dpi), textRight,
                   Scale(state->height - 8, state->dpi)};
    if (!IsRectEmpty(&state->folderButton)) {
        footer.right = state->folderButton.left - Scale(12, state->dpi);
    }
    DrawLabel(dc,
              L"Każde konto ma własny profil, więc okna mogą działać równocześnie.",
              footer, state->fontBody, state->palette.textSecondary,
              DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

    if (!IsRectEmpty(&state->folderButton)) {
        DrawLabel(dc, kFolderButtonText, state->folderButton, state->fontBody,
                  state->folderHovered ? state->palette.text : state->palette.textSecondary,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }

    BitBlt(screenDc, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);

    SelectObject(dc, previousBitmap);
    DeleteObject(buffer);
    DeleteDC(dc);
    EndPaint(window, &paint);
}

bool PointOverFolderButton(const State* state, POINT point) {
    return !IsRectEmpty(&state->folderButton) && PtInRect(&state->folderButton, point);
}

// Katalog moze jeszcze nie istniec, gdy zaden dodatkowy profil nie byl uzywany -
// wtedy otwieramy najblizszy istniejacy katalog nadrzedny zamiast pokazywac blad.
void OpenProfilesFolder(State* state) {
    std::wstring path = state->folderPath;
    while (!path.empty() && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const size_t slash = path.find_last_of(L'\\');
        if (slash == std::wstring::npos) {
            break;
        }
        path.erase(slash);
    }
    if (path.empty()) {
        return;
    }
    WriteLog(L"chooser: otwarto katalog profili " + path);
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void Commit(HWND window, State* state, int index) {
    state->result = index;
    WriteLog(L"chooser: wybrano kafelek " + std::to_wstring(index) + L" (" +
             state->cards[static_cast<size_t>(index)].title + L")");
    DestroyWindow(window);
}

// Strzalki i Tab chodza po kartach w kolo. Przy dwoch kartach kazdy kierunek
// sprowadza sie do przelaczenia, przy wiekszej liczbie ma znaczenie zwrot.
void MoveFocus(HWND window, State* state, int delta) {
    const int count = static_cast<int>(state->cards.size());
    if (count <= 1) {
        return;
    }
    state->focused = ((state->focused + delta) % count + count) % count;
    InvalidateRect(window, nullptr, FALSE);
}

// --- nadawanie nazw kontom -------------------------------------------------

struct RenamePrompt {
    std::wstring cardName;  // nazwa pokazywana w pytaniu, np. "Konto 2"
    std::wstring value;     // wejscie: biezaca nazwa, wyjscie: wpisana przez uzytkownika
};

INT_PTR CALLBACK RenameDialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_INITDIALOG: {
            auto* prompt = reinterpret_cast<RenamePrompt*>(lParam);
            SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(prompt));

            SetDlgItemTextW(dialog, IDC_PROMPT, (L"Jak nazwać „" + prompt->cardName + L"”?").c_str());
            SetDlgItemTextW(dialog, IDC_NAME, prompt->value.c_str());

            HWND edit = GetDlgItem(dialog, IDC_NAME);
            SendMessageW(edit, EM_LIMITTEXT, static_cast<WPARAM>(kMaxLabelLength), 0);
            SendMessageW(edit, EM_SETSEL, 0, -1);
            SetFocus(edit);
            return FALSE;  // fokus ustawilismy sami, wiec Windows nie ma go przestawiac
        }

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDOK: {
                    auto* prompt = reinterpret_cast<RenamePrompt*>(GetWindowLongPtrW(dialog, DWLP_USER));
                    if (prompt != nullptr) {
                        wchar_t buffer[kMaxLabelLength + 1] = {};
                        GetDlgItemTextW(dialog, IDC_NAME, buffer, ARRAYSIZE(buffer));
                        prompt->value = buffer;
                    }
                    EndDialog(dialog, IDOK);
                    return TRUE;
                }
                case IDCANCEL:
                    EndDialog(dialog, IDCANCEL);
                    return TRUE;
                default:
                    break;
            }
            break;

        default:
            break;
    }
    return FALSE;
}

// Pyta o nazwe dla karty i zapisuje ja przez handler z main.cpp.
void RenameCard(HWND window, State* state, int index) {
    if (state->onRename == nullptr || index < 0 ||
        static_cast<size_t>(index) >= state->cards.size()) {
        return;
    }
    Card& card = state->cards[static_cast<size_t>(index)];
    if (card.profileKey.empty()) {
        return;  // "Nowe konto" - profil jeszcze nie istnieje, nie ma czego nazywac
    }

    RenamePrompt prompt;
    prompt.cardName = card.title;
    prompt.value    = card.title;

    const INT_PTR answer = DialogBoxParamW(state->instance, MAKEINTRESOURCEW(IDD_RENAME), window,
                                           RenameDialogProc, reinterpret_cast<LPARAM>(&prompt));
    if (answer != IDOK) {
        return;
    }

    std::wstring title;
    std::wstring detail;
    if (!state->onRename(card.profileKey, prompt.value, &title, &detail)) {
        WriteLog(L"chooser: nie udalo sie zapisac nazwy profilu " + card.profileKey);
        MessageBoxW(window,
                    L"Nie udało się zapisać nazwy.\n\n"
                    L"Nazwy kont są trzymane w pliku\n"
                    L"%LOCALAPPDATA%\\KKr\\ClaudeProfiles\\profile-names.txt\n"
                    L"— sprawdź, czy nie jest otwarty w innym programie.",
                    kWindowTitle, MB_ICONWARNING | MB_OK);
        return;
    }

    WriteLog(L"chooser: profil " + card.profileKey + L" nazwany „" + prompt.value + L"”");
    card.title  = title;
    card.detail = detail;
    InvalidateRect(window, nullptr, FALSE);
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    State* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    switch (message) {
        case WM_NCCREATE: {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA,
                              reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            return DefWindowProcW(window, message, wParam, lParam);
        }

        case WM_ERASEBKGND:
            return 1;  // tlo rysuje WM_PAINT do bufora

        case WM_PAINT:
            Paint(window, state);
            return 0;

        case WM_SETCURSOR:
            // Bez tego kursor wracalby do strzalki przy kazdym ruchu myszy.
            if (LOWORD(lParam) == HTCLIENT) {
                const bool clickable = state->hovered >= 0 || state->folderHovered;
                SetCursor(LoadCursorW(nullptr, clickable ? IDC_HAND : IDC_ARROW));
                return TRUE;
            }
            break;

        case WM_MOUSEMOVE: {
            if (!state->tracking) {
                TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window, 0};
                TrackMouseEvent(&track);
                state->tracking = true;
            }
            const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int hovered = CardAtPoint(state, point);
            const bool overFolder = PointOverFolderButton(state, point);
            const int overRename = RenameButtonAtPoint(state, point);
            if (hovered != state->hovered || overFolder != state->folderHovered ||
                overRename != state->renameHovered) {
                state->hovered = hovered;
                state->folderHovered = overFolder;
                state->renameHovered = overRename;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            state->tracking = false;
            if (state->hovered != -1 || state->folderHovered || state->renameHovered != -1) {
                state->hovered = -1;
                state->folderHovered = false;
                state->renameHovered = -1;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONUP: {
            const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (PointOverFolderButton(state, point)) {
                OpenProfilesFolder(state);
                return 0;  // okno zostaje otwarte - to akcja poboczna, nie wybor konta
            }
            // Przycisk zmiany nazwy lezy wewnatrz karty, wiec musi byc sprawdzony
            // pierwszy - inaczej klikniecie w niego uruchomiloby konto.
            const int renaming = RenameButtonAtPoint(state, point);
            if (renaming >= 0) {
                RenameCard(window, state, renaming);
                return 0;
            }
            const int index = CardAtPoint(state, point);
            if (index >= 0) {
                Commit(window, state, index);
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            // Prawy przycisk nadaje nazwe. Lewy zostaje przy uruchamianiu konta -
            // najczestsza czynnosc nie moze wymagac trafienia w maly element.
            const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RenameCard(window, state, CardAtPoint(state, point));
            return 0;
        }

        case WM_KEYDOWN:
            // Od tej chwili obramowanie fokusu i olowek przy karcie z fokusem maja
            // sens - ktos steruje klawiatura.
            state->keyboardUsed = true;
            switch (wParam) {
                case VK_ESCAPE:
                    DestroyWindow(window);
                    return 0;
                case VK_F2:
                    // F2 to systemowy skrot zmiany nazwy - dziala na karcie z fokusem,
                    // wiec nadawanie nazw jest osiagalne bez myszy.
                    RenameCard(window, state, state->focused);
                    return 0;
                case VK_RETURN:
                case VK_SPACE:
                    Commit(window, state, state->focused);
                    return 0;
                case VK_TAB:
                    MoveFocus(window, state, (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
                    return 0;
                case VK_DOWN:
                case VK_RIGHT:
                    MoveFocus(window, state, 1);
                    return 0;
                case VK_UP:
                case VK_LEFT:
                    MoveFocus(window, state, -1);
                    return 0;
                default:
                    break;
            }
            return 0;

        case WM_DPICHANGED: {
            state->dpi = HIWORD(wParam);
            RebuildForDpi(state);
            const RECT* suggested = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(window, nullptr, TRUE);
            return 0;
        }

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void CenterOnCursorMonitor(HWND window, int width, int height) {
    POINT cursor = {};
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);

    MONITORINFO info = {sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) {
        return;
    }
    const int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
    const int y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - height) / 2;
    SetWindowPos(window, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Kazda z tych awarii konczyla sie wczesniej cichym wyjsciem z kodem 0 - z punktu
// widzenia uzytkownika program po prostu nie reagowal na klikniecie skrotu.
// "code" jest podawany przez wywolujacego, a nie czytany tu przez GetLastError():
// GdiplusStartup zwraca Gdiplus::Status, ktory nie ma nic wspolnego z Win32
// last-error, wiec czytanie go w tej funkcji pokazywaloby przypadkowy kod.
void ReportStartupFailure(PCWSTR step, DWORD code) {
    WriteLog(L"chooser: awaria startu w kroku " + std::wstring(step) + L", kod=" + std::to_wstring(code));
    const std::wstring text = L"Nie udało się otworzyć okna wyboru konta.\n\n"
                              L"Windows odmówił utworzenia okna — zwykle pomaga ponowne "
                              L"uruchomienie komputera.\n\n"
                              L"Możesz też pominąć to okno i uruchomić konto od razu, "
                              L"podając jego numer, na przykład:\n"
                              L"claude-profiles.exe 2\n\n"
                              L"Szczegóły techniczne: " + std::wstring(step) + L", kod " +
                              std::to_wstring(code) + L".";
    MessageBoxW(nullptr, text.c_str(), kWindowTitle, MB_ICONERROR | MB_OK);
}

}  // namespace

int ShowChooser(HINSTANCE instance, const std::vector<ChooserItem>& items,
                const std::wstring& profilesFolder, RenameHandler onRename) {
    if (items.empty()) {
        return kNoChoice;
    }

    Gdiplus::GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken = 0;
    const Gdiplus::Status gdiplusStatus = Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr);
    if (gdiplusStatus != Gdiplus::Ok) {
        ReportStartupFailure(L"GdiplusStartup", static_cast<DWORD>(gdiplusStatus));
        return kNoChoice;
    }

    const bool dark = SystemUsesDarkMode();

    State state;
    state.palette = MakePalette(dark);
    state.icon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    state.height = ContentHeight(items.size());
    state.folderPath = profilesFolder;
    state.instance = instance;
    state.onRename = onRename;

    state.cards.reserve(items.size());
    for (const ChooserItem& item : items) {
        Card card;
        card.title      = item.title;
        card.detail     = item.detail;
        card.isDefault  = item.isDefault;
        card.profileKey = item.profileKey;
        state.cards.push_back(card);
    }

    WNDCLASSEXW windowClass = {};
    windowClass.cbSize        = sizeof(windowClass);
    windowClass.lpfnWndProc   = WindowProc;
    windowClass.hInstance     = instance;
    windowClass.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    windowClass.hIcon         = state.icon;
    if (RegisterClassExW(&windowClass) == 0) {
        ReportStartupFailure(L"RegisterClassEx", GetLastError());
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return kNoChoice;
    }

    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;

    // Data/godzina builda w tytule okna - jedyny latwy sposob zeby przy debugowaniu
    // rozpoznac golym okiem, czy zainstalowana wersja to faktycznie ostatni build,
    // a nie stara kopia zostawiona przez przerwana instalacje.
    const std::wstring windowTitle = std::wstring(kWindowTitle) + L"  (build "
                                     + WIDEN(__DATE__) L" " WIDEN(__TIME__) L")";

    HWND window = CreateWindowExW(0, kWindowClass, windowTitle.c_str(), kStyle,
                                  CW_USEDEFAULT, CW_USEDEFAULT, kWidth, state.height,
                                  nullptr, nullptr, instance, &state);
    if (window == nullptr) {
        ReportStartupFailure(L"CreateWindowEx", GetLastError());
        UnregisterClassW(kWindowClass, instance);
        Gdiplus::GdiplusShutdown(gdiplusToken);
        return kNoChoice;
    }

    state.dpi = GetDpiForWindow(window);
    RebuildForDpi(&state);

    // Pasek tytulu w kolorze motywu i zaokraglone rogi - oba wywolania sa
    // nieszkodliwe na starszych buildach, DWM po prostu je ignoruje.
    const BOOL darkTitleBar = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkTitleBar, sizeof(darkTitleBar));
    const DWORD corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    // Rozmiary sa podane w jednostkach logicznych, wiec obszar klienta trzeba
    // przeliczyc na biezace DPI i doliczyc ramke okna.
    RECT desired = {0, 0, Scale(kWidth, state.dpi), Scale(state.height, state.dpi)};
    AdjustWindowRectExForDpi(&desired, kStyle, FALSE, 0, state.dpi);
    const int windowWidth  = desired.right - desired.left;
    const int windowHeight = desired.bottom - desired.top;
    SetWindowPos(window, nullptr, 0, 0, windowWidth, windowHeight,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    CenterOnCursorMonitor(window, windowWidth, windowHeight);

    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);

    MSG message = {};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    ReleaseFonts(&state);
    UnregisterClassW(kWindowClass, instance);
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return state.result;
}
