# ZenCore-Test 0.8.3 — AMD Ryzen 9 9950X3D

**Aktualnie (0.8.3):** program nie tworzy automatycznych plików TXT.
Opis wcześniejszych wersji poniżej zawiera informacje historyczne.

Natywny diagnostyczny program konsolowy Windows x64, C++20, bez .NET.
Cel: walidacja telemetrii przed integracją z CPU Monitor Lite.
Kod programu: GPL-3.0-only. Dwa osadzone moduły PawnIO: LGPL-2.1-or-later.

## Wymagania
- Windows 11 x64, AMD Ryzen 9 9950X3D (AuthenticAMD, Family 1Ah, Model 44h).
- Visual Studio 2026 z Desktop development with C++, MSVC 14.52 (cl 19.52) lub nowszym, Windows SDK 10.0.26100 lub nowszym.
- CMake >= 4.2 (pierwsza wersja generatora Visual Studio 18 2026).
- Do odczytu sprzętowego: oficjalnie zainstalowany podpisany sterownik PawnIO: https://pawnio.eu/
  Nie instalujemy sterownika automatycznie. Nie wyłączaj Secure Boot, HVCI ani weryfikacji podpisów.
  Jeżeli sterownik odmówi załadowania modułu, użyj zgodnej oficjalnej wersji; brak dostępu to błąd, nie powód do obejścia zabezpieczeń.
- Nie trzeba instalować HWiNFO, ZenTimings, WinRing0, InpOut ani .NET.
- Testy dekodowania nie potrzebują sterownika ani procesora AMD.

