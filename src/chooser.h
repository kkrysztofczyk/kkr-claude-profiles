#pragma once

#include <windows.h>

#include <string>
#include <vector>

// Jedna pozycja na ekranie wyboru. Launcher buduje te liste w czasie uruchomienia,
// wiec liczba kart nie jest znana w czasie kompilacji.
struct ChooserItem {
    std::wstring title;
    std::wstring detail;
    bool         isDefault = false;  // karta z odznaka "DOMYSLNY"

    // Klucz profilu uzywany przy nadawaniu nazwy. Pusty oznacza karte, ktorej nie
    // da sie nazwac - czyli "Nowe konto", bo jego profil jeszcze nie istnieje.
    std::wstring profileKey;
};

// Zapisuje nazwe nadana profilowi i oddaje teksty, ktore maja sie pojawic na karcie.
// Zwraca false, gdy zapis sie nie powiodl - wtedy karta zostaje bez zmian.
//
// Formatowanie tytulu i opisu nalezy do wywolujacego (main.cpp), bo to on wie, jak
// wyglada nazwa zastepcza, gdy uzytkownik wyczysci pole. Dzieki temu regula nie jest
// powielona w dwoch plikach.
using RenameHandler = bool (*)(const std::wstring& profileKey, const std::wstring& label,
                               std::wstring* title, std::wstring* detail);

// Pokazuje okno wyboru konta i czeka na decyzje uzytkownika.
// Zwraca indeks wybranej pozycji albo kNoChoice, gdy okno zamknieto bez wyboru.
//
// profilesFolder to katalog, w ktorym FAKTYCZNIE leza dane profili - przez
// wirtualizacje kontenera MSIX nie jest to ta sciezka, ktora dostaje
// --user-data-dir, wiec uzytkownik nie ma szans jej odgadnac. Okno pokazuje
// przycisk otwierajacy ten folder; pusty ciag ukrywa przycisk.
//
// onRename moze byc nullptr - wtedy nadawanie nazw jest wylaczone.
constexpr int kNoChoice = -1;
int ShowChooser(HINSTANCE instance, const std::vector<ChooserItem>& items,
                const std::wstring& profilesFolder, RenameHandler onRename);

// Maksymalna dlugosc nazwy konta. Ograniczona tak, zeby zmiescila sie na karcie
// obok odznaki i nie wymagala skracania wielokropkiem.
constexpr int kMaxLabelLength = 32;

// Dopisuje znaczony czasem wiersz do
// %LOCALAPPDATA%\KKr\ClaudeProfiles\claude-profiles.log.
// Zdefiniowana w main.cpp, uzywana tez z chooser.cpp - dzieki temu diagnoza awarii
// (ktora strategia zawiodla, z jakim kodem) nie wymaga pytania uzytkownika, co
// dokladnie pokazalo okno bledu.
void WriteLog(const std::wstring& message);
