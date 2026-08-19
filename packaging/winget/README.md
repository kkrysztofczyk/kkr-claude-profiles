# winget

Manifesty do zgłoszenia pakietu w [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs).
Zgłoszenie jest bezpłatne i nie wymaga konta deweloperskiego — to zwykły pull request.

Po przyjęciu użytkownik instaluje program poleceniem:

```
winget install Krysztofczyk.ClaudeProfiles
```

## Jak zgłosić nową wersję

Najprościej narzędziem `wingetcreate`, które samo policzy sumę kontrolną i otworzy PR:

```powershell
winget install Microsoft.WingetCreate

wingetcreate update Krysztofczyk.ClaudeProfiles `
  --version 1.0.2 `
  --urls https://github.com/kkrysztofczyk/kkr-claude-profiles/releases/download/v1.0.2/claude-profiles.exe `
  --submit
```

Ręcznie: skopiuj katalog z poprzednią wersją, podmień `PackageVersion`, `InstallerUrl`,
`InstallerSha256`, `ReleaseDate` i `ReleaseNotesUrl`, a potem wrzuć pliki do
`manifests/k/Krysztofczyk/ClaudeProfiles/<wersja>/` w forku `winget-pkgs` i otwórz PR.

Sumę kontrolną bierz **z opublikowanego wydania**, nie z lokalnego builda — musi
odpowiadać dokładnie temu plikowi, który winget pobierze:

```powershell
(Invoke-WebRequest https://github.com/kkrysztofczyk/kkr-claude-profiles/releases/download/v1.0.2/SHA256SUMS.txt -UseBasicParsing).Content
```

## Walidacja przed zgłoszeniem

```powershell
winget validate --manifest packaging\winget\1.0.1
```

Test instalacji z lokalnych manifestów (wymaga włączonego trybu dewelopera
i `winget settings --enable LocalManifestFiles`):

```powershell
winget install --manifest packaging\winget\1.0.1
```

## Dlaczego `portable`

Wydanie to pojedynczy plik `.exe` bez instalatora, więc `InstallerType: portable`.
winget kopiuje plik do swojego katalogu i zakłada alias `claude-profiles`, dzięki
czemu program da się uruchomić z dowolnego terminala, a `winget uninstall` sprząta
po sobie.

Nie ma tu skrótu na pulpicie ani w menu Start — instalacja portable go nie tworzy.
Kto woli skrót, może dalej pobrać `.exe` z wydania albo zbudować ze źródeł
i użyć `install.cmd`.
