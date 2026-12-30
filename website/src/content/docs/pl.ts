import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const pl: Docs = {
  title: "Dokumentacja", description: "Jak zainstalować, aktualizować i grać w Sonic 4 Episode I Recompiled: sterowanie, funkcje online i odpowiedzi na częste pytania.",
  lead: "Co trzeba wiedzieć, żeby grać. Głębsze dokumenty techniczne są w repozytorium.",
  guides: [
    { slug: "install", title: "Instalacja i pierwsze uruchomienie", description: "Od pobrania do pierwszego aktu, na każdej platformie.", body: `
## Zanim zaczniesz

Potrzebujesz własnej legalnej kopii europejskiego wydania *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): pliku \`.pkg\` z PSN i jego licencji \`.rap\`. Żadne inne wydanie nie zadziała.

[Pobierz pakiet dla swojego systemu](/download), a potem przejdź do jego części poniżej.

## Windows

1. Uruchom instalator. Instaluje grę tylko dla twojego użytkownika. Przenośny ZIP wystarczy rozpakować do folderu.
2. Otwórz **Sonic 4 Recompiled** z menu Start albo \`Sonic4RecompLauncher.exe\` w folderze.
3. Jeśli Windows zgłosi brak pliku DLL, zainstaluj [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** nadaj prawo wykonywania poleceniem \`chmod +x\` i otwórz.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. W Fedorze użyj tego pakietu: zawiera SPIRV-Cross, którego system nie ma.
- **Przenośna wersja:** rozpakuj \`tar.gz\` i uruchom \`Sonic4RecompLauncher\`.

## Android

Otwórz APK na urządzeniu i zezwól na instalację, gdy Android o to zapyta. Nowsze wersje instaluje się na starszej.

## Nintendo Switch

To jest homebrew. Twoja konsola musi już go uruchamiać; ten projekt tego nie opisuje.

1. Skopiuj folder \`switch\` z ZIP-a do głównego katalogu karty SD.
2. Skopiuj swoje pliki \`.pkg\` i \`.rap\` do dowolnego folderu na karcie.
3. Przytrzymaj **R** podczas otwierania dowolnej zainstalowanej gry, aby wejść do Homebrew Menu z pełną pamięcią. Album daje jej za mało.
4. Otwórz **Sonic 4 Launcher**.

## Import gry

1. W launcherze wybierz ZIP z plikami PKG i RAP albo oba pliki po kolei.
2. Podczas pierwszego importu bądź online. Launcher pobiera publiczne pliki projektu RPCS3, potrzebne do odczytania pakietu. Kolejne importy działają bez połączenia.
3. Gdy skończy, naciśnij **Graj**.

W systemach Windows, Linux i Android launcher może potem zmierzyć twoje urządzenie i dobrać grafikę.

## Gdzie są twoje dane

| System | Folder |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | prywatna pamięć aplikacji |
| Switch | \`/switch/Sonic4Recompiled/game\` |

W systemach Windows i Linux odinstalowanie programu zostawia ten folder. Na Androidzie odinstalowanie aplikacji usuwa jej dane.` },
    { slug: "update", title: "Aktualizacja", description: "Aktualizuj z launchera albo ręcznie, bez utraty zapisów.", body: `
Launcher szuka nowych wydań na GitHubie, pobiera pakiet w używanym przez ciebie formacie i sprawdza go przed instalacją. Ustawienia, zapisy i zaimportowana gra nie są częścią pakietu, więc zostają.

## Według formatu

| Format | Co się dzieje |
|---|---|
| Instalator Windows | Launcher zamyka się i uruchamia nowy instalator. |
| ZIP dla Windows, tar.gz dla Linuksa | Pliki są podmieniane, a launcher otwiera się ponownie. |
| AppImage | Plik jest podmieniany. |
| .deb i .rpm | System prosi o autoryzację. |
| Android | Android prosi o potwierdzenie nowego APK. |
| Switch | Pliki są podmieniane. Otwórz launcher ponownie. |

## Aktualizacja z 1.0.0

ZIP dla Windows, tar.gz dla Linuksa i wersja 1.0.0 na Switcha nie potrafią zaktualizować się same. Zrób to raz ręcznie: rozpakuj nowy pakiet albo skopiuj nowy folder \`switch\` na stary.

## Wydania wstępne

Launcher proponuje tylko stabilne wersje. Eksperymentalne można włączyć w jego Ustawieniach.

## Z RecompLauncherem

Gdy gra jest uruchamiana z RecompLaunchera, aktualizacje przychodzą stamtąd.` },
    { slug: "controls", title: "Sterowanie i ruchy", description: "Klawiatura, kontrolery, dotyk, Drop Dash i Peel Out.", body: `
## Ruchy

Nazwy pochodzą z kontrolera PlayStation 3. Gra pokazuje ikony kontrolera, który trzymasz.

| Ruch | Polecenie |
|---|---|
| Skok | Krzyżyk lub Kółko |
| Atak samonaprowadzający | skocz, potem znów Krzyżyk |
| Spin Dash | przytrzymaj Dół i naciśnij Krzyżyk, potem puść Dół |
| Drop Dash | skocz i trzymaj Kwadrat, aż Sonic wyląduje |
| Peel Out | przytrzymaj Górę i naciśnij Krzyżyk, potem puść Górę |
| Super Sonic | Trójkąt w powietrzu, z siedmioma szmaragdami i 50 pierścieniami |

Na kontrolerze Xbox Krzyżyk to A, a Kwadrat to X.

## Klawiatura

| Klawisz | Przycisk |
|---|---|
| Strzałki | Krzyżak kierunkowy |
| Z | Krzyżyk |
| X | Kółko |
| A | Kwadrat |
| S | Trójkąt |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | szybkie menu |

## Drop Dash i Peel Out

Oba są domyślnie włączone i żadnego nie było w oryginalnej grze. Na stronie Rozgrywka w launcherze wyłącza je **Oryginalna gra**. Te same opcje są w grze, w menu Pomoc i opcje, *Recomp Options*. Drop Dash może też używać Krzyżyka.

Wyniki uzyskane z którymkolwiek z nich nie trafiają do rankingów online.

## Sterowanie ruchem

Etap Specjalny ma sterowanie ruchem z oryginału: przechylaj, by obracać labirynt, szybko unieś, by skoczyć. Domyślnie jest wyłączone. Włącz je w grze: Pomoc i opcje, Ustawienia, *Sterowanie w Etapie Specjalnym*.

Korzysta z Joy-Conów i Pro Controllera na Switchu, z czujników telefonu lub kontrolera na Androidzie oraz z kontrolerów z czujnikami w systemach Windows i Linux. Jak dotąd sprawdzono je ręcznie tylko na Switchu z przypiętymi Joy-Conami i na telefonie.

## Szybkie menu

Otwiera się podczas gry, zatrzymuje poziom i zawiera panel wydajności oraz powrót do launchera.

| System | Jak otworzyć |
|---|---|
| Windows, Linux | Esc albo Start i Select razem |
| Android | MENU na ekranie, Wstecz albo Start i Select razem |
| Switch | + i − razem albo MENU na ekranie |

## Ustawienia

Przypisanie przycisków, martwa strefa, czułość i wibracje są w launcherze. Android i Switch mają też przyciski dotykowe z edytorem położenia i rozmiaru.` },
    { slug: "online", title: "Konto i online", description: "Co daje konto, kto co widzi i jak powstają rankingi.", body: `
Konto jest opcjonalne. Bez niego lub bez połączenia gra działa jak zwykle. Serwer należy do tego projektu. To nie jest PSN i nie używa kont PSN.

## Co daje

- Postępy na wszystkich twoich urządzeniach. Gdy dwa zapisy się różnią, wybierasz ty, a kopia drugiego zostaje.
- Twoje osiągnięcia w jednym miejscu.
- Własne menu rankingów gry.
- Recenzje i komentarze, w launcherze i [na tej stronie](/community).
- Znajomi, na tej stronie, w launcherze i w grze.

## Utwórz konto

[Utwórz je tutaj](/register) albo w launcherze. To to samo konto. Potem potwierdź e-mail kodem, który wyślemy: jest potrzebny do zaproszeń do znajomych, recenzji, komentarzy i wyników w rankingu.

## Więcej niż jeden gracz

W systemach Windows, Linux i Android urządzenie może przechowywać kilka kont, każde z własnym zapisem i osiągnięciami. Na Switchu każdy użytkownik konsoli ma własne.

## Znajomi

Gracz zostaje twoim znajomym po przyjęciu zaproszenia. Potrzebujesz jego dokładnej nazwy użytkownika. Znajomi mogą widzieć, że jesteś online, w którym jesteś akcie, od jak dawna i kiedy ostatnio grałeś lub grałaś. Każdą z tych informacji, albo wszystkie, możesz wyłączyć na [swoim koncie](/account#friends).

## Rankingi

- Wyniki są wysyłane, gdy grasz zalogowany. Te uzyskane offline czekają na urządzeniu.
- Wyniki uzyskane z włączonym Drop Dash lub Peel Out nie trafiają do rankingu.
- Pochodzą z urządzenia każdego gracza, więc nie da się ich w pełni udowodnić. Nietypowe czekają na moderatora.

## Co jest wysyłane

To, co widzisz w profilu, zapis przy włączonej synchronizacji i twoje wyniki. Pliki gry, licencje i klucze nigdy nie są wysyłane. Zobacz [prywatność](/privacy).` },
    { slug: "troubleshooting", title: "Rozwiązywanie problemów", description: "Znane problemy i co z nimi zrobić.", body: `
## Import się nie udaje

- Pliki muszą pochodzić z wydania europejskiego, \`NPEB00153\`, a \`.rap\` musi pasować do tego \`.pkg\`.
- Pierwszy import wymaga połączenia z internetem.

## Windows zgłasza brak pliku DLL

Zainstaluj [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Gra nie uruchamia się na Linuksie

Uruchom \`check-deps.sh\` w folderze z \`tar.gz\`. Pokaże, czego brakuje. W Fedorze użyj \`.rpm\`.

## Czarny ekran na Androidzie

Wersje starsze niż 1.1.0 mogą na niektórych telefonach pokazywać czarny ekran; zauważono to na nowym układzie graficznym Adreno. Wersja 1.1.0 to naprawia.

## Gra działa wolno

- Uruchom ponownie automatyczną grafikę w launcherze albo wybierz niższą rozdzielczość.
- Tańsze telefony nie osiągają 60 FPS. Szybkość gry nie zmienia się wraz z liczbą klatek.

## Wersja na Switcha zamyka się albo nie otwiera

Otwórz Homebrew Menu, przytrzymując **R** podczas uruchamiania gry, a nie z Albumu. Sprawdzono tylko pierwszy model (V1).

## "Aktualizacja nie powiodła się"

ZIP dla Windows, tar.gz dla Linuksa i wersja 1.0.0 na Switcha wymagają [jednej ręcznej aktualizacji](/docs/update).

## Android odrzuca nową wersję

Nowy APK musi mieć ten sam podpis co zainstalowany. Używaj tylko plików z [wydań tego projektu](/download).

## Nadal nie działa?

[Zgłoś problem](${REPO_URL}/issues), podając urządzenie, wersję i co zostało zrobione. Nie dołączaj plików gry ani kluczy. Możesz też zapytać na [Discordzie](${DISCORD_URL}).` },
    { slug: "faq", title: "Częste pytania", description: "Krótkie odpowiedzi o grze, plikach i projekcie.", body: `
## Czy to emulator?

Nie. Kod gry został wcześniej przetłumaczony na C i C++ i skompilowany dla każdego systemu. Podczas gry nic nie jest tłumaczone.

## Czy zawiera grę?

Nie. Potrzebujesz własnej legalnej kopii: plików \`.pkg\` i \`.rap\` z wydania europejskiego.

## Czy jest darmowe?

Tak. Kod projektu jest otwarty, na licencji MIT.

## Czy to oficjalne?

Nie. To projekt fanowski, niezwiązany z firmami SEGA, Sonic Team ani Sony.

## Jakie są języki?

Szesnaście, w launcherze i w grze. Tłumaczeń, których nie było w oryginale, nie sprawdzili rodzimi użytkownicy języka.

## Czy potrzebuję konta?

Nie. Służy tylko do synchronizacji, rankingów, znajomych i społeczności.

## Czy stracę zapis przy aktualizacji?

Nie. Zapisy i ustawienia są przechowywane osobno od programu.

## Czy działa na iPhonie lub Macu?

Nie. Są wersje dla systemów Windows, Linux, Android i konsoli Nintendo Switch.

## Czy jest wersja dla 32-bitowych telefonów z Androidem?

Nie. Potrzebny jest 64-bitowy procesor ARM, Android 10 i Vulkan.

## Czy mogę pomóc?

Tak. [Pull requesty i zgłoszenia](${REPO_URL}) są mile widziane, tak samo jak poprawki tłumaczeń.` },
    { slug: "technical", title: "Dokumenty techniczne", description: "Gdzie czytać o runtime'ach, rendererze, budowaniu i serwerze.", body: `
Te dokumenty są w repozytorium, po angielsku.

## Gra

- [Jak zbudować](${doc("BUILDING.md")})
- [Co sprawdzono, a czego nie](${doc("DEVELOPMENT_STATUS.md")})
- [Odmierzanie klatek](${doc("docs/FRAME_TIMING.md")}): jak oddzielono szybkość gry od liczby klatek
- [60 FPS przez cały poziom](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): ekran ustawień w grze
- [Pliki potrzebne do importu](${doc("docs/KEYS.md")}) i dlaczego
- [Informacje o oprogramowaniu innych firm](${doc("THIRD_PARTY_NOTICES.md")})

## Pozostałe

- [Serwer online](${SERVER_REPO_URL}), w Rust
- [ps3recomp](${PS3RECOMP_URL}), zestaw narzędzi, z którego wyrósł runtime` },
  ],
  legal: { title: "Nota prawna", description: "Sonic 4 Episode I Recompiled to niezależny projekt fanowski. Własność, licencje i kontakt.", body: `
## Niezależny projekt

Sonic 4 Episode I Recompiled tworzy fan. Projekt nie jest powiązany z firmami SEGA, Sonic Team, Sony Interactive Entertainment ani Nintendo, nie ma też ich autoryzacji, sponsoringu ani poparcia.

## Nazwy i grafika

*Sonic the Hedgehog* i *SEGA* to znaki towarowe SEGA Corporation. *PlayStation* i *PS3* to znaki towarowe Sony Interactive Entertainment. *Nintendo Switch* to znak towarowy Nintendo. Inne nazwy należą do swoich właścicieli.

Gra, jej postacie, muzyka i grafika należą do firmy SEGA. Filmy i obrazy na tej stronie nagrano z projektu i służą tylko do jego przedstawienia.

## Co jest rozpowszechniane

Pakiety nie zawierają plików gry, licencji ani kluczy PlayStation 3. Do gry każdy używa własnej legalnej kopii.

## Licencje

Kod napisany dla projektu jest na [licencji MIT](${doc("LICENSE")}). Inne składniki zachowują [własne licencje](${doc("THIRD_PARTY_NOTICES.md")}). Czcionki tej strony, Kanit, Exo 2 i Inter, są na licencji SIL Open Font License.

## Ikony platform

Tuxa, maskotkę Linuksa, stworzył Larry Ewing (lewing@isc.tamu.edu) w programie The GIMP. Robot Androida jest odtworzony z pracy stworzonej i udostępnionej przez Google i używany zgodnie z warunkami [licencji Creative Commons 3.0 Uznanie autorstwa](https://creativecommons.org/licenses/by/3.0/). Ikony Windows i Nintendo Switch narysowano dla tej strony i nie są logo tych marek.

## Właściciele praw

Jeśli coś tutaj dotyczy twoich praw, [zgłoś to](${REPO_URL}/issues).` },
  privacy: { title: "Prywatność", description: "Co ta strona i serwer online przechowują o tobie, jak długo i jak to usunąć.", body: `
## Odwiedzanie strony

Nie ma reklam, analityki ani skryptów innych firm. Lista wydań pochodzi z GitHuba, ale pyta o nią serwer tej strony, a nie twoja przeglądarka. Pobieranie idzie prosto z GitHuba.

## Pliki cookie

Wybór języka w menu jest zapisywany. Logowanie dodaje cztery kolejne, wszystkie potrzebne do sesji. Do tego czasu nie ma żadnych.

| Cookie | Co to jest |
|---|---|
| \`s4_lang\` | wybrany język, przez rok |
| \`s4_access\` | twoja sesja, przez 15 minut |
| \`s4_refresh\` | odnawia sesję, do 60 dni |
| \`s4_device\` | losowa liczba dla tej przeglądarki, aby ponowne logowanie nie dodawało kolejnego urządzenia |
| \`s4_signed_in\` | mówi stronie, że istnieje sesja |

Skrypty mogą odczytać tylko ostatnie. Wylogowanie usuwa sesję, ale nie język ani numer urządzenia.

## Twoje konto

Konto należy do serwera online projektu i jest tym samym, którego używają launcher i gra. Ta strona nie ma własnej bazy danych.

| Co jest przechowywane | Jak długo |
|---|---|
| Nazwa użytkownika, e-mail, zabezpieczona postać hasła (Argon2id) | do usunięcia konta |
| Połączone urządzenia | do ich usunięcia |
| Logowania, bez adresu IP | 90 dni |
| Zsynchronizowane zapisy | ostatnie 50, do ich usunięcia |
| Osiągnięcia, wyniki, recenzje | do usunięcia ich lub konta |
| W co teraz grasz | tylko bieżąca chwila, bez historii |
| Zgłoszenia problemów wysłane z launchera | 180 dni |

Twój e-mail nigdy nie jest pokazywany innym graczom. To, co widzą znajomi i inni gracze, wybierasz na [swoim koncie](/account#settings).

## Usuń wszystko

W [Moje konto, Ustawienia](/account#settings) opcja *Usuń moje konto* kasuje konto i wszystko, co do niego należy. Odpowiedzi innych osób pod twoimi komentarzami zostają, bez twojej nazwy i tekstu. Zapisy moderacji i zdarzeń na koncie są zachowywane. Zapisy gry na twoich urządzeniach pozostają nietknięte.` },
};
export default pl;
