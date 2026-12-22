# Licencje i pochodzenie

Kod ZenCore-Test (src, tests, CMakeLists.txt, build.ps1) licencjonowany GPL-3.0-only.
Pełna treść: LICENSE. Port jest modyfikacją/implementacją wybranych rozwiązań
ZenStates-Core; nie jest oficjalnym projektem autora upstream.

- ZenStates-Core — Ivan Rusanov (irusanov) i współtwórcy, GPL-3.0.
  https://github.com/irusanov/ZenStates-Core/tree/66af5ae4871a478e492cef1f65db83c0ce2c41f6
  Szczególnie Cpu.cs, Common/Constants.cs, PawnIo/PawnIo.cs, PawnIo/RyzenSmu.cs,
  PawnIo/AmdFamily17.cs, Hardware/PowerTable.cs, Hardware/Mutexes.cs, Hardware/Svi3Hardware.cs.
- PawnIo.cs w upstream wskazuje LibreHardwareMonitor jako źródło swojej adaptacji:
  https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/master/LibreHardwareMonitorLib/PawnIo/PawnIo.cs
- PawnIO Modules — namazso i współtwórcy, LGPL-2.1-or-later.
  Niezmienione pliki AMDFamily17.bin i RyzenSMU.bin pochodzą z osadzonych zasobów podanego
  commitu ZenStates-Core (upstream wskazuje oficjalny release 0.2.11).
  W third_party/pawnio znajduje się LGPL, README upstream i archiwum kompletnego
  źródła repozytorium modułów z tagu 0.2.11 (commit 52a7e536dff3e53c96917a28caac5e0fa6510696),
  w tym skrypt CI kompilacji, nagłówki i compiler RPM dostarczone upstream.
  https://github.com/namazso/PawnIO.Modules/releases/tag/0.2.11
  Kod źródłowy i możliwość ponownej kompilacji aplikacji z odpowiednio podpisaną wersją
  modułów są dołączone; własnoręcznie skompilowane moduły nie mają podpisu wydawcy PawnIO.
  Sam sterownik PawnIO NIE jest redystrybuowany.

SHA-256 modułów (z zasobów ZenStates-Core):
AMDFamily17.bin: dae74615761b78bdf064dfb3e136252ddcc6fc727d88f14738d0e5800d427a91
RyzenSMU.bin: 301d9ca397108e09f31bfbd5ac4c9bb4f352a5de68532c32db3ba7ddcde93450

Nie dołączono binarnego EXE; budowa ze źródeł. Przy dalszej dystrybucji wersji pochodnej
należy zachować informacje licencyjne i udostępnić właściwe źródła zgodnie z GPL/LGPL.


## Źródła mapy telemetrycznej 0.2.0
- LibreHardwareMonitor: Hardware/RyzenSMU.cs oraz Hardware/Cpu/Amd17Cpu.cs — użyto
  informacji o indeksach/znaczeniu PM i wzoru APERF, nie przeniesiono kodu C#.
  https://github.com/LibreHardwareMonitor/LibreHardwareMonitor
- gnr-smu (MIT, Copyright 2026 Zorko; szczególnie Thomas Pöchtrager i współtwórcy):
  https://github.com/Kyworn/gnr-smu/tree/def79d66d5431dfc4b6fc773f0b99fb99c8e378d
  Wykorzystano informacje o 0x620205, odczycie CO, temperaturach slotów i kandydacie EDC.
  Treść MIT dołączona w LICENSE-gnr-smu.txt.

## Sterowanie 0.3.0
Port trzech setterów i odczytów fused RSMU z ZenStates-Core
`Hardware/Smu/Settings/Zen4Settings.cs`, `Zen5Settings.cs` i
`Hardware/Smu/Commands/SetSmuLimit.cs` (ten sam commit). Własne ograniczenia,
tryb podglądu, kopia i weryfikacja PM; brak automatycznego fallbacku MP1.

## 0.4.0
Nowy niezależny interfejs Win32 (src/gui.cpp), wspólna warstwa Windows
(src/platform.hpp) oraz współdzielona zweryfikowana transakcja limitów.
Całość kodu własnego GPL-3.0-only.

## 0.5.0
Dodatkowe komendy RSMU i kodowanie CO oparte na ZenStates-Core (ten sam
commit): Zen4Settings.cs, Zen5Settings.cs, SetPsmMarginSingleCore.cs,
SetTctlMax.cs, SetBoostLimitAllCore.cs, SetPBOScalar.cs, GetFusedTempLimit.cs
i Utils.MakePsmMarginArg. Natywny interfejs, walidacja i kopie GPL-3.0-only.

## 0.6.0
Dane ośmiu palet kolorystycznych i wartości ramek są zaczerpnięte z
projektu użytkownika SendToNAS_Fix4_CompactTabs.zip (main.cpp).
Nowa implementacja skalowania, przyciągania i rysowania GUI w ZenCore-Test.

The former original ZenCore icon was distributed under GPL-3.0-only.
As of 0.6.9, assets/ryzen-logo.webp is the image supplied by the user;
assets/zencore.ico is its format conversion. AMD and Ryzen are trademarks
of Advanced Micro Devices, Inc. The logo is not relicensed under GPL-3.0.
The application is independent and is not an official AMD product.
The optional conversion script is GPL-3.0-only.
