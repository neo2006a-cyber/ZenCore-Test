# ZenCore-Test 0.8.3 — AMD Ryzen 9 9950X3D

Okienkowy program (`ZenCore-GUI.exe`) do telemetrii, limitów PBO i Curve Optimizer.
Licencja GPL-3.0-only, informacje o źródłach w `NOTICE.md`.

## Wymagania

- Windows 11 x64 i Ryzen 9 9950X3D (SMU 98.87.0, PM 0x620205).
- Sterownik PawnIO (https://pawnio.eu). Program sprawdza go przy starcie.
- Budowanie: Visual Studio 2026 (MSVC 14.52), CMake 4.2+, `.\build.ps1`.

## Działanie

- Odczyt działa na pierwszym planie, w tle i na pasku zadań. W tray jest zatrzymany.
- „Przywróć domyślne” cofa niezastosowane zmiany w polach „Nowy”.
- Zakresy programu są sprawdzane dla zmienianych wartości.
- Profil startowy przyjmuje tylko wartości w zakresach programu.
- Ustawienia i profile są w `ZenCore-Test.ini` obok programu.

Zmiana limitów i ustawień zaawansowanych niesie ryzyko niestabilności.

`HISTORIA.md` to dawne notatki. Mogą opisywać funkcje, których już nie ma.