## Kompilacja
W Developer PowerShell for VS 2026 wejdź do katalogu po rozpakowaniu:
```powershell
.\build.ps1
```
Domyślnie buduje Release, v145, host x64, MSVC 14.52, statyczny CRT (/MT),
O2, LTCG, usuwa nieużywany kod. Uruchamia CTest i podaje ścieżkę oraz rozmiar EXE.
Kod nie wymaga AVX512: przy tym obciążeniu koszt dominuje w IOCTL, nie arytmetyka.
Jeśli masz inną wersję MSVC, podaj zainstalowaną wersję (np. pełną wersję z katalogu VC\Tools\MSVC):
```powershell
.\build.ps1 -ToolsetVersion 14.52.XXXXX
.\build.ps1 -Configuration Debug
```
Powyższe XXXXX to symbol zastępczy, nie rzeczywista wersja kompilatora.
Alternatywnie:
```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -T "v145,host=x64,version=14.52"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Pierwsze uruchomienie
```powershell
cd .\build-vs2026-14.52\Release
.\ZenCore-Test.exe --info
.\ZenCore-Test.exe --samples 10 --interval 1000
.\ZenCore-Test.exe --dump-pm > telemetry.txt 2>&1
```
Pierwsze polecenie wykonuje tylko CPUID i odczyt topologii Windows, bez sterownika.
Drugie uruchom po instalacji PawnIO, w razie odmowy dostępu z podniesionymi uprawnieniami.
Próbki są oddalone o co najmniej wybrany odstęp (czas IOCTL i drukowania jest dodatkowy).
Trzecie wypisuje tabelę PM (offset, surowe bity, interpretacja float), tylko dla dopuszczonych wersji.
Można użyć Ctrl+C do zakończenia. Domyślne wywołanie: jedna próbka po ok. 1 s.
Na pierwszy test zamknij inne narzędzia telemetryczne, aby uniknąć konfliktów.
Kod wyjścia: 0 = sukces, 1 = błąd argumentu/wyjątek, 2 = nieobsługiwany CPU,
3 = niepełny dostęp do podstawowych kanałów sprzętowych (nadal możliwe są częściowe odczyty).
N/A oznacza niedostępny/odrzucony pomiar; zero nie zastępuje błędu transportu.

## Kanały
| Kanał | Źródło |
|---|---|
| CPU, CPUID | instrukcja CPUID |
| Grupy L3 / 96 MiB X3D i 32 MiB bez V-Cache | GetLogicalProcessorInformationEx |
| Obciążenie całego CPU i grup L3 | NtQuerySystemInformation (klasa 8), różnice liczników kernel/user/idle, średnia logicznych wątków |
| Tctl i temperatura fizycznych CCD 0/1 | SMN przez AMDFamily17 |
| Moc pakietu CPU (W, średnia z odstępu pomiarowego) | MSR energy unit i package energy |
| SMU firmware, wersja PM | RyzenSMU |
| FCLK/UCLK/MCLK | PM, wartości odniesione do BCLK 100 MHz |
| CLDO VDDP/VDDG IOD/VDDG CCD | PM |
| VID, zmierzone V, A, oszacowane V×I, VRM temp dla szyn VDD, SOC, MISC | PM/SVI3 |

Identyfikacja cache 3D V-Cache jest osobna od fizycznych numerów CCD czujników.
Program nie przypisuje numeru fizycznego CCD do grupy L3 na podstawie kolejności Windows.
Limity PPT/TDC/EDC oraz efektywne zegary rdzeni są teraz implementowane (patrz niżej). BCLK, SPD, AGESA i mapowanie fizycznych CCD do L3 nadal nie są implementowane. Moc CPU jest liczona z licznika energii, nie z sumy szyn ani z PPT.
SVI3 V×I to obliczenie z dwóch odczytów, nie drugi niezależny pomiar mocy pakietu.

## Domyślnie bez zmian ustawień
Bez opcji limitów program pozostaje monitorem. Warstwa PawnIO nie wystawia dowolnego
wywołania, zapisu SMN/MSR ani dowolnej komendy SMU. Jedynymi setterami nastaw
są trzy komendy RSMU PPT/TDC/EDC używane wyłącznie w trybie kontroli limitów.
Na poziomie protokołu SMN odczyt wymaga ustawienia indeksu, a SMU odświeżenia tabeli do DRAM.
Uchwyt GENERIC_READ|GENERIC_WRITE wynika z API PawnIO. Program nie instaluje usług,
nie ładuje własnego sterownika i nie omija polityk Windows.

## Nowości 0.3.0 — ręczna regulacja limitów
Tryb eksperymentalny wyłącznie dla Ryzen 9 9950X3D stepping 0, pełnych 16C/32T,
SMU 98.87.0 (0x625700) i PM 0x620205. Inny firmware zostaje odrzucony.
Zamknij Ryzen Master, PBO2 Tuner i inne narzędzia regulacji przed testem.

Przykład testu jednego limitu przy wartości początkowej 88 W:
```powershell
.\ZenCore-Test.exe --set-ppt 85
.\ZenCore-Test.exe --set-ppt 85 --apply
.\ZenCore-Test.exe --samples 3 --interval 1000
.\ZenCore-Test.exe --restore przed.txt
.\ZenCore-Test.exe --restore przed.txt --apply
```
Pierwsze wywołanie oraz restore bez --apply tylko odczytują i wyświetlają plan.
Zapis wymaga wpisania APPLY (wielkie litery). Wszystkie trzy limity można podać
jednocześnie: --set-ppt, --set-tdc, --set-edc. Wartości całkowite w W/A.
Dopuszczalne zakresy programu: PPT 40–200 W, TDC 25–160 A, EDC 40–225 A.
To arbitralne ograniczenia programu, nie gwarantowane bezpieczne zakresy AMD.
Zwiększenie limitów i możliwość przywrócenia obniżanego limitu muszą mieścić się
w odczytanych limitach fused. Brak odczytu fused blokuje daną zmianę.
Od 0.8.3 nie zapisujemy kopii TXT, a --backup usunięto. Restore działa tylko z wcześniej posiadanym plikiem.
Nie zmienia się CO, boost, scalar, napięć, limitu temperatury ani BIOS.
Zmiany dotyczą działania SMU w bieżącej sesji; firmware może je nadpisać.
Podgląd i zapis są oddzielone; po potwierdzeniu program sprawdza ponownie nastawy,
trzyma stan początkowy w pamięci, a następnie wysyła settery. RSMU 0x56/57/58, wartości w mW/mA.
Nie ma automatycznego MP1 fallback, trybu OC ani zapisu na starcie Windows.
Po każdej zmianie weryfikowane są wszystkie trzy aktywne limity PM. Błąd oznacza
przerwanie dalszych zmian (kod wyjścia 4 przy błędzie transakcji). Zmiana może być
częściowa mimo błędu; nie ma ślepego ponawiania lub automatycznego rollback.
Odczytaj aktualne limity przed ręcznym przywróceniem kopii. Jeśli firmware odmówi
lub komputer się zawiesi, ustaw znane wartości w BIOS/UEFI i uruchom ponownie.
Kopia nie jest pełnym zrzutem ustawień BIOS, zawiera jedynie trzy aktywne limity.

Poprawki telemetrii: obciążenie korzysta z jednolitego odczytu liczników Windows
zamiast PDH. EDC index 51 usunięto z prezentacji prądu; na danych użytkownika
pokrywał się z mocą VDDCR_VDD w W. EDC index 64 oraz IOD hotspot nadal kandydaci.
Nie interpretujemy ich jako potwierdzonych czujników.

## Stan testów
Testy matematyki przenośnej: PASS (g++ C++20/Linux, ostrzeżenia jako błędy). Test bazowy 0.1.0 na sprzęcie użytkownika zakończył się pomyślnie (SMU 98.87.0, PM 0x620205). Kanały 0.2.0 sprawdzono w raporcie użytkownika. Nowe sterowanie i liczniki Windows 0.3.0 wymagają testu na docelowym PC.
Brak środowiska Visual Studio/Windows i rzeczywistego 9950X3D w sesji:
kompilacja Win32 i zgodność odczytów z BIOS/AGESA wymagają testu na docelowym PC.
To wersja diagnostyczna, nie zwalidowany monitoring produkcyjny. Porównaj temperatury
i moc z HWiNFO/ZenTimings uruchamianymi osobno, w spoczynku i podczas normalnego obciążenia.
Zachowaj raport tekstowy z próbek i wersję PM/SMU do dalszej integracji.

Szczegóły analizy kodu: ANALIZA.md. Pochodzenie, licencje i źródła: NOTICE.md.


## Nowości w 0.2.0
- Bieżące wartości i limity PPT/TDC/EDC z PM Table, wykorzystanie w procentach.
- Aktywny limit temperatury (PM), temperatura IOD i temperatury 16 fizycznych slotów PM (0x620205).
- Curve Optimizer (signed low 16-bit), Max Boost i PBO Scalar odczytywane jednorazowo po uruchomieniu.
- Eksperymentalna identyfikacja bieżącego EDC: indeks 51 wg LibreHardwareMonitor, a 64 jako dodatkowy kandydat wg gnr-smu. W 0.3.0 indeks 51 usunięto z prezentacji prądu, indeks 64 pozostaje kandydatem.
- Opcja `--core-clocks`: średni efektywny zegar SMT każdego rdzenia systemowego, Delta APERF / czas i moc rdzenia z MSR C001029A (jeden reprezentatywny wątek rdzenia).
- `--summary`: min/max/średnia wyłącznie poprawnych próbek.
- `--csv plik.csv`: zapis w długim formacie (sample,elapsed_s,sensor,value,unit). Sample 0 to ustawienia z momentu startu. Puste pole = N/A; gdy odczyt całej PM ulegnie awarii, wiersze z PM nie powstaną. Program odmawia nadpisania istniejącego CSV.
- `--no-smu-queries`: pomija trzy dodatkowe gettery RSMU; przydatne do rozdzielenia problemów z PM i SMU.
- `--core-clocks` jest opcjonalne, ponieważ przełączanie affinity i liczne IOCTL wybudzają rdzenie; nie włączaj do lekkiego monitoringu bez pomiaru narzutu.

### Zalecany pierwszy test
```powershell
.\build.ps1
cd .\build-vs2026-14.52\Release
.\ZenCore-Test.exe --samples 5 --interval 1000
.\ZenCore-Test.exe --samples 10 --interval 1000 --core-clocks --summary --csv telemetry-v02.csv
```
Jeśli komendy getterów zwracają błąd, użyj:
```powershell
.\ZenCore-Test.exe --no-smu-queries --samples 5 --interval 1000
```
Porównaj z PBO2 Tuner: około 88 W PPT, 75 A TDC, 150 A EDC, limit 95 C, MaxBoost
5750 MHz, scalar 1 i CO -20 na każdym rdzeniu (referencja użytkownika z 22.12.2026; NIE są to stałe wartości w kodzie).
Pomiar mocy z MSR nie jest utożsamiany z PPT. Nie oznaczamy fizycznych slotów SMU jako X3D na podstawie numeracji Windows.
OS core z etykietą X3D jest przypisany do cache 96 MiB poprzez maski Windows.
Wskaźniki PM dla mocy pojedynczego slotu są opisane jako kandydaci; niezależna moc z MSR jest osobnym kanałem.

## 0.4.0 — kompaktowe natywne GUI

Wersja 0.3.0 została potwierdzona na komputerze użytkownika: zapis PPT/TDC/EDC,
kopie zapasowe i przywrócenie 88 W / 75 A / 150 A. Wersja 0.4.0 zachowuje
konsolę i wydziela współdzieloną transakcję zapisu do wykorzystania przez GUI.

Po `build.ps1` uruchom:
```powershell
.\build-vs2026-14.52\Release\ZenCore-GUI.exe
```
Jeżeli PawnIO zwraca odmowę dostępu, uruchom z podniesionymi uprawnieniami.
Nie omijaj zabezpieczeń Windows. GUI jest przeznaczone tylko dla zweryfikowanej
konfiguracji 9950X3D, stepping 0, 16C/32T, SMU 98.87.0, PM 0x620205.

- Trzy kolumny: aktualne limity, edytowalne cele i odczytane limity fused.
- Przywróć domyślne: przywraca w polach Nowy aktywne wartości; dostępne po zmianie pola.
- Zastosuj: pokazuje stary/nowy zestaw oraz lokalizację kopii, wymaga potwierdzenia
  (domyślnie Nie). Wspólny backend ponownie sprawdza aktualny stan, limity fused,
  zapisuje kopię i weryfikuje pełny zestaw po każdym setterze.
- Wczytaj kopię: wybiera plik tekstowy zgodny z wersją konsolową; tylko uzupełnia
  pola edycji, nie zapisuje do SMU. Zawsze trzeba osobno nacisnąć Zastosuj.
- Trzy profile w INI (zapis/wczytanie), tylko ręczne. Wczytanie profilu również
  nie wykonuje zapisu do SMU. Nadpisanie profilu wymaga osobnego potwierdzenia.
- Telemetria co ok. sekundę w osobnym wątku: obciążenie CPU i domen L3
  (96 MiB X3D i 32 MiB), temperatury Tctl oraz fizycznych CCD0/CCD1,
  moc MSR, PPT, TDC, niepotwierdzony EDC. Nie utożsamiamy numerów fizycznych
  czujników z domenami L3. Próbki mogą być pomijane podczas operacji sprzętowych.
- Boost, scalar i CO 16 fizycznych slotów SMU odczytywane przy inicjalizacji
  (bez osobnego przycisku odświeżania).
- PL/EN, Always on top, skalowanie DPI. Okno ma stały rozmiar logiczny 540×578.
- Ustawienia i kopie GUI: `%LOCALAPPDATA%\ZenCore-Test\`.
  Plik INI: `ZenCore-Test.ini`. Kopie: `ZenCore-limits-*.txt`.
  Przy braku dostępu do tego katalogu przycisk zapisu sprzętowego jest nieaktywny.
- GUI i konsola to dwa osobne EXE, bez .NET. Nie uruchamiaj ich jednocześnie
  w trakcie regulacji, ani z innymi tunerami.
- Błąd zapisu może oznaczać zmianę częściową. Nie ma automatycznego retry ani
  rollback; odczytaj wartości ponownie i ręcznie wczytaj odpowiednią kopię.
  Brak automatycznej zmiany limitów przy uruchomieniu, profilu lub zmianie języka.

Testy przenośne (Linux, g++ C++20): PASS. GUI, kompilacja Windows i operacje
w realnym SMU wersji 0.4.0 nie zostały uruchomione w środowisku testowym.
Następny test na docelowym PC: uruchom GUI, sprawdź odczyty, zapisz/wczytaj profil
bez zastosowania, następnie wykonaj test PPT 88 → 85 W i przywróć kopię.

## 0.5.0 — Advanced GUI

Nowa wersja wprowadza wszystkie rozszerzenia uzgodnione po teście 0.4.0.
Główne okno 540×495 jednostek logicznych (wcześniej 540×578); przełącznik
Zaawansowane / Limity i monitoring pokazuje dwa panele w jednym oknie.

- Paski wykorzystania PPT i TDC: wartość PM / aktywny limit.
  EDC jest żółtym paskiem z gwiazdką — PM[64] nadal tylko kandydat,
  nie zatwierdzony odczyt prądu. Paski pokazują także wartość procentową.
- Min/max Tctl i mocy pakietu MSR w bieżącej sesji, przycisk resetowania.
- Interwały odświeżania: 500, 1000, 2000, 5000 ms, zapamiętywane w INI.
- Minimalizacja do tray (dwuklik przywraca, menu prawym przyciskiem,
  przywrócenie ikony po restarcie Explorera). Zamknięcie nadal kończy program.
- Jasny/ciemny motyw, zapamiętany w INI; okna dialogowe systemowe mogą
  pozostać jasne, zależnie od Windows. PL/EN oraz Always on top zachowane.
- CO: cele dla 16 fizycznych slotów SMU, osobne pola, wpisanie wartości
  zbiorczej jedynie uzupełnia pola. Nie utożsamiamy numeracji SMU z OS.
- Tctl Max, Max Boost (bezwzględne MHz, nie offset +MHz), PBO Scalar (całkowite x).
- Wczytaj profil/kopię w panelu głównym: wszystkie pola zaawansowane oraz
  PPT/TDC/EDC są uzupełniane, ale nic nie zostaje zapisane do SMU. Dwie
  niezależne operacje Zastosuj: PBO oraz Zaawansowane.
- Profil w INI używa ZCT-FULL-1. Stare ZCT-LIMITS-1 nadal można wczytywać.
  Kopia zaawansowana ZenCore-full-*.txt zawiera PBO i wszystkie odczytane
  ustawienia zaawansowane. Kopie te można wczytać w GUI.
  Konsolowe --restore nadal obsługuje wyłącznie format limitów ZCT-LIMITS-1.

### Eksperymentalne komendy RSMU (jeszcze nieprzetestowane na sprzęcie)

| Nazwa | Polecenie | Argument |
|---|---|---|
| Tctl Max | 0x59 | °C (całkowite) |
| Max Boost | 0x70 | MHz (całkowite) |
| Scalar | 0x5B | x × 100 |
| CO per SMU slot | 0x06 | CCD [31:28], core [23:20], signed low16 |
| Fused Tctl (odczyt) | 0xDE | 0 |

Źródło: ZenStates-Core Zen4Settings i Zen5Settings (dziedziczenie),
SetTctlMax, SetBoostLimitAllCore, SetPBOScalar, SetPsmMarginSingleCore,
Utils.MakePsmMarginArg. Upstream dla CO preferuje MP1, lecz udostępnia
także RSMU. Tu używamy wyłącznie RSMU, bez automatycznego MP1 fallback
i bez włączania trybu OC. Zbiorcze CO wysyłane jako indywidualne zmiany
wyłącznie dla slotów różniących się od zweryfikowanego stanu początkowego.

Ograniczenia aplikacji, **nie gwarancja bezpiecznej pracy**: CO -30..0,
Scalar 1..2x, Boost 3000..5750 MHz, Tctl 60..95°C. Zapis Tctl dodatkowo
wymaga uzyskania wiarygodnego fabrycznego limitu temperatury (bez zgadywania
jednostek; N/A blokuje ten zapis). Weryfikacja obejmuje cały zestaw 19
pól zaawansowanych i trzy limity PBO; program nie wyśle kolejnej zmiany,
jeśli odczyt nie jest zgodny. Przed zapisem ponownie odczytuje sprzęt pod
mutexem i tworzy kopię. Przy błędzie możliwa jest częściowa zmiana; nie
ma automatycznych ponowień zapisu ani rollback. Na pierwszym teście zmieniaj
tylko jedno pole, po czym zweryfikuj odczyt oraz ręcznie przywróć kopię.
Test CO: można najpierw zmienić jeden aktywny slot z -20 na -19, a
następnie przywrócić -20; nie jest to potwierdzenie stabilności.

Nie zapisujemy ustawień do BIOS, nie stosujemy profilu przy starcie,
nie modyfikujemy napięć bezpośrednio. Zamykanie innych tunerów przed
operacją jest wymagane. Weryfikacja wartości nie dowodzi stabilności CPU.

Testy przenośne: PASS (g++ C++20, -Wall -Wextra -Wpedantic -Werror);
kodowanie CO, mapowanie setterów, ograniczenia, fuse, min/max, zapis i
odczyt profilu pełnego i starego formatu. Nie wykonano kompilacji MSVC
ani testu nowego GUI i rzeczywistych zaawansowanych zapisów na CPU.

## 0.5.1 — poprawka układu telemetrii
Na podstawie zrzutu ekranu z Windows: ostatni wiersz MSR min/max był ucięty.
Pięć osobnych jednoliniowych etykiet, wspólny wiersz Tctl/MSR min/max, zapas
11 jednostek logicznych do dolnej krawędzi grupy. Rozmiar okna 540×495
pozostaje bez zmian. Silnik sprzętowy i profile niezmienione.

## 0.6.0 — interfejs, przyciąganie i motywy SendToNAS

- Usunięta cała kolumna Wykorzystanie w GUI, wraz z trzema paskami.
  Odczyty PPT i TDC oraz kandydat EDC są nadal w telemetrii.
  Pomiary konsolowe nie zostały usunięte.
- Przyciąganie okna włączone domyślnie. Checkbox Przyciągaj pozwala je
  wyłączyć, a przytrzymanie Shift podczas przeciągania chwilowo pomija.
  Próg 12 jednostek DPI, krawędzie obszaru roboczego monitora oraz
  krawędzie widocznych, niezminimalizowanych sąsiadujących okien.
  Przyciąganie przesuwa prostokąt, nie zmienia jego rozmiaru.
- Skala w dolnym selektorze: Auto, 70%, 75%, 80%, 90%, 100%, 125%, 150%,
  175%, 200%. Auto śledzi DPI monitora, ręczna skala jest bezwzględna
  (100% odpowiada 96 DPI), zgodnie z SendToNAS. Skalowane są fonty,
  kontrolki obu paneli i rozmiar klienta okna (540×495 przy 100%).
  Okno nie ma swobodnego rozciągania myszą — rozmiar zmienia selektor.
  Bardzo duże skale mogą przekraczać obszar roboczy małego monitora.
- Osiem dokładnych palet RGB z najnowszej zapisanej bazy użytkownika
  SendToNAS_Fix4_CompactTabs (21.12.2026): ASUS ROG, Black, Burnt Orange,
  Dark Mint Gradient, Dark Mint, Dark, Light, Retro Wave. Wykorzystano
  kolory pól, tła, tekstu, akcentów, ramek i gradientu. Pasek tytułu
  dopasowany przez DWM. Systemowe dialogi i niektóre elementy natywnych
  kontrolek mogą zachować wygląd systemu.
- Wykorzystano ten sam plik INI ZenCore-Test.ini; nowe klucze [UI]:
  Theme (nazwa), Scale (0=Auto), Snap (0/1). Stary klucz Dark migruje do
  Dark lub Light, jeśli brak Theme. Profile sprzętowe bez zmian.
- Brak nowych setterów i zmian w backendzie PawnIO/SMU. GUI 0.6.0 i
  kompilacja Windows wymagają sprawdzenia na komputerze użytkownika.
  Testy przenośne skali, przyciągania, telemetrii i walidacji: PASS.

## 0.6.1 — MSVC C4244

Poprawka wczytywania profili INI: pola formatu ZCT są ASCII, dlatego
sprawdzamy każdy znak przed jawną konwersją wchar_t → char. Odrzucamy
rekordy spoza ASCII oraz podejrzenie obcięcia rekordu przez API INI.
Brak wyłączenia ostrzeżeń kompilatora, brak zmian w interfejsie i SMU.

## 0.6.2 — bez automatycznych odczytów w tle

Timer automatycznego odświeżania GUI działa tylko, gdy główne okno jest
widoczne, niezminimalizowane i jest aktywnym oknem Windows. W trybie
Always on top nieaktywne okno również wstrzymuje odczyty. Minimalizacja,
ukrycie w zasobniku, przełączenie do innej aplikacji i okna modalne
zatrzymują timer; nie startują nowe zadania telemetryczne.
Odczyt będący już w toku może się zakończyć (nie przerywamy IOCTL).
Po aktywacji okna odczyt wznawia się automatycznie, ze świeżą bazą
liczników obciążenia i mocy oraz ponownym odczytem ustawień SMU.
Min/max zachowują wcześniej zebrane poprawne wartości.
Ręcznie zatwierdzony zapis sprzętowy i jego weryfikacja są kończone
bez przerwania. Konsola, mechanizm zapisu oraz profile bez zmian.
Testy warunków odświeżania i pozostałe testy jednostkowe: PASS.
Zachowanie komunikatów aktywacji i zasobnika wymaga testu pod Windows.

## 0.6.3 — C4458 / kontrola blokady EXE

Parametr App::start_poll zmieniono z refresh na refresh_settings, aby nie
ukrywał uchwytu kontrolki App::refresh (MSVC C4458). Brak zmiany zachowania.

build.ps1 przed konfiguracją i kompilacją sprawdza istniejące pliki EXE
wybranego katalogu budowania: wykrywa aktywny proces o tej samej ścieżce
i sprawdza możliwość otwarcia pliku do zapisu wyłącznie na czas kontroli.
W przypadku blokady wyświetla jasny komunikat. Nie kasuje EXE i nie zamyka
procesów automatycznie. Jeśli linker zgłasza LNK1104, zamknij GUI również
z zasobnika (Zakończ), poczekaj na zakończenie ew. operacji sprzętowej i ponów
budowanie. Jeżeli problem pozostaje, sprawdź prawa zapisu i inne blokady.
Kontrola nie eliminuje blokady, która powstanie już po jej wykonaniu.

## 0.6.4 — korekta panelu telemetrii

Przycisk Reset min/max przeniesiono do wnętrza ramki Telemetria,
na prawo od krótkiego wiersza EDC, z odstępem od tekstu i pozostałych
wierszy. Rozmiar okna, motywy oraz skalowanie pozostają bez zmian.
Pierwsza próbka po uruchomieniu lub wznowieniu odświeżania wyznacza
bazę liczników. Status informuje wówczas o oczekiwaniu na kolejną
próbkę; N/A dla obciążenia i mocy pozostaje poprawnym oznaczeniem
braku pomiaru, a nie zerem. Odświeżanie w tle pozostaje wyłączone.
Backend sprzętowy i ustawienia nie zostały zmienione.

## 0.6.5 — predefiniowane profile i ikona

Lista profili zawiera dotychczasowe trzy sloty własne (nie zmieniają się
klucze INI) oraz cztery stałe profile na podstawie zrzutów użytkownika:
ECO 65 = 88/75/150, ECO 105 = 142/110/170, ECO 170 = 230/160/225,
Disabled = 1000/1000/1000 (PPT W / TDC A / EDC A). Wszystkie mają
Tctl 95 °C, Max Boost 5750 MHz, Scalar 1x. CO nie jest częścią presetów;
nie zmieniamy jego pól (poza normalną inicjalizacją odczytanymi wartościami).
Latency Killer nie jest obsługiwany przez ten projekt.

Wczytaj profil pokazuje dokładne wartości. Jeśli mieszczą się w polityce
aplikacji, aktualnie odczytanych ograniczeniach fused i dostępnych
getterach, wypełnia pola docelowe; niczego nie zapisuje do sprzętu.
Zapisy limitów i parametrów zaawansowanych są oddzielnie zatwierdzane
dotychczasowym mechanizmem. Przyciskiem Zapisz profil zapisujemy tylko
własne sloty. Presety oznaczone * przekraczają dotychczasową politykę:
ECO 170 i Disabled są dostępne wyłącznie jako podgląd z komunikatem,
nie zmieniają nawet pól docelowych. Nie interpretujemy 1000 jako komendy
wyłączającej ograniczenia ani nie obcinamy limitów po cichu. Brak zmian
w funkcjach zapisu SMU, walidacji transakcji i odczycie fused.

Dodano oryginalną pomarańczowo-czarną ikonę układu z literą Z, inspirowaną
kolorami Ryzen (nie jest to oficjalne logo AMD). Osadzona jako zasób ICO
w obu EXE, z rozmiarami 16/24/32/48/64/128/256 px. GUI korzysta z niej
w klasie okna i zasobniku. Skrypt assets/make_icon.py może odtworzyć
ikonę przy użyciu Pillow; nie jest potrzebny podczas kompilacji CMake.

## 0.6.6 — wszystkie presety PBO dostępne do zastosowania

Naprawiono kolizję parametru small z makrem Windows SDK w funkcji ikony
(zmieniono nazwę na use_small_icon). Wszystkie cztery presety można
wczytać do pól i zatwierdzić przyciskiem Zastosuj. Wczytanie nie wysyła
poleceń sprzętowych. Ustawienia zaawansowane wypełniają się tylko przy
kompletnym odczycie getterów, CO nie jest modyfikowane.

Eksperymentalna ścieżka zapisu GUI pozwala wyłącznie na dwa dokładne
zestawy ponad dotychczasową politykę: 230/160/225 oraz 1000/1000/1000.
Pozostałe zestawy podlegają zwykłym zakresom i odczytom fused.
Przed eksperymentalnym zapisem pojawia się ostrzeżenie i wymagane jest
potwierdzenie (domyślnie Nie). To żądanie wartości limitów, nie polecenie
wyłączenia ochrony termicznej czy zabezpieczeń sprzętowych. Nie są to
potwierdzone bezpieczne wartości płyty/CPU. Firmware może je odrzucić
albo ograniczyć; zgodność w PM nie dowodzi bezpieczeństwa obciążenia.

Warunki: świeży odczyt aktywnych limitów i getterów fused dla zmienianych
pól, ten sam firmware 625700/620205, zapis kopii przed setterem, odczyt
kontrolny każdej zmiany. Przy niezgodności przerwanie bez automatycznych
prób ponawiania lub rollbacku. Można wrócić z wartości eksperymentalnych,
w tym po częściowym zapisie, do mieszczących się w zwykłym zakresie i
fused. Kopia zawiera rzeczywiste limity przed próbą, lecz odtworzenie
nietypowej, częściowej konfiguracji poza zwykłym zakresem nie jest
gwarantowane. Nie zapisujemy do BIOS ani nie rozciągamy zakresu ręcznych
poleceń konsoli. Konsola zachowuje --apply i dotychczasowe ograniczenia.
Nie wyłączono ostrzeżeń kompilatora.

Testy przenośne walidacji planów, zakresów, rekonfiguracji i odczytu:
PASS. Nie przeprowadzono kompilacji MSVC ani testu rzeczywistego
wysłania komend eksperymentalnych na procesorze.

## 0.6.7 — automatyczne wczytywanie pól po wybraniu profilu

Usunięto przycisk Wczytaj profil; lista profili jest szersza, przycisk
Zapisz profil pozostaje po prawej. Zmiana pozycji przez użytkownika
(CBN_SELCHANGE) natychmiast kopiuje limity PPT/TDC/EDC do kolumny Nowy
i wczytuje odpowiadające pola zaawansowane zgodnie z dotychczasową logiką.
Nie wywołuje żadnego settera SMU. Wymagane jest nadal osobne Zastosuj.
Pierwsza pozycja Wybierz profil jest neutralna, a puste sloty własne
pozostawiają pola bez zmian, ułatwiając zapis nowych profili. Nie zmieniono
kluczy INI Slot1–Slot3 ani parametrów czterech presetów. Zmiana języka
nie wywołuje automatycznego ponownego wczytania. Podczas zapisu sprzętowego
lista profili jest zablokowana. Weryfikacja rzeczywista GUI na Windows
pozostaje do wykonania.

## 0.6.8 — nieudany zapis bez wyskakującego okna

Usunięto modalne ostrzeżenie końcowe o nieudanym zapisie (limity oraz
ustawienia zaawansowane). Zamiast tego pasek stanu pokazuje "Zapis
przerwany" z rzeczywistym błędem oraz informację o sprawdzeniu aktywnych
wartości. Odczyty automatyczne nie zamieniają błędu zapisu na komunikat
"Gotowy"; stan błędu pozostaje do następnej jawnie zatwierdzonej próby
zapisu. Kopie zapisywane przed setterem nadal znajdują się w dotychczasowym
katalogu LocalAppData/ZenCore-Test i można je wybrać przez Wczytaj kopię.
Potwierdzenia przed zapisem, komunikat o udanym zapisie oraz pozostałe
dialogi pozostają bez zmian. Nie maskujemy błędów sterownika i nie
ponawiamy automatycznie zapisów. Zmiana dotyczy prezentacji błędu w GUI,
nie przyczyny Win32 1359 ani protokołu SMU.

## 0.6.9 — logo Ryzen z obrazu użytkownika

Zastąpiono własną ikonę ZenCore dokładnym obrazem przekazanym przez
użytkownika (Ryzen i AMD na ciemnym tle). Kwadratowe kadrowanie usuwa
nadmiar tła bez rozciągania grafiki ani zmiany znaku. ICO zawiera rozmiary
16, 24, 32, 48, 64, 128 i 256 px; najmniejsze wersje mogą mieć słabiej
czytelny napis ze względu na rozdzielczość. Zasób 5000 pozostaje wspólny
dla obu EXE i wykorzystywany przez okno i tray. Obraz źródłowy zachowano
w assets/ryzen-logo.webp, a opcjonalny skrypt make_icon.ps1 odtwarza ICO
za pomocą ImageMagick. Nie wymaga go zwykły build.ps1.
Nie zmieniono telemetrii, ustawień ani mechanizmu zapisu SMU.

## 0.7.0 — rozróżnienie zapisu i odczytu kontrolnego

Nieudane ioctl_update_pm_table nie dowodzi odrzucenia limitu. Moduł
PawnIO transferuje tabelę PM do DRAM osobnym żądaniem i może zwrócić
błąd także po wysłaniu settera. Wersje 0.6.x dodatkowo pobierały kolejną
próbkę telemetrii po udanej transakcji; wyjątek z tej próbki powodował
ten sam status co błąd settera.

Teraz żądanie transferu PM jest ponawiane maksymalnie trzy razy
(po pierwszej próbie), z przerwami 100/200/300 ms, tylko dla wybranych
kodów Win32 (1359, 170, 1237). Nie czytamy starej kopii DRAM jako nowej
próbki ani nie ponawiamy żadnego settera. W razie innych błędów lub
wyczerpania prób odczyt kończy się wyjątkiem. Wszystkie istniejące
warunki zapisu, kopie i weryfikacja poszczególnych zmian bez zmian.

GUI pamięta niezależnie zatwierdzony cel, nie bieżące pola edycji.
Jeżeli transakcja przeszła weryfikację, ale końcowa telemetria była
niedostępna, pasek stanu rozróżnia te dwa wyniki. Po niepewnym wyniku
kolejny udany, świeży odczyt porównuje wszystkie trzy limity (a przy
operacji zaawansowanej także temperaturę, boost, scalar i 16 offsetów
CO). Zgodność potwierdza odczyt docelowego stanu, nie przyczynę jego
ustawienia. Brak danych nie jest sukcesem; rozbieżność jest oznaczona
oddzielnie. Nie przywrócono modalnego okna błędu. Nie próbujemy automatycznie
dokończyć częściowej transakcji. Monitorowanie w tle nadal wstrzymane.

Testy przenośne: chwilowy i trwały Win32 1359, limit prób, brak ponawiania
przy odmowie dostępu, dopasowanie i rozbieżność pełnego celu, brak
getterów zaawansowanych — PASS. Testy nie symulują sterownika na poziomie
IOCTL ani nie potwierdzają działania na fizycznym procesorze.

## 0.7.1 — konfiguracja przenośna i autostart

GUI zapisuje ZenCore-Test.ini obok działającego ZenCore-GUI.exe, bez
zależności od bieżącego katalogu roboczego. Przy pierwszym uruchomieniu,
jeśli lokalny INI jeszcze nie istnieje, kopiowana jest poprzednia
konfiguracja z %LOCALAPPDATA%/ZenCore-Test (bez usuwania źródła i bez
nadpisywania nowszego pliku). Jeśli nie ma poprzedniego pliku, tworzony
jest nowy z ustawieniami domyślnymi. Brak zapisu w katalogu aplikacji
nie powoduje cichego powrotu do LocalAppData: ustawienia i zapis własnych
profili mogą być niedostępne, a pasek stanu pokazuje błąd. Kopie sprzętowe
pozostają w dotychczasowym osobnym katalogu LocalAppData/ZenCore-Test;
nie przesuwamy istniejących kopii i nie uzależniamy ich od zapisu INI.

Nowe pola w dole okna (PL/EN; skalowane tak jak reszta):
- Uruchom z systemem: wpis ZenCore-Test w HKCU/Software/Microsoft/Windows/
  CurrentVersion/Run, utworzony wyłącznie po zaznaczeniu przez użytkownika.
  Uruchamia GUI z argumentem --startup po zalogowaniu. Odznaczenie usuwa
  wpis należący do aktualnej ścieżki EXE. Nie odtwarzamy automatycznie
  wpisu rejestru z przeniesionego INI; checkbox odzwierciedla rejestr.
- Start zminimalizowany: zapisuje StartMinimized w INI, dotyczy autostartu
  (także ręcznego wywołania z --startup). Z aktywnym Minimalizuj do tray
  aplikacja startuje bez pokazywania okna, w zasobniku. Bez tej opcji lub
  w razie niedostępności tray startuje zminimalizowana na pasku zadań.
  Zwykłe uruchomienie ręczne pozostaje normalne.
- Obie opcje domyślnie wyłączone. StartWithWindows w INI jest informacją
  o rejestracji, a nie mechanizmem automatycznego odtwarzania wpisu.
  Po przeniesieniu EXE ponownie zaznacz autostart w nowej lokalizacji.

Dodano blokadę drugiej instancji w sesji Windows. Ręczne uruchomienie
drugiej kopii odsyła do istniejącego okna (również z tray), a drugie
wywołanie --startup nie otwiera okna. Nie zmieniono uprawnień sterownika;
autostart z HKCU działa z uprawnieniami bieżącego użytkownika, nie
podnosi ich bez UAC. Jeśli PawnIO wymaga administratora, automatyczny
start nie gwarantuje dostępu do telemetrii. Startuje tylko aplikacja:
nie stosujemy PBO/CO, nie zapisujemy ustawień procesora i nie wznawiamy
odczytów, gdy okno jest nieaktywne, ukryte lub zminimalizowane.
Testy przenośne wyboru trybu startu i konstrukcji polecenia: PASS.
Rejestr, migracja INI, autostart oraz okno Win32 wymagają testu na Windows.
Dokumentacja Run: https://learn.microsoft.com/windows/win32/setupapi/run-and-runonce-registry-keys

## 0.7.2 — zasoby ikony EXE

Ikona Ryzen/AMD (ta sama co od 0.6.9) jest wspólnym zasobem GUI, tray
oraz obu EXE. Identyfikator 5000 pozostaje bez zmian. CMake śledzi zmiany
ICO i umieszcza SHA-256 w generowanym RC, aby wymusić jego ponowną
kompilację także w istniejącym katalogu build.

Test icon-resources mapuje oba pliki PE wyłącznie jako dane, sprawdza,
czy zawierają dokładnie jedną grupę ikon o ID 5000, i porównuje każdą
osadzoną reprezentację z ICO. Nie uruchamia aplikacji ani sterownika.
build.ps1 po testach wykonuje tę kontrolę również z opcją --notify,
która powiadamia Eksplorator o zmianie obu plików EXE (SHCNE_UPDATEITEM).
Nie usuwa systemowej pamięci podręcznej ikon ani nie restartuje Explorera.
Jeżeli stara ikona pozostaje tylko w skrócie przypiętym do paska,
odepnij go i przypnij aktualny ZenCore-GUI.exe ponownie. W razie potrzeby
odśwież folder klawiszem F5. Powiadomienie nie gwarantuje odświeżenia
wszystkich wcześniej zapisanych ikon skrótów.

Bez zmian w telemetrii, ustawieniach procesora, INI i autostarcie.

## 0.7.3 — start zminimalizowany również przy ręcznym uruchomieniu

Opcja Start zminimalizowany (UI/StartMinimized=1 w przenośnym INI)
obowiązuje przy każdym uruchomieniu nowej instancji: z systemem, ręcznie
z EXE oraz ze skrótu. Przy włączonym Minimalizuj do tray startuje bez
wyświetlania okna; przy wyłączonym tray lub nieudanej rejestracji ikony
startuje zminimalizowana na pasku zadań. Jeżeli pierwsze ShowWindow
zostało nadpisane przez STARTUPINFO procesu uruchamiającego, aplikacja
ponownie wymusza minimalizację. Wyłączenie Start zminimalizowany
przywraca dotychczasowe zachowanie. Ręczne otwarcie EXE przy już
działającej instancji nadal przywraca istniejące okno — nie uruchamia
drugiej instancji. Autostart pozostaje niezależną opcją.

Testy logiki wszystkich czterech kombinacji StartMinimized/Tray —
PASS. Test integracyjny okna i tray wymagany pod Windows.
Bez zmian w sprzętowych ustawieniach procesora, telemetrii,
lokalizacji INI i ikonie.

## 0.7.4 — krótkie potwierdzenie limitów PBO

Dialog Tak/Nie pokazuje PPT, TDC i EDC w osobnych wierszach (aktywny
→ nowy). Usunięto z potwierdzenia pełną ścieżkę kopii; kopia nadal
powstaje przed zapisem i jej ścieżka pozostaje w informacji po
potwierdzonym zapisie. Ostrzeżenia o niestabilności, trybie
eksperymentalnym i niegwarantowanej możliwości powrotu do wcześniejszych
limitów pozostają, ale w krótszej postaci. Domyślna odpowiedź to Nie.
Nie zmieniono logiki zapisu, walidacji, tworzenia kopii ani SMU.

## 0.8.0 — kompaktowy interfejs

- Dwa stale widoczne przełączniki: Limity i monitoring oraz Zaawansowane.
  Aktywna karta używa akcentu wybranego motywu.
- Obszar klienta 516 × 488 jednostek logicznych (wcześniej 540 × 526),
  około 11% mniej powierzchni. Zachowano wszystkie opcje skalowania,
  czcionkę Segoe UI oraz osiem motywów.
- Curve Optimizer: osobne wiersze CCD0 (sloty SMU 0–7) i CCD1 (8–15).
  Są to identyfikatory zgodne z polami CCD/core istniejącej komendy SMU;
  nie oznaczają przypisania do domen pamięci podręcznej Windows.
- Czytelne, osobne nagłówki aktywny/nowy dla Tctl, Boost i Scalar, krótsze
  etykiety, wspólny panel profili oraz ustawień. Wypełnij CO nadal
  zmienia wyłącznie wszystkie 16 pól docelowych.
- Uproszczono również potwierdzenie zaawansowanego zapisu, zachowując
  listę zmienianych wartości, ostrzeżenie i domyślną odpowiedź Nie.
  Kopia nadal powstaje przed zapisem, a jej ścieżka pozostaje w informacji
  o potwierdzonym zapisie.

Bez zmian w adresowaniu i komendach SMU, walidacji, profilu INI, kopiach
zapasowych, autostarcie i zasadzie braku odświeżania w tle.
Testy przenośne, w tym 16 pól CO, zgodność wierszy z kodowaniem SMU i
odstępy przy wszystkich skalach: PASS. Widok natywny i renderowanie
fontów wymagają sprawdzenia pod Windows.

## 0.8.1 — automatyczny profil startowy

Nowa niezależna lista "Zastosuj profil przy starcie" (domyślnie
Wyłączony). Wybór Profil 1–3, ECO 65 lub ECO 105 zapisuje w lokalnym
ZenCore-Test.ini klucz UI/StartupProfile (0 = wyłączony, 1–3 = slot
użytkownika, 4–5 = ECO 65/105). Zmiana listy jedynie zapisuje konfigurację,
nie uruchamia setterów. Pustego lub wadliwego profilu nie można wybrać.
Po uruchomieniu nowej instancji aplikacja wykonuje jedną operację,
również przy ręcznym uruchomieniu i starcie w tray. Przełączenie
widoku, przywrócenie okna lub uruchomienie drugiej instancji nie
powtarzają operacji. Po wykonaniu nie pokazuje okien potwierdzenia ani
sukcesu/błędu i nie przywraca okna z tray; wynik jest w pasku stanu.

Wbudowane ECO 65/105 obejmują PPT/TDC/EDC i Tctl/Boost/Scalar,
z zachowaniem bieżących CO. Własny pełny profil obejmuje wszystkie
zapisane pola, a stary format tylko limity PBO. ECO 170/Disabled oraz
własne profile z limitami poza normalnym zakresem są dostępne wyłącznie
w ręcznym trybie, z dotychczasowym potwierdzeniem. Automatyczny zapis
wymaga znanych fused i zgodności z polityką aplikacji, pełnych danych
getterów dla żądanych ustawień, dokładnego CPU/topologii i firmware.
Przed pierwszym setterem powstaje jedna kopia ZenCore-startup-*.txt
w dotychczasowym katalogu kopii (pełna przy profilu zaawansowanym);
nie ma kopii ani setterów, gdy stan już odpowiada profilowi. Wszystkie
etapy wykonywane są pod jednym mutexem Access_PCI, każdy setter jest
weryfikowany odczytem; błąd kończy transakcję bez automatycznych prób
ponownego zapisu lub rollbacku. Po częściowej zmianie stan sprzętu
może się różnić od profilu i wymaga sprawdzenia. Automatyczna telemetria
w tle pozostaje wyłączona (wyjątek: jednorazowy odczyt wymagany do
zastosowania i weryfikacji profilu).
Autostart w HKCU nadal nie podnosi uprawnień, a brak dostępu do PawnIO
powoduje przerwanie operacji. Nie zostają zmienione ustawienia BIOS.

Testy przenośne wyboru, walidacji oraz symulowanej transakcji z backupem,
bez zmian, z błędem backupu, brakiem readbacku lub nieoczekiwaną zmianą:
PASS. Test rzeczywisty z PawnIO/Windows wymagany.

## 0.8.2 — profil Domyślny (Fused)

Preset Disabled (1000/1000/1000) zastąpiono dynamicznym profilem
Domyślny / Default. W widoku ręcznym wybór przenosi do pól Nowy
aktualnie odczytane limity Fused PPT/TDC/EDC; zapis nadal wymaga
Zastosuj. W profilu startowym (UI/StartupProfile=6) limity są odczytywane
od nowa przed transakcją, pod mutexem Access_PCI, nie z zapisanych
liczb. Dla oznaczonego w testach zestawu 200000/160000/225000 mW/mA
wynik to 200 W / 160 A / 225 A. Inne prawidłowe wartości są dynamiczne.

Domyślny odnosi się do trzech limitów PBO, nie do pełnego resetu BIOS:
Tctl, Boost, Scalar i CO nie są modyfikowane. Brak któregokolwiek
Fused, wartość ułamkowa lub poza zwykłym zakresem aplikacji blokuje
wybór/zapis, bez zgadywania. Usunięto możliwość zapisu starej
eksperymentalnej kombinacji 1000/1000/1000, również z własnego profilu,
ale zachowano obsługę odczytu i zejścia z tej wartości do zwykłych
limitów. ECO 170 nadal jest dozwolony wyłącznie ręcznie.

Zachowano numerację poprzednich profili startowych (0–5).
W angielskim interfejsie pozycja wyłączająca autoprofil nazywa się Off,
aby odróżnić ją od usuniętego presetu Disabled. Kopia, walidacja i
readback pozostają bez zmian. Testy przenośne dynamicznych Fused,
wyboru ręcznego i startowego oraz blokady starego presetu: PASS.
Test na Windows i fizycznym SMU wymagany.


## 0.8.3 — bez zapisu plików TXT

Usunięto tworzenie kopii ZenCore-limits-*.txt, ZenCore-full-*.txt i
ZenCore-startup-*.txt z ręcznych i automatycznych transakcji GUI oraz
CLI. Usunięto opcję CLI --backup i ścieżkę pliku z komunikatu sukcesu.
Program nie tworzy już katalogu w LocalAppData; nadal może odczytać
stary INI w celu migracji. CLI --restore nadal
wczytują istniejące pliki bez ich zmiany. Zapis konfiguracji/profili
w lokalnym ZenCore-Test.ini i opcjonalny eksport telemetrii --csv
pozostają dostępne. Nie usuwamy dotychczasowych plików użytkownika.

Stan początkowy transakcji pozostaje wyłącznie w pamięci. Walidacja,
potwierdzenie ręcznych zmian, blokada sprzętowa, readback i przerwanie
po błędzie pozostają bez zmian. Nie ma automatycznej trwałej kopii,
z której można przywrócić poprzednie wartości po zakończeniu programu.
Testy przenośne, w tym brak ponawiania setterów i odrzucanie zmienionego
stanu przed zapisem: PASS. Kompilacja i test sprzętowy na Windows
wymagane.

## Odczyt w tle

Odczyt działa także w tle i po zminimalizowaniu na pasek zadań. Zatrzymuje się
w tray oraz przy otwartym oknie dialogowym. Ten zapis zastępuje wcześniejsze
uwagi o wstrzymywaniu odczytu w tle.

## Tylko wersja okienkowa

Program konsolowy ZenCore-Test.exe nie jest już budowany. Powstaje wyłącznie
ZenCore-GUI.exe. Wcześniejsze przykłady poleceń CLI są nieaktualne.
