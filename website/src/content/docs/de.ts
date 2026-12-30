import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const de: Docs = {
  title: "Dokumentation", description: "Sonic 4 Episode I Recompiled installieren, aktualisieren und spielen: Steuerung, Online-Funktionen und Antworten auf häufige Fragen.",
  lead: "Was du zum Spielen wissen musst. Die tiefer gehenden technischen Dokumente liegen im Repository.",
  guides: [
    { slug: "install", title: "Installation und erster Start", description: "Vom Download bis zum ersten Akt, auf jeder Plattform.", body: `
## Bevor du anfängst

Du brauchst deine eigene legale Kopie der EU-Ausgabe von *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): die \`.pkg\` aus dem PSN und ihre \`.rap\`-Lizenz. Keine andere Ausgabe funktioniert.

[Lade das Paket für dein System herunter](/download) und folge dann dem passenden Abschnitt.

## Windows

1. Starte das Installationsprogramm. Es installiert nur für deinen Benutzer. Das portable ZIP entpackst du stattdessen einfach in einen Ordner.
2. Öffne **Sonic 4 Recompiled** im Startmenü oder \`Sonic4RecompLauncher.exe\` im Ordner.
3. Meldet Windows eine fehlende DLL, installiere das [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** mit \`chmod +x\` ausführbar machen und öffnen.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Nimm unter Fedora dieses Paket: Es bringt SPIRV-Cross mit, das dem System fehlt.
- **Portabel:** entpacke das \`tar.gz\` und starte \`Sonic4RecompLauncher\`.

## Android

Öffne die APK auf dem Gerät und erlaube die Installation, wenn Android fragt. Neue Versionen werden über die alte installiert.

## Nintendo Switch

Diese Version ist Homebrew. Deine Konsole muss Homebrew bereits ausführen können; dieses Projekt behandelt diesen Teil nicht.

1. Kopiere den Ordner \`switch\` aus dem ZIP in das Hauptverzeichnis der SD-Karte.
2. Kopiere deine \`.pkg\` und \`.rap\` in einen beliebigen Ordner der Karte.
3. Halte **R** gedrückt, während du ein beliebiges installiertes Spiel öffnest, um mit vollem Speicher ins Homebrew Menu zu kommen. Über das Album reicht der Speicher nicht.
4. Öffne **Sonic 4 Launcher**.

## Das Spiel importieren

1. Wähle im Launcher ein ZIP mit PKG und RAP oder die beiden Dateien einzeln.
2. Bleib beim ersten Import online. Der Launcher lädt öffentliche Dateien des RPCS3-Projekts herunter, die zum Lesen des Pakets nötig sind. Spätere Importe funktionieren ohne Verbindung.
3. Wenn der Import fertig ist, drücke **Spielen**.

Unter Windows, Linux und Android kann der Launcher danach dein Gerät messen und die Grafik wählen.

## Wo deine Daten liegen

| System | Ordner |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | der private Speicher der App |
| Switch | \`/switch/Sonic4Recompiled/game\` |

Unter Windows und Linux bleibt dieser Ordner beim Deinstallieren erhalten. Unter Android löscht das Deinstallieren der App ihre Daten.` },
    { slug: "update", title: "Aktualisieren", description: "Über den Launcher oder von Hand aktualisieren, ohne Spielstände zu verlieren.", body: `
Der Launcher sucht auf GitHub nach neuen Versionen, lädt das Paket in deinem Format herunter und prüft es vor der Installation. Einstellungen, Spielstände und das importierte Spiel gehören nicht zum Paket und bleiben deshalb erhalten.

## Nach Format

| Format | Was passiert |
|---|---|
| Windows-Installationsprogramm | Der Launcher schließt sich und startet das neue Installationsprogramm. |
| Windows-ZIP, Linux-tar.gz | Die Dateien werden ersetzt und der Launcher öffnet sich wieder. |
| AppImage | Die Datei wird ersetzt. |
| .deb und .rpm | Dein System fragt nach einer Berechtigung. |
| Android | Android bittet dich, die neue APK zu bestätigen. |
| Switch | Die Dateien werden ersetzt. Öffne den Launcher erneut. |

## Von 1.0.0 kommend

Das Windows-ZIP, das Linux-tar.gz und die Switch-Version von 1.0.0 können sich nicht selbst aktualisieren. Mach es einmal von Hand: Entpacke das neue Paket oder kopiere den neuen Ordner \`switch\` über den alten.

## Vorabversionen

Der Launcher bietet nur stabile Versionen an. Experimentelle lassen sich in seinen Einstellungen aktivieren.

## Mit RecompLauncher

Wird das Spiel über RecompLauncher gestartet, kommen die Updates von dort.` },
    { slug: "controls", title: "Steuerung und Moves", description: "Tastatur, Controller, Touch, Drop Dash und Peel Out.", body: `
## Moves

Die Namen sind die des PlayStation-3-Controllers. Das Spiel zeigt die Symbole des Controllers, den du in der Hand hältst.

| Move | Eingabe |
|---|---|
| Springen | Kreuz oder Kreis |
| Zielsuchangriff | springen, dann noch einmal Kreuz |
| Spin Dash | Unten halten und Kreuz drücken, dann Unten loslassen |
| Drop Dash | springen, dann Quadrat halten, bis Sonic landet |
| Peel Out | Oben halten und Kreuz drücken, dann Oben loslassen |
| Super Sonic | Dreieck in der Luft, mit den sieben Emeralds und 50 Ringen |

Auf einem Xbox-Controller ist Kreuz A und Quadrat X.

## Tastatur

| Taste | Button |
|---|---|
| Pfeiltasten | Steuerkreuz |
| Z | Kreuz |
| X | Kreis |
| A | Quadrat |
| S | Dreieck |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | Schnellmenü |

## Drop Dash und Peel Out

Beide sind standardmäßig an, und keiner war im Originalspiel. Auf der Seite Gameplay des Launchers schaltet **Originalspiel** sie aus. Dieselben Optionen gibt es im Spiel unter Hilfe und Optionen, *Recomp Options*. Der Drop Dash kann auch Kreuz verwenden.

Ergebnisse, bei denen einer von beiden aktiv war, kommen nicht in die Online-Ranglisten.

## Bewegungssteuerung

Das Speziallevel hat die Bewegungssteuerung des Originals: neigen, um das Labyrinth zu drehen, ruckartig anheben, um zu springen. Sie ist standardmäßig aus. Schalte sie im Spiel ein, unter Hilfe und Optionen, Einstellungen, *Steuerung im Speziallevel*.

Sie nutzt auf der Switch die Joy-Con und den Pro Controller, unter Android die Sensoren des Handys oder einen Controller und unter Windows und Linux Controller mit Sensoren. Bisher wurde sie von Hand nur auf einer Switch mit angesteckten Joy-Con und auf einem Handy getestet.

## Schnellmenü

Es öffnet sich während des Spiels, pausiert das Level und enthält die Leistungsanzeige und den Weg zurück zum Launcher.

| System | So öffnest du es |
|---|---|
| Windows, Linux | Esc oder Start und Select zusammen |
| Android | MENU auf dem Bildschirm, Zurück oder Start und Select zusammen |
| Switch | + und − zusammen oder MENU auf dem Bildschirm |

## Einstellungen

Tastenbelegung, Deadzone, Empfindlichkeit und Vibration findest du im Launcher. Android und Switch haben außerdem Touch-Tasten mit einem Editor für Position und Größe.` },
    { slug: "online", title: "Konto und Online", description: "Was ein Konto bringt, wer was sieht und wie Ergebnisse gewertet werden.", body: `
Ein Konto ist freiwillig. Ohne Konto oder ohne Verbindung funktioniert das Spiel wie gewohnt. Der Server gehört zu diesem Projekt. Er ist nicht das PSN und verwendet keine PSN-Konten.

## Was es dir bringt

- Deinen Fortschritt auf allen Geräten. Unterscheiden sich zwei Spielstände, wählst du, und vom anderen bleibt eine Kopie.
- Deine Erfolge an einem Ort.
- Das eigene Ranglisten-Menü des Spiels.
- Rezensionen und Kommentare, im Launcher und [auf dieser Website](/community).
- Freunde, auf dieser Website, im Launcher und im Spiel.

## Ein Konto erstellen

[Erstelle es hier](/register) oder im Launcher. Es ist dasselbe Konto. Bestätige danach deine E-Mail-Adresse mit dem Code, den wir senden: Freundschaftsanfragen, Rezensionen, Kommentare und gewertete Ergebnisse brauchen das.

## Mehrere Spieler

Unter Windows, Linux und Android kann ein Gerät mehrere Konten behalten, jedes mit eigenem Spielstand und eigenen Erfolgen. Auf der Switch hat jeder Benutzer der Konsole seine eigenen.

## Freunde

Ein Spieler wird dein Freund, sobald er deine Anfrage annimmt. Du brauchst den genauen Benutzernamen. Freunde können sehen, dass du online bist, in welchem Akt du bist, wie lange schon und wann du zuletzt gespielt hast. Du kannst jede Angabe einzeln oder alle ausschalten, in [deinem Konto](/account#friends).

## Ranglisten

- Ergebnisse werden gesendet, während du angemeldet spielst. Offline erzielte warten auf dem Gerät.
- Ergebnisse mit aktivem Drop Dash oder Peel Out werden nicht gewertet.
- Sie kommen vom Gerät jedes Spielers und lassen sich deshalb nicht vollständig beweisen. Ungewöhnliche warten auf einen Moderator.

## Was gesendet wird

Was du in deinem Profil siehst, dein Spielstand bei aktiver Synchronisierung und deine Ergebnisse. Spieldateien, Lizenzen und Schlüssel werden nie gesendet. Siehe [Datenschutz](/privacy).` },
    { slug: "troubleshooting", title: "Fehlerbehebung", description: "Bekannte Probleme und was du dagegen tun kannst.", body: `
## Der Import schlägt fehl

- Die Dateien müssen aus der EU-Ausgabe stammen, \`NPEB00153\`, und die \`.rap\` muss zu dieser \`.pkg\` gehören.
- Der erste Import braucht eine Internetverbindung.

## Windows meldet eine fehlende DLL

Installiere das [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Das Spiel startet unter Linux nicht

Führe \`check-deps.sh\` im Ordner des \`tar.gz\` aus. Es listet auf, was fehlt. Unter Fedora nimm die \`.rpm\`.

## Schwarzer Bildschirm unter Android

Versionen vor 1.1.0 können auf manchen Handys schwarz bleiben, gesehen auf einem neueren Adreno-Grafikchip. Version 1.1.0 behebt das.

## Das Spiel läuft langsam

- Starte die automatische Grafik im Launcher noch einmal oder wähle eine niedrigere Auflösung.
- Günstigere Handys bleiben unter 60 FPS. Die Spielgeschwindigkeit ändert sich nicht mit der Bildrate.

## Die Switch-Version schließt sich oder öffnet nicht

Öffne das Homebrew Menu, indem du beim Start eines Spiels **R** gedrückt hältst, nicht über das Album. Nur das erste Modell (V1) wurde getestet.

## "Update fehlgeschlagen"

Das Windows-ZIP, das Linux-tar.gz und die Switch-Version von 1.0.0 brauchen [ein Update von Hand](/docs/update).

## Android lehnt die neue Version ab

Die neue APK muss dieselbe Signatur haben wie die installierte. Verwende nur die Dateien aus [den Veröffentlichungen dieses Projekts](/download).

## Klappt es immer noch nicht?

[Eröffne ein Issue](${REPO_URL}/issues) mit deinem Gerät, deiner Version und dem, was du getan hast. Bitte hänge keine Spieldateien oder Schlüssel an. Du kannst auch auf [Discord](${DISCORD_URL}) fragen.` },
    { slug: "faq", title: "Häufige Fragen", description: "Kurze Antworten zum Spiel, zu den Dateien und zum Projekt.", body: `
## Ist das ein Emulator?

Nein. Der Code des Spiels wurde vorab nach C und C++ übersetzt und für jedes System kompiliert. Während du spielst, wird nichts übersetzt.

## Ist das Spiel enthalten?

Nein. Du brauchst deine eigene legale Kopie: die \`.pkg\` und die \`.rap\` der EU-Ausgabe.

## Ist es kostenlos?

Ja. Der Code des Projekts ist offen und steht unter der MIT-Lizenz.

## Ist es offiziell?

Nein. Es ist ein Fanprojekt ohne Verbindung zu SEGA, Sonic Team oder Sony.

## Welche Sprachen gibt es?

Sechzehn, im Launcher und im Spiel. Die Übersetzungen, die das Original nicht hatte, wurden nicht von Muttersprachlern geprüft.

## Brauche ich ein Konto?

Nein. Es dient nur der Synchronisierung, den Ranglisten, Freunden und der Community.

## Geht mein Spielstand beim Update verloren?

Nein. Spielstände und Einstellungen liegen getrennt vom Programm.

## Läuft es auf einem iPhone oder Mac?

Nein. Es gibt Versionen für Windows, Linux, Android und Nintendo Switch.

## Gibt es eine Version für Android-Handys mit 32 Bit?

Nein. Es braucht einen 64-Bit-ARM-Prozessor, Android 10 und Vulkan.

## Kann ich helfen?

Ja. [Pull Requests und Issues](${REPO_URL}) sind willkommen, ebenso Korrekturen der Übersetzungen.` },
    { slug: "technical", title: "Technische Dokumente", description: "Wo du mehr über die Runtimes, den Renderer, den Build und den Server liest.", body: `
Diese Dokumente liegen im Repository, auf Englisch.

## Das Spiel

- [So wird kompiliert](${doc("BUILDING.md")})
- [Was getestet wurde und was nicht](${doc("DEVELOPMENT_STATUS.md")})
- [Frame-Timing](${doc("docs/FRAME_TIMING.md")}): wie die Spielgeschwindigkeit von der Bildrate getrennt wurde
- [60 FPS durch ein ganzes Level](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): die Einstellungen im Spiel
- [Die Dateien, die der Import braucht](${doc("docs/KEYS.md")}), und warum
- [Hinweise zu Drittanbietern](${doc("THIRD_PARTY_NOTICES.md")})

## Der Rest

- [Online-Server](${SERVER_REPO_URL}), in Rust
- [ps3recomp](${PS3RECOMP_URL}), der Werkzeugkasten, aus dem die Runtime entstand` },
  ],
  legal: { title: "Rechtliche Hinweise", description: "Sonic 4 Episode I Recompiled ist ein unabhängiges Fanprojekt. Eigentum, Lizenzen und Kontakt.", body: `
## Ein unabhängiges Projekt

Sonic 4 Episode I Recompiled wird von einem Fan gemacht. Es steht in keiner Verbindung zu SEGA, Sonic Team, Sony Interactive Entertainment oder Nintendo und wird von ihnen weder autorisiert noch gesponsert oder unterstützt.

## Namen und Grafik

*Sonic the Hedgehog* und *SEGA* sind Marken der SEGA Corporation. *PlayStation* und *PS3* sind Marken von Sony Interactive Entertainment. *Nintendo Switch* ist eine Marke von Nintendo. Andere Namen gehören ihren Inhabern.

Das Spiel, seine Figuren, Musik und Grafik gehören SEGA. Videos und Bilder dieser Website wurden aus dem Projekt aufgenommen und dienen nur dazu, es vorzustellen.

## Was verbreitet wird

Die Pakete enthalten keine Spieldateien, Lizenzen oder PlayStation-3-Schlüssel. Zum Spielen verwendet jede Person ihre eigene legale Kopie.

## Lizenzen

Der für das Projekt geschriebene Code steht unter der [MIT-Lizenz](${doc("LICENSE")}). Andere Bestandteile behalten [ihre eigenen Lizenzen](${doc("THIRD_PARTY_NOTICES.md")}). Die Schriften dieser Website, Kanit, Exo 2 und Inter, stehen unter der SIL Open Font License.

## Plattform-Symbole

Tux, das Linux-Maskottchen, wurde von Larry Ewing (lewing@isc.tamu.edu) mit The GIMP geschaffen. Der Android-Roboter ist aus einem von Google erstellten und geteilten Werk reproduziert und wird gemäß den Bedingungen der [Creative-Commons-Lizenz 3.0 Namensnennung](https://creativecommons.org/licenses/by/3.0/) verwendet. Die Symbole für Windows und Nintendo Switch wurden für diese Website gezeichnet und sind nicht die Logos dieser Marken.

## Rechteinhaber

Wenn etwas hier deine Rechte betrifft, [eröffne ein Issue](${REPO_URL}/issues).` },
  privacy: { title: "Datenschutz", description: "Was diese Website und der Online-Server über dich speichern, wie lange, und wie du es löschst.", body: `
## Beim Besuch der Website

Es gibt keine Werbung, keine Analyse und keine Skripte von Dritten. Die Versionsliste kommt von GitHub, aber der Server dieser Website fragt sie ab, nicht dein Browser. Ein Download geht direkt zu GitHub.

## Cookies

Wenn du im Menü eine Sprache wählst, wird die Wahl gespeichert. Beim Anmelden kommen vier weitere dazu, alle für die Sitzung nötig. Bis dahin gibt es keine.

| Cookie | Was es ist |
|---|---|
| \`s4_lang\` | die gewählte Sprache, für ein Jahr |
| \`s4_access\` | deine Sitzung, für 15 Minuten |
| \`s4_refresh\` | erneuert die Sitzung, bis zu 60 Tage lang |
| \`s4_device\` | eine Zufallszahl für diesen Browser, damit eine neue Anmeldung kein weiteres Gerät anlegt |
| \`s4_signed_in\` | sagt der Seite, dass es eine Sitzung gibt |

Skripte können nur das letzte lesen. Beim Abmelden wird die Sitzung gelöscht, nicht die Sprache oder die Gerätenummer.

## Dein Konto

Das Konto gehört zum Online-Server des Projekts und ist dasselbe wie im Launcher und im Spiel. Diese Website hat keine eigene Datenbank.

| Gespeichert | Wie lange |
|---|---|
| Benutzername, E-Mail, eine geschützte Form des Passworts (Argon2id) | bis du das Konto löschst |
| Verknüpfte Geräte | bis sie entfernt werden |
| Anmeldungen, ohne IP-Adresse | 90 Tage |
| Synchronisierte Spielstände | die letzten 50, bis du sie löschst |
| Erfolge, Ergebnisse, Rezensionen | bis du sie oder das Konto löschst |
| Was du gerade spielst | nur der aktuelle Moment, ohne Verlauf |
| Vom Launcher gesendete Problemberichte | 180 Tage |

Deine E-Mail-Adresse wird anderen Spielern nie gezeigt. Was Freunde und andere Spieler sehen, wählst du in [deinem Konto](/account#settings).

## Alles löschen

Unter [Mein Konto, Einstellungen](/account#settings) löscht *Mein Konto löschen* das Konto und was dazugehört. Antworten anderer unter deinen Kommentaren bleiben, ohne deinen Namen und Text. Aufzeichnungen zu Moderation und Kontoereignissen bleiben erhalten. Spielstände auf deinen Geräten werden nicht angetastet.` },
};
export default de;
