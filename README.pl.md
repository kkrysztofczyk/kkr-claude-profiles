# Profiles for Claude Desktop

[![CI](https://github.com/kkrysztofczyk/kkr-claude-profiles/actions/workflows/ci.yml/badge.svg)](https://github.com/kkrysztofczyk/kkr-claude-profiles/actions/workflows/ci.yml)
[![Licencja: MIT](https://img.shields.io/badge/Licencja-MIT-blue.svg)](LICENSE)
[![Windows](https://img.shields.io/badge/platforma-Windows%2010%20%7C%2011-0078D4)](#wymagania)

Uruchamia Claude Desktop na osobnych profilach, dzięki czemu dwa konta lub więcej mogą
być zalogowane jednocześnie, każde we własnym oknie.

*[English version of this document →](README.md)*

> **Projekt nieoficjalny.** Nie powstał w Anthropic, nie jest przez Anthropic firmowany
> ani sprawdzany. „Claude" i „Anthropic" są znakami towarowymi Anthropic PBC, użytymi tu
> opisowo — żeby powiedzieć, z czym ten program współpracuje. Repozytorium nie zawiera
> kodu ani grafik Anthropic; ikona jest oryginalna. Licencja [MIT](LICENSE).

Claude Desktop jest dystrybuowany jako pakiet MSIX i dopuszcza jedną instancję na jeden
katalog danych użytkownika. Ten launcher uruchamia go z osobnym `--user-data-dir` dla
każdego konta, więc subskrypcja prywatna i firmowa mogą działać obok siebie.

## Szybki start

```
winget install Krysztofczyk.ClaudeProfiles
```

Albo bez wingeta:

1. Pobierz **`claude-profiles.exe`** z [najnowszego wydania](https://github.com/kkrysztofczyk/kkr-claude-profiles/releases/latest)
2. Połóż gdziekolwiek — pulpit w zupełności wystarczy
3. Kliknij dwa razy

To cała instalacja. Jeden samodzielny plik, bez instalatora, bez środowiska
uruchomieniowego, bez zależności, bez wpisów w rejestrze. Otworzy się okno wyboru —
wskaż konto.

Prawy przycisk → **Przypnij do paska zadań**, jeśli ma być pod ręką. Żeby usunąć
program, skasuj plik.

## Windows będzie protestował — i tak ma być

Przy pierwszym uruchomieniu zobaczysz niebieskie okno na cały ekran: **„System Windows
ochronił Twój komputer"**, z informacją, że SmartScreen zablokował nierozpoznaną
aplikację. Żeby mimo to uruchomić:

**Więcej informacji** → **Uruchom mimo to**

Może być też potrzebne zdjęcie blokady pobranego pliku: prawy przycisk na pliku →
**Właściwości** → zaznacz **Odblokuj** na dole karty Ogólne → **OK**.

Dzieje się tak, bo plik **nie jest podpisany cyfrowo**. Certyfikat do podpisywania kodu
kosztuje kilkaset euro rocznie, a nawet podpisana aplikacja potrzebuje trochę pobrań,
zanim SmartScreen przestanie ją oznaczać. W tym ostrzeżeniu nie ma nic szczególnego dla
tego programu — dostaje je każdy niepodpisany plik wykonywalny pobrany z internetu.

Jeśli Ci to nie wystarcza, nie klikaj przez to ostrzeżenie. Albo [zbuduj program
samodzielnie](#budowanie) jednym poleceniem, albo najpierw [sprawdź, czy nie ma w niej
niczego niepożądanego](#sprawdź-czy-nie-ma-w-niej-niczego-niepożądanego). Oba wyjścia są lepsze niż zaufanie cudzej binarce i żadne nie
zajmuje dużo czasu.

## Sprawdź, czy nie ma w niej niczego niepożądanego

Uruchamianie cudzego `.exe` zasługuje na nieufność. Nie powinieneś musieć wierzyć mi na
słowo — i przy otwartym programie tej wielkości nie musisz.

To warto powiedzieć wprost: **stara wymówka, że kodu i tak nie da się przeczytać, właśnie
przestała obowiązywać.** Audyt oprogramowania oznaczał kiedyś bycie programistą C++ z
wolnym popołudniem. Ten program to około 1200 linii w trzech plikach — na tyle mało, że
dowolny asystent AI przeczyta każdą linijkę w niecałą minutę i powie Ci prostym językiem,
co ten program robi. Nie streszczenie README. Rzeczywisty kod.

**Nic tu nie jest ukryte.** Pełne źródła są w tym repozytorium. Binarki wydań kompiluje
GitHub Actions z otagowanego commita, publicznie, z logami builda, które każdy może
przeczytać — żaden plik nie jest wgrywany z mojego komputera. Poniżej trzy sposoby, żeby
to sprawdzić, od najmocniejszego do najprostszego.

### 1. Udowodnij, że pobrany plik pochodzi z tych źródeł

GitHub podpisuje oświadczenie wiążące konkretny plik z konkretnym commitem i procesem
budowania. Z [GitHub CLI](https://cli.github.com) sprawdza to jedno polecenie:

```
gh attestation verify claude-profiles.exe --repo kkrysztofczyk/kkr-claude-profiles
```

Jeśli przejdzie, binarka, którą masz, powstała z kodu, który możesz tu przeczytać. Suma
kontrolna dowodzi mniej — tylko tego, że plik zgadza się sam ze sobą — ale też jest:

```powershell
Get-FileHash claude-profiles.exe -Algorithm SHA256
```

Wynik porównaj z plikiem `SHA256SUMS.txt` dołączonym do tego samego wydania.

### 2. Zleć audyt kodu sztucznej inteligencji

Zadziała w dowolnym asystencie — ChatGPT, Claude, Gemini, Copilot, którykolwiek już masz.
Skopiuj to i wklej:

```
Zrób dla mnie audyt tego programu na Windows, zanim go zainstaluję. Kod jest publiczny:

https://github.com/kkrysztofczyk/kkr-claude-profiles

Przeczytaj rzeczywisty kod w src/ — main.cpp, chooser.cpp, chooser.h — oraz procesy
budowania i wydania w .github/workflows/. Potem odpowiedz prostym językiem:

1. Co ten program robi, gdy kliknę go dwa razy? Przeprowadź mnie przez to krok po kroku.
2. Czy nawiązuje JAKIEKOLWIEK połączenia sieciowe — telemetria, analityka, sprawdzanie
   aktualizacji, cokolwiek?
3. Czy może czytać moje hasła, tokeny, ciasteczka, rozmowy albo pliki poza własnym
   katalogiem?
4. Co dokładnie zapisuje na dysku i gdzie? Czy da się go usunąć w całości?
5. Czy wymaga uprawnień administratora, instaluje usługę, dodaje wpis autostartu albo
   rusza rejestr?
6. Czy kod zgadza się z tym, co obiecuje README, czy coś jest przemilczane lub mylące?
7. Czy proces wydania mógłby przemycić do binarki coś, czego nie ma w źródłach?
8. Jakie są realne ryzyka i czy zainstalowałbyś ten program na własnym komputerze?

Bądź bezpośredni i konkretny — cytuj kod. Jeśli coś wygląda podejrzanie, powiedz to
wprost. Jeśli nie możesz otworzyć linku, napisz o tym, a wkleję Ci pliki.
```

### 3. Porównaj odpowiedź z tym, co deklaruje ten projekt

Żebyś miał jak wyłapać sprzeczność: program ustala, gdzie zainstalowany jest Claude
Desktop, uruchamia go z przełącznikiem `--user-data-dir`, dopisuje jeden wiersz do
własnego logu i — jeśli nadasz kontu nazwę — zapisuje ją w małym pliku tekstowym obok
logu. Nic poza tym.

Nie otwiera **żadnych połączeń sieciowych** — nie linkuje nawet biblioteki sieciowej. Nie
czyta żadnych poświadczeń. Tworzy katalogi profili i nigdy nie zagląda w to, co Claude
w nich zapisuje. Nie wymaga uprawnień administratora, nie instaluje usługi, nie dodaje
wpisu autostartu i nie zapisuje niczego w rejestrze. Usunięcie go to skasowanie `.exe`.

Jeśli asystent powie Ci coś, co temu przeczy, **zaufaj asystentowi** i
[zgłoś to jako issue](https://github.com/kkrysztofczyk/kkr-claude-profiles/issues) — coś
jest wtedy nie tak albo z kodem, albo z tym README, i jedno i drugie warto naprawić.

## Użycie

```
claude-profiles.exe                  okno wyboru konta
claude-profiles.exe 1                konto 1 - profil domyślny
claude-profiles.exe 2                konto 2 - profil Claude-konto2
claude-profiles.exe 3                konto 3 - profil Claude-konto3
claude-profiles.exe --profile X      dowolny profil o nazwie X
claude-profiles.exe --name 2 "Praca" nadaje kontu 2 nazwę (pusta ją usuwa)
```

Uruchomiony bez argumentów otwiera własne okno wyboru, dzięki czemu jeden skrót na
pulpicie obsługuje wszystkie konta. Okno pokazuje profil domyślny, każdy profil znaleziony
na dysku oraz pozycję tworzącą kolejny — nie ma pliku konfiguracyjnego do edycji.

### Nazwy kont

„Konto 2" nic nie mówi o tym, czyje to konto. Najedź myszą na kartę i kliknij ołówek
w jej rogu, żeby nadać nazwę — „Praca", „Prywatne", nazwa klienta. Klawiaturą też się da:
przejdź na kartę i naciśnij **F2**. Prawy przycisk myszy robi to samo.

Nazwa jest **wyłącznie etykietą**. Katalog profilu zostaje `Claude-kontoN`, więc nic nie
przenosi się na dysku i działająca instancja Claude nie jest ruszana. Numer konta też nie
znika — przenosi się do drugiego wiersza karty, bo to nim wskazuje się konto w wierszu
poleceń.

Nazwy leżą w `%LOCALAPPDATA%\KKr\ClaudeProfiles\profile-names.txt`, po jednym
`klucz=nazwa` w wierszu. Skasowanie pliku przywraca wszystkim kartom „Konto N".
Wyczyszczenie pola w okienku robi to samo dla jednej karty.

### Logowanie do drugiego konta

> **Zaloguj się adresem e-mail i kodem jednorazowym. „Kontynuuj z Google" zadziała
> tylko na koncie 1.**

Windows rejestruje obsługę odnośników `claude://` raz, dla całego systemu, więc powrót
z logowania trafia zawsze do pierwszego konta — niezależnie od tego, w którym oknie
zaczniesz. Logowanie przez Google i każde inne prowadzone w przeglądarce nie może się
więc w drugiej instancji dokończyć.

Logowanie mailem tego problemu nie ma: Claude wysyła kod jednorazowy, wpisujesz go
w tym samym oknie i nic nie wychodzi poza aplikację. Po zalogowaniu sesja zostaje
w profilu — robisz to raz na konto.

### Usuwanie konta utworzonego przez pomyłkę

Dwukrotne kliknięcie **Nowe konto** zostawia pusty profil, który dalej pokazuje się
w oknie wyboru. Nie ma przycisku kasowania — profil to zwykły folder, więc usuwa się go,
kasując ten folder.

1. **Najpierw zamknij okno Claude korzystające z tego profilu.** Dopóki działa, pliki są
   zablokowane, a profil skasowany w połowie jest gorszy niż żaden.
2. Kliknij **Pokaż pliki profili** w oknie wyboru albo użyj poleceń poniżej.
3. Usuń katalog o nazwie konta, na przykład `Claude-konto4`.

Haczyk: ten sam profil istnieje w **dwóch** miejscach, a skasowanie jednego zostawia
konto na liście. To polecenie usuwa oba — podmień tylko nazwę:

```powershell
$name = 'Claude-konto4'
Remove-Item "$env:APPDATA\$name" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item "$env:LOCALAPPDATA\Packages\Claude_pzs8sxrjxfjjc\LocalCache\Roaming\$name" -Recurse -Force -ErrorAction SilentlyContinue
```

Numeracja zawsze idzie od najwyższego istniejącego profilu, więc po skasowaniu
`Claude-konto4` kolejne nowe konto znów dostanie ten numer. Usunięcie profilu wylogowuje
to konto na tym komputerze i nic poza tym — rozmowy są po stronie serwera.

## Wymagania

- Windows 10 lub 11
- Claude Desktop zainstalowany z Microsoft Store (pakiet MSIX)
- Visual Studio z workloadem **Desktop development with C++** — tylko do budowania

## Budowanie

```bat
build.cmd
```

Wynik: `build\claude-profiles.exe` — x64, statycznie linkowany CRT, bez zależności
uruchomieniowych. Build traktuje ostrzeżenia jak błędy (`/W4 /WX /permissive-`), więc albo
przechodzi czysto, albo wcale.

Skrypt znajduje MSVC, sondując znane ścieżki instalacji Visual Studio; nie wymaga
`vswhere` ani wiersza poleceń dewelopera. Niektóre wersje Visual Studio wypisują na stderr
`'vswhere.exe' is not recognized` z własnego `vcvars64.bat` — to szum ze skryptów
Microsoftu, nie z tego projektu, a kompilacja i tak się udaje.

Ikonę generuje `tools\make-icon.ps1` do `res\launcher.ico`. Uruchamiaj tylko przy zmianie
wyglądu ikony; wynik jest w repozytorium.

## Instalacja ze źródeł

```bat
start.cmd
```

Buduje, instaluje i uruchamia jednym poleceniem. Poszczególne kroki:

```bat
build.cmd      :: kompilacja
install.cmd    :: kopia do %LOCALAPPDATA%\KKr\ClaudeProfiles + skrót na pulpicie
uninstall.cmd  :: usunięcie programu i skrótów
```

Odinstalowanie **nie rusza profili kont** — siedzą w nich zalogowane sesje, więc ich
skasowanie oznaczałoby ponowne logowanie. Usuń je ręcznie, jeśli naprawdę chcesz się ich
pozbyć.

## Kody wyjścia

| Kod | Znaczenie |
|-----|-----------|
| 0   | uruchomiono albo zamknięto okno wyboru |
| 1   | błąd — szczegóły w oknie dialogowym |
| 2   | nieprawidłowe argumenty |
| 3   | Claude Desktop nie jest zainstalowany |

## Log

Każde uruchomienie dopisuje się do `%LOCALAPPDATA%\KKr\ClaudeProfiles\claude-profiles.log`
(UTF-8, jeden znaczony czasem wiersz na zdarzenie): argumenty i tryb, ustalona ścieżka
pakietu, która strategia uruchomienia zadziałała albo z jakim kodem błędu padła, oraz czy
proces przeżył i czy katalog profilu się pojawił.

```bat
type %LOCALAPPDATA%\KKr\ClaudeProfiles\claude-profiles.log
```

Powstał po to, żeby diagnoza nieudanego uruchomienia nigdy nie wymagała odtworzenia
awarii. Zapis do logu nie może zablokować uruchomienia — każdy jego błąd jest po cichu
ignorowany. Plik rośnie bez ograniczeń, ale jedno uruchomienie kosztuje kilka krótkich
wierszy; skasowanie go w dowolnym momencie jest bezpieczne, a `uninstall.cmd` usuwa go
razem z resztą.

Tytuł okna wyboru zawiera datę i godzinę builda, więc od razu widać, czy zainstalowana
kopia to na pewno najnowsza kompilacja.

## Decyzje projektowe

**Ścieżka do `Claude.exe` jest ustalana w czasie uruchomienia.** Claude Desktop to pakiet
MSIX, więc jego katalog instalacyjny zawiera numer wersji
(`C:\Program Files\WindowsApps\Claude_<wersja>_x64__<hash>`) i zmienia się przy każdej
aktualizacji. Zapisanie jej na sztywno zepsułoby skrót po pierwszym update.

Źródłem podstawowym jest model pakietów (`GetPackagesByPackageFamily` /
`GetPackagePathByFullName` z `appmodel.h`), który działa niezależnie od tego, czy proces
działa wewnątrz kontenera MSIX. Rejestracja protokołu `claude://` jest tylko źródłem
awaryjnym: ten klucz rejestru istnieje *wyłącznie* wewnątrz kontenera aplikacji, więc
launcher uruchomiony ze skrótu na pulpicie go nie widzi. Rozważone i odrzucone:

- `FindPackagesByPackageFamilyName` — nie jest zadeklarowana w nagłówkach Windows SDK
  10.0.26100, mimo że istnieje jako eksport `kernel32`.
- Wzorzec `WindowsApps\Claude_*` — ACL na `WindowsApps` blokuje listowanie katalogu,
  `FindFirstFile` zwraca odmowę dostępu.
- Klucze rejestru `AppModel\Repository` — nie istnieją na maszynie testowej.

**Konto 1 startuje inaczej niż pozostałe.** Profil domyślny idzie przez
`IApplicationActivationManager::ActivateApplication`, a nie `CreateProcess`, bo tylko
aktywacja pakietu zachowuje tożsamość MSIX — od której zależą powiadomienia systemowe
i linki `claude://`. Dodatkowe profile muszą iść przez `CreateProcess`, bo tylko tak da
się przekazać `--user-data-dir`. W [FINDINGS.md](FINDINGS.md) jest opisane, dlaczego
oczywista alternatywa (przekazanie argumentów do `ActivateApplication`) nie działa.

**Brak własnej synchronizacji instancji.** Electron trzyma blokadę pojedynczej instancji
kluczowaną po katalogu danych, więc powtórne uruchomienie tego samego profilu tylko
przywołuje istniejące okno. Osobny mutex niczego by nie dodał.

**Okno wyboru rysujemy sami, okna błędów nie.** `TaskDialog` z ikoną systemową czyta się
jak komunikat o błędzie, co dla ekranu startowego jest mylące — stąd własne okno z
kartami, obsługą motywu ciemnego i zaokrąglonymi rogami Windows 11. Prawdziwe błędy nadal
używają `TaskDialog`, gdzie wygląd komunikatu systemowego jest na miejscu. Gdyby
comctl32 v6 był niedostępny, każde okno błędu spada do `MessageBox`.

**Ikona celowo nie przypomina znaku Claude.** To znak towarowy Anthropic, a łudząco
podobna ikona sugerowałaby powiązanie, którego nie ma. Ważniejszy jest jednak powód
praktyczny: ikona podobna do oryginału byłaby nie do odróżnienia od samej aplikacji na
pasku zadań. Glif przedstawia dwa nachodzące okna — czyli to, co program faktycznie robi.

## Ograniczenia

**Linki `claude://` zawsze otwierają konto 1.** Protokół jest zarejestrowany w systemie na
gołą aplikację, bez `--user-data-dir`. Wszystkie deep linki i callbacki OAuth trafiają
więc do profilu domyślnego — i dlatego kolejne konta wymagają
[logowania mailem i kodem](#logowanie-do-drugiego-konta). To ograniczenie systemowe: dwa
procesy nie mogą współdzielić jednej rejestracji protokołu.

**Katalogi profili nie są tam, gdzie wskazuje `--user-data-dir`.** Claude działa w
kontenerze MSIX, więc jego zapisy do `%APPDATA%` są przekierowywane do LocalCache pakietu.
Profil podany jako `%APPDATA%\Claude-konto2` faktycznie ląduje w
`%LOCALAPPDATA%\Packages\<PackageFamilyName>\LocalCache\Roaming\Claude-konto2`. Launcher
sprawdza obie lokalizacje — patrz [FINDINGS.md](FINDINGS.md).

**Konta nie współdzielą historii rozmów.** Ta jest po stronie serwera, przypisana do
konta. Lokalnie wspólny pozostaje `%USERPROFILE%\.claude` (sesje Claude Code, pamięć,
projekty), bo leży poza katalogami danych Electrona.

**Plik nie jest podpisany cyfrowo**, więc SmartScreen ostrzega przy świeżo pobranej kopii.
Zbudowanie samodzielnie omija to ostrzeżenie.

**Związany z jedną nazwą rodziny pakietu.** Launcher celuje w `Claude_pzs8sxrjxfjjc`;
gdyby Anthropic wydał aplikację pod inną tożsamością, trzeba poprawić stałą w
[src/main.cpp](src/main.cpp).

## Znaleziska

[FINDINGS.md](FINDINGS.md) dokumentuje to, co wyszło przy budowaniu tego programu —
wirtualizację ścieżek MSIX, nieudokumentowaną wartość
`PROC_THREAD_ATTRIBUTE_PACKAGE_FULL_NAME` i powód, dla którego argumenty
`ActivateApplication` nigdy nie docierają do aplikacji Electrona. Jeśli próbujesz
uruchomić drugą instancję dowolnej aplikacji Electrona ze Store, ten plik jest zapewne
bardziej przydatny niż sam launcher.

## O kodzie

Komentarze w kodzie są po polsku, dokumentacja po angielsku i polsku. Komentarze
tłumaczą *dlaczego* podjęto daną decyzję, a nie co robi linijka — powstawały razem
z debugowaniem, które do nich doprowadziło.

## Autor

**Krzysztof Krysztofczyk** — [@kkrysztofczyk](https://github.com/kkrysztofczyk). Jedno
z narzędzi `kkr-*`: małych, samodzielnych programów na Windows. Błędy i pomysły →
[zgłoszenia](https://github.com/kkrysztofczyk/kkr-claude-profiles/issues).
