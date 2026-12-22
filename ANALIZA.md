# Analiza ZenStates-Core i decyzje portu (22.12.2026)

## Materiał źródłowy
Pobrano całe repozytorium ZenStates-Core (246 śledzonych plików, 221 C#),
master, commit **66af5ae4871a478e492cef1f65db83c0ce2c41f6**, 2026-12-20, "Fix build".
Przejrzano strukturę całego projektu i szczegółowo ścieżki CPUID, konfiguracji Granite Ridge,
telemetrii SMN, SMU, PM i SVI3 oraz warstwy PawnIO. Nie jest to audyt każdej linii wszystkich 221
plików: sterowanie, SuperIO, pamięć i APOB przeanalizowano na poziomie zakresu/modułów.
Upstream: https://github.com/irusanov/ZenStates-Core/tree/66af5ae4871a478e492cef1f65db83c0ce2c41f6
Moduły: https://github.com/namazso/PawnIO.Modules/tree/52a7e536dff3e53c96917a28caac5e0fa6510696 (tag 0.2.11).

## Architektura i selekcja
| Ścieżka w upstream | Rola | Port |
|---|---|---|
| Cpu.cs / OHWM/Opcode.cs | CPUID, topologia, temperatury, inicjalizacja | ograniczony CPUID i odczyty THM; topologia Windows |
| Hardware/SMU.cs, Hardware/Smu/Settings i Mailboxes | mapy generacji, mailbox RSMU/MP1/HSMP i komendy sterujące | analiza, nie portujemy dowolnego mailbox |
| Hardware/Smu/Commands | komendy odczytu i zapisu SMU | nie przeniesione |
| PawnIo/PawnIo.cs | uchwyt sterownika, ładowanie modułu, protokół IOCTL | natywny C++ RAII |
| PawnIo/AmdFamily17.cs | odczyt/zapis MSR; SMN | tylko trzy temperatury i dwa MSR energii |
| PawnIo/RyzenSmu.cs | codename, wersja, rozwiązanie/transfer/odczyt PM, rejestry i komendy | wybrane stałe funkcje telemetryczne |
| Hardware/PowerTable.cs | wersjonowane layouty i dekodowanie float | 2 dokładne wersje dla dual CCD |
| Hardware/Svi3Hardware.cs | szyny, VID, napięcie, prąd, moc z V×I | odczyt wybranych szyn PM |
| Hardware/Mutexes.cs, MutexLock | współdzielone blokady PCI/ISA/SMBus | tylko Global Access_PCI, 5 s i fail closed |
| Hardware/DRAM, Dictionaries, APOB/AOD | konfiguracja RAM, SPD, firmware i fizyczne mapowanie | bez portu |
| Bclk, Mmio, ACPI, WMI, SystemInfo, Motherboard, Drivers | telemetryka platformy, InpOut/SMBus, BIOS, płyta | bez portu |
| Common, Mock, CoreOptions/CoreStatus | infrastruktura, testowe raporty, inicjalizacja, błędy | osobny, niewielki zestaw C++ |

## Granite Ridge
Cpu.GetCodeName przypisuje GraniteRidge dla family 0x1A/model 0x44.
CPU lookup w SMU.GetMaintainedSettings wybiera Zen5Settings (dziedziczy Zen4Settings,
zmienia lokalizację polecenia HSMP). Cpu.GetTopologyFuses wskazuje topologię
chipletową z 1 CCX / 8 miejscami na rdzenie w CCD, osobnymi fuse dla Zen5.
Nie odczytujemy fuse ani APOB w tej wersji: Windows rozpoznaje wspólne L3, a 96 MiB oznacza grupę
z dodatkowym V-Cache w 9950X3D. Nie jest to dowód na konkretny numer fizycznego CCD.
Dodatkowo sam moduł RyzenSMU 0.2.11 identyfikuje GraniteRidge jako wartość enum 17.
Samo CPUID 1Ah nie wystarczy do bezpiecznego wyboru mapy.

## PawnIO i SMU
PawnIo.cs otwiera urządzenie, ładuje podpisany moduł binarny i wywołuje funkcję nazwaną
w 32-bajtowym polu, z argumentami i wynikami w komórkach 64-bitowych.
Zastosowano te same dwa IOCTL i zgodny rozmiar odpowiedzi. Każdy zwracany wynik jest
weryfikowany co do liczby bajtów. Wersja modułu podpisanego: 0.2.11 według Resources/PawnIo/README.
W module AMDFamily17.p MSR energia i odczyt SMN są dozwolone. Odczyty SMN są serializowane
z aplikacjami używającymi Global Access_PCI. W module RyzenSMU.p:
- ioctl_get_code_name zwraca jedną komórkę;
- ioctl_get_smu_version zwraca jedną komórkę;
- ioctl_resolve_pm_table zwraca wersję oraz bazę, którą zachowuje moduł;
- ioctl_update_pm_table wywołuje transfer PM do DRAM;
- ioctl_read_pm_table odczytuje tabelę jako QWORD, maksymalnie stronę.
Transfer i odczyt pod jedną blokadą. Błąd transferu wyklucza zwrócenie poprzedniego
obrazu jako aktualnego. Nie wysyłamy własnych komend RSMU, MP1, HSMP.
Nie próbujemy obchodzić ograniczeń modułu, używać WinRing0 ani odczytywać dowolnej pamięci.

## Temperatury
Z Cpu.GetCpuTemperature, GetSingleCcdTemperature i Common/Constants.cs:
- Tctl: SMN 0x59800: bity [31:21] razy 0,125 °C, ewentualnie minus 49 °C
  wg flag zakresu i TJ_SEL. Brak offsetu modeli 1. generacji dla 9950X3D.
- CCD 0 i 1: 0x59B08 + 4*i, bit ważności 11; wartość [10:0] razy 0,125 minus 49 °C.
- 0xFFFFFFFF, niedostępność, nieprawdopodobna wartość skutkują N/A.
Nie interpretujemy Tctl jako średniej temperatur wszystkich rdzeni.

## Moc pakietu
W odróżnieniu od nieopisanych pól PPT dla Zen5 w tabeli RyzenSmu.cs,
korzystamy z MSR C0010299 (ESU [12:8]) i C001029B (licznik pakietu [31:0]).
W = delta licznika modulo 2^32 * 2^(-ESU) / rzeczywisty czas w sekundach.
Odrzucamy odstępy poniżej 50 ms/powyżej 10 s, niemożliwe zakresy, niejednoznaczne zawinięcia
dla przyjętego limitu wiarygodności 1000 W oraz zatrzymany licznik.
Referencja niezależna: https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Hardware/Cpu/Amd17Cpu.cs
i https://code.googlesource.com/linux/torvalds/linux/+/de758035702576ac0e5ac0f93e3cce77144c3bd3/drivers/hwmon/amd_energy.c
Nie utożsamiamy wyniku z limitami PPT ani mocą z gniazdka.

## Layout PM Table Granite Ridge
PowerTable.cs: 0x620205 oraz 0x621202 -> 0x994 bajtów (dual CCD).
Wersje 0x620105 i 0x621102 odpowiadają układom 1 CCD / 0x724.
0x621101 i 0x621201 są w upstream oznaczone jako niezweryfikowane.
Fallback 0x620 jest przybliżony. Żadna z tych wersji nie jest dekodowana przez test.
Dla dwóch dopuszczonych wersji:
| Pole | Offset w bajtach |
|---|---:|
| FCLK | 0x11C |
| UCLK | 0x12C |
| MCLK | 0x13C |
| VDDCR_SOC (mierzone) | 0xD8 |
| VDD_MISC (mierzone) | 0xEC |
| CLDO VDDP | 0x434 |
| CLDO VDDG IOD | 0x40C |
| CLDO VDDG CCD | 0x414 |
| SVI3 blok | 0xC0 |
Trzy szyny VDD/SOC/MISC, stride 0x14 bajtów, pola VID +0, V +4, A +8, VRM temp +0x10.
MCLK/FCLK/UCLK bez pomiaru BCLK to wartości odniesione do BCLK=100 MHz.
RyzenSmu.cs ma ogólne mapowania czujników głównie dla starszych generacji; nie należy kopiować
offsetów PPT/TDC/EDC Zen4 do Zen5 bez niezależnej walidacji.
Wersje BIOS/SMU mogą zmieniać layouty, więc brak whitelista oznacza brak PM.

## Dalsza integracja z CPU Monitor
1. Sprawdź raport sprzętowy i wersję PM na 9950X3D. Porównaj moc i temperatury osobno
   z narzędziem referencyjnym. Jeżeli wersja PM jest inna, potrzebna jest analiza jej layoutu.
2. Przenieś Pawn, funkcje odczytu, typy Value i sampler do statycznej biblioteki C++.
3. Polling w osobnym workerze, snapshot atomowo publikowany do GUI, N/A w przerwach,
   brak ponawiania w ciasnej pętli przy błędach.
4. Osobno mapuj fizyczne CCD z czujników do L3 (APOB / x2APIC topology, potwierdzenie sprzętowe).
5. Nie dodawaj zapisu ani funkcji OC.


## Uzupełnienie 0.2.0 — 22.12.2026
Pomiary użytkownika potwierdziły działanie wersji bazowej z PawnIO: 98.87.0 / 0x620205.
Nie podstawiono danych z jego PBO2 Tuner; służą wyłącznie do porównania.

### Bieżące limity PM, nie limity fabryczne SMU
W LibreHardwareMonitor Hardware/RyzenSMU.cs znaleziono mapę dla 9950X3D, PM 0x620205,
a repozytorium gnr-smu niezależnie potwierdza kilka tych indeksów.
Indeksy float (offset bajtowy = indeks * 4):
| Pole | 0x620205 | 0x621202 |
|---|---:|---:|
| PPT limit | 2 | 0 |
| PPT bieżące | 277 | 1 |
| TDC limit | 8 | 8 |
| TDC bieżące | 9 | 9 |
| EDC limit | 63 | 63 |
| EDC bieżące (LHM, hipoteza) | 51 | 51 |
| EDC alternatywny kandydat (gnr-smu) | 64 | N/A |
| Limit temperatury | 10 | 10 |
| Temp pakietu PM | 11 | 11 |

Nie ma gwarancji, że EDC index 51 lub 64 odpowiada odczytowi AMD Ryzen Master;
obie interpretacje trzeba zweryfikować. 0x620205, 16 rdzeni: d[333..348] temperatury,
d[301..316] moc lub parametr powiązany z mocą (jawnie oznaczony jako kandydat).
Nie interpretujemy niepotwierdzonych bloków efektywnej częstotliwości PM.
Źródło danych LHM:
https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Hardware/RyzenSMU.cs
Źródło niezależne, zidentyfikowane w całości:
https://github.com/Kyworn/gnr-smu/tree/def79d66d5431dfc4b6fc773f0b99fb99c8e378d
docs/architectures/granite_ridge/9950X3D.md oraz gnr_smu/profiles.py.

### Trzy gettery SMU
Zen5Settings dziedziczy Zen4Settings:
| Pole | RSMU getter | Dekodowanie |
|---|---:|---|
| Max Boost | 0x6E | uint32 MHz |
| PBO Scalar | 0x6D | IEEE754 float32 |
| CO slot 0..15 | 0xD5 | argument CCD w bitach [31:28], core [23:20], odpowiedź signed low16 |
Podstawę stanowią ZenStates-Core Hardware/Smu/Commands, Cpu.MakeCoreMask i Zen4Settings.
Kod nie wystawia dowolnej komendy: prywatny switch wybiera trzy stałe gettery,
0xD5 przyjmuje wyłącznie fizyczny slot 0..15. Parametry pozostałych komórek są zerowane.
Wszystkie gettery są uruchamiane pod Global Access_PCI, tylko dla firmware SMU 98.x i znanej
PM Table oraz zgodnego CPU. CO dodatkowo potrzebuje pełnej topologii 16 rdzeni / 2 L3.
Odczyt nie zmienia PBO, CO, napięć ani limitów. Transfer PM i mailbox wymagają operacji protokołu.
Nie występuje kod ustawiający te parametry.

### Dodatkowy sampler MSR
AMDFamily17.p dopuszcza APERF 0xC00000E8, MPERF 0xC00000E7 i MSR core energy 0xC001029A.
Opcjonalny sampler przypina tylko własny wątek do jednego LP na czas odczytu,
przywraca poprzednią affinity także po wyjątku, a przy błędzie przywrócenia zatrzymuje aplikację.
Efektywny zegar = delta APERF / (rzeczywisty czas w sekundach * 1e6) dla każdego wątku SMT,
po czym średnia dla rdzenia Windows. MPERF pomaga wykryć niespójny odczyt i reset.
Moc rdzenia = różnica licznika energii przez odstęp czasu, raz na fizyczny rdzeń Windows,
bez sumowania duplikatu SMT. Identyfikacja CCD na podstawie L3 stosowana wyłącznie dla rdzeni
odkrytych przez Windows. Brak przypisania fizycznych slotów SMU do grup L3.
Źródło niezależne: https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/Hardware/Cpu/Amd17Cpu.cs

## Uzupełnienie 0.3.0
Pierwotna zasada bez zapisu dotyczy domyślnej telemetrii. Na życzenie dodano
osobny tryb limitów. Zen5Settings dziedziczy Zen4Settings; SetSmuLimit mnoży
W/A przez 1000 i wysyła RSMU (PPT 0x56, TDC 0x57, EDC 0x58).
Odczyty fused: D9, DB, DC. Nie przeniesiono fallbacku MP1, ponieważ błąd
odpowiedzi SMB/SMU może oznaczać nieznany stan urządzenia. To nie jest oficjalne
publiczne API AMD. Test fizycznego zapisu na 9950X3D nie był możliwy.
Z wykonanego przez użytkownika testu 0.2.0 wynika, że PM[51] pokrywa się z
VDDCR_VDD voltage * current, a nie niezależnym odczytem EDC. PM[64] pozostaje
kandydatem. Poprzedni sampler PDH często zwracał N/A; zastąpiono go jednym
odczytem Windows NtQuerySystemInformation (SystemProcessorPerformanceInformation),
przy czym kernel zawiera idle. Jeden aktywny processor group; niewłaściwy
rozmiar odpowiedzi, ujemne/resetowane liczniki dają N/A.
