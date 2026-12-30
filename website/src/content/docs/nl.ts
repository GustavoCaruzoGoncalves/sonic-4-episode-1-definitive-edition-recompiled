import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const nl: Docs = {
  title: "Documentatie", description: "Sonic 4 Episode I Recompiled installeren, bijwerken en spelen, met besturing, onlinefuncties en antwoorden op veelgestelde vragen.",
  lead: "Wat je moet weten om te spelen. De diepere technische documenten staan in de repository.",
  guides: [
    { slug: "install", title: "Installeren en eerste keer starten", description: "Van de download tot de eerste act, op elk platform.", body: `
## Voordat je begint

Je hebt je eigen legale exemplaar nodig van de EU-editie van *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): de \`.pkg\` van PSN en de bijbehorende \`.rap\`-licentie. Geen andere editie werkt.

[Download het pakket voor je systeem](/download) en volg daarna het juiste deel hieronder.

## Windows

1. Start het installatieprogramma. Het installeert alleen voor jouw gebruiker. De draagbare ZIP pak je gewoon uit in een map.
2. Open **Sonic 4 Recompiled** in het menu Start, of \`Sonic4RecompLauncher.exe\` in de map.
3. Meldt Windows dat er een DLL ontbreekt, installeer dan de [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** maak het uitvoerbaar met \`chmod +x\` en open het.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Gebruik deze op Fedora: SPIRV-Cross zit erin, en dat heeft het systeem niet.
- **Draagbaar:** pak de \`tar.gz\` uit en start \`Sonic4RecompLauncher\`.

## Android

Open de APK op het apparaat en sta de installatie toe als Android erom vraagt. Nieuwe versies installeer je over de oude heen.

## Nintendo Switch

Dit is homebrew. Je console moet dat al kunnen draaien; dit project behandelt dat deel niet.

1. Kopieer de map \`switch\` uit de ZIP naar de hoofdmap van de SD-kaart.
2. Kopieer je \`.pkg\` en \`.rap\` naar een willekeurige map op de kaart.
3. Houd **R** ingedrukt terwijl je een geïnstalleerd spel opent om met volledig geheugen in het Homebrew Menu te komen. Via het Album is er niet genoeg.
4. Open **Sonic 4 Launcher**.

## Het spel importeren

1. Kies in de launcher een ZIP met de PKG en de RAP, of de twee bestanden een voor een.
2. Blijf online tijdens de eerste import. De launcher downloadt openbare bestanden van het RPCS3-project die nodig zijn om het pakket te lezen. Latere imports werken zonder verbinding.
3. Druk op **Spelen** als het klaar is.

Op Windows, Linux en Android kan de launcher daarna je apparaat meten en de graphics kiezen.

## Waar je gegevens staan

| Systeem | Map |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | de privéopslag van de app |
| Switch | \`/switch/Sonic4Recompiled/game\` |

Op Windows en Linux blijft deze map staan als je het programma verwijdert. Op Android wist het verwijderen van de app de gegevens.` },
    { slug: "update", title: "Bijwerken", description: "Bijwerken via de launcher of met de hand, zonder je saves te verliezen.", body: `
De launcher zoekt nieuwe versies op GitHub, downloadt het pakket in jouw formaat en controleert het voor de installatie. Instellingen, saves en het geïmporteerde spel zitten niet in het pakket en blijven dus staan.

## Per formaat

| Formaat | Wat er gebeurt |
|---|---|
| Windows-installatieprogramma | De launcher sluit en start het nieuwe installatieprogramma. |
| Windows-ZIP, Linux-tar.gz | De bestanden worden vervangen en de launcher opent opnieuw. |
| AppImage | Het bestand wordt vervangen. |
| .deb en .rpm | Je systeem vraagt om toestemming. |
| Android | Android vraagt je de nieuwe APK te bevestigen. |
| Switch | De bestanden worden vervangen. Open de launcher opnieuw. |

## Vanaf 1.0.0

De Windows-ZIP, de Linux-tar.gz en de Switch-versie van 1.0.0 kunnen zichzelf niet bijwerken. Doe het één keer met de hand: pak het nieuwe pakket uit, of kopieer de nieuwe map \`switch\` over de oude.

## Voorlopige versies

De launcher biedt alleen stabiele versies aan. Experimentele kun je aanzetten in de Instellingen.

## Met RecompLauncher

Start je het spel via RecompLauncher, dan komen de updates daarvandaan.` },
    { slug: "controls", title: "Besturing en moves", description: "Toetsenbord, controllers, touch, Drop Dash en Peel Out.", body: `
## Moves

De namen zijn die van de PlayStation 3-controller. Het spel toont de iconen van de controller die je vasthebt.

| Move | Knoppen |
|---|---|
| Springen | Kruisje of Rondje |
| Doelzoekende aanval | spring en druk nogmaals op Kruisje |
| Spin Dash | houd Omlaag vast en druk op Kruisje, laat dan Omlaag los |
| Drop Dash | spring en houd Vierkantje vast tot Sonic landt |
| Peel Out | houd Omhoog vast en druk op Kruisje, laat dan Omhoog los |
| Super Sonic | Driehoekje in de lucht, met de zeven emeralds en 50 ringen |

Op een Xbox-controller is Kruisje A en Vierkantje X.

## Toetsenbord

| Toets | Knop |
|---|---|
| Pijltjes | Richtingsknoppen |
| Z | Kruisje |
| X | Rondje |
| A | Vierkantje |
| S | Driehoekje |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | snelmenu |

## Drop Dash en Peel Out

Beide staan standaard aan en geen van beide zat in het originele spel. Op de pagina Gameplay van de launcher zet **Origineel spel** ze uit. Dezelfde opties staan in het spel, onder Hulp en opties, *Recomp Options*. De Drop Dash kan ook Kruisje gebruiken.

Resultaten met een van beide aan komen niet in de online ranglijsten.

## Bewegingsbesturing

Het speciale level heeft de bewegingsbesturing van het origineel: kantel om het doolhof te draaien, til snel op om te springen. Ze staat standaard uit. Zet haar aan in het spel, onder Hulp en opties, Instellingen, *Besturing speciale levels*.

Op Switch werkt ze met de Joy-Con en de Pro Controller, op Android met de sensoren van de telefoon of een controller, en op Windows en Linux met controllers met sensoren. Tot nu toe is ze alleen met de hand getest op een Switch met bevestigde Joy-Con en op een telefoon.

## Snelmenu

Het opent tijdens het spel, pauzeert het level en bevat het prestatiepaneel en de weg terug naar de launcher.

| Systeem | Zo open je het |
|---|---|
| Windows, Linux | Esc, of Start en Select samen |
| Android | MENU op het scherm, Terug, of Start en Select samen |
| Switch | + en − samen, of MENU op het scherm |

## Instellingen

Knoppen toewijzen, dode zone, gevoeligheid en trilling staan in de launcher. Android en Switch hebben ook touchknoppen, met een editor voor plaats en grootte.` },
    { slug: "online", title: "Account en online", description: "Wat een account doet, wie wat ziet en hoe resultaten worden gerangschikt.", body: `
Een account is optioneel. Zonder account, of zonder verbinding, werkt het spel zoals altijd. De server hoort bij dit project. Het is niet PSN en gebruikt geen PSN-accounts.

## Wat je ervoor krijgt

- Je voortgang op al je apparaten. Als twee saves verschillen, kies jij, en van de andere blijft een kopie bewaard.
- Je prestaties op één plek.
- Het eigen menu Ranglijsten van het spel.
- Recensies en reacties, in de launcher en [op deze site](/community).
- Vrienden, op deze site, in de launcher en in het spel.

## Een account maken

[Maak het hier](/register) of in de launcher. Het is hetzelfde account. Bevestig daarna je e-mail met de code die we sturen: die is nodig voor vriendschapsverzoeken, recensies, reacties en gerangschikte resultaten.

## Meer dan één speler

Op Windows, Linux en Android kan een apparaat meerdere accounts bewaren, elk met een eigen save en eigen prestaties. Op Switch heeft elke gebruiker van de console een eigen set.

## Vrienden

Een speler wordt je vriend zodra die je verzoek accepteert. Je hebt de exacte gebruikersnaam nodig. Vrienden kunnen zien dat je online bent, in welke act je zit, hoelang al en wanneer je voor het laatst speelde. Je kunt elk onderdeel, of alles, uitzetten in [je account](/account#friends).

## Ranglijsten

- Resultaten worden verstuurd terwijl je ingelogd speelt. Offline behaalde wachten op het apparaat.
- Resultaten met Drop Dash of Peel Out aan tellen niet mee.
- Ze komen van het apparaat van elke speler en zijn dus niet volledig te bewijzen. Ongewone wachten op een moderator.

## Wat er wordt verstuurd

Wat je in je profiel ziet, je save als synchronisatie aanstaat, en je resultaten. Spelbestanden, licenties en sleutels worden nooit verstuurd. Zie [privacy](/privacy).` },
    { slug: "troubleshooting", title: "Problemen oplossen", description: "Bekende problemen en wat je eraan kunt doen.", body: `
## De import mislukt

- De bestanden moeten van de EU-editie zijn, \`NPEB00153\`, en de \`.rap\` moet bij die \`.pkg\` horen.
- De eerste import heeft een internetverbinding nodig.

## Windows meldt dat er een DLL ontbreekt

Installeer de [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Het spel start niet op Linux

Voer \`check-deps.sh\` uit, in de map van de \`tar.gz\`. Het laat zien wat er ontbreekt. Gebruik op Fedora de \`.rpm\`.

## Zwart scherm op Android

Versies vóór 1.1.0 kunnen op sommige telefoons zwart blijven, gezien op een recente Adreno-grafische chip. Versie 1.1.0 lost dit op.

## Het spel loopt traag

- Voer de automatische graphics opnieuw uit in de launcher, of kies een lagere resolutie.
- Goedkopere telefoons blijven onder 60 FPS. De snelheid van het spel verandert niet mee met de framerate.

## De Switch-versie sluit af of opent niet

Open het Homebrew Menu door **R** ingedrukt te houden terwijl je een spel start, niet via het Album. Alleen het eerste model (V1) is getest.

## "Bijwerken mislukt"

De Windows-ZIP, de Linux-tar.gz en de Switch-versie van 1.0.0 moeten [één keer met de hand worden bijgewerkt](/docs/update).

## Android weigert de nieuwe versie

De nieuwe APK moet dezelfde handtekening hebben als de geïnstalleerde. Gebruik alleen de bestanden van [de versies van dit project](/download).

## Kom je er niet uit?

[Open een issue](${REPO_URL}/issues) met je apparaat, je versie en wat je deed. Voeg geen spelbestanden of sleutels toe. Je kunt het ook vragen op [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Veelgestelde vragen", description: "Korte antwoorden over het spel, de bestanden en het project.", body: `
## Is het een emulator?

Nee. De code van het spel is vooraf vertaald naar C en C++ en voor elk systeem gecompileerd. Tijdens het spelen wordt niets vertaald.

## Zit het spel erbij?

Nee. Je hebt je eigen legale exemplaar nodig: de \`.pkg\` en de \`.rap\` van de EU-editie.

## Is het gratis?

Ja. De code van het project is open, onder de MIT-licentie.

## Is het officieel?

Nee. Het is een fanproject, zonder band met SEGA, Sonic Team of Sony.

## Welke talen heeft het?

Zestien, in de launcher en in het spel. De vertalingen die het origineel niet had, zijn niet door moedertaalsprekers nagekeken.

## Heb ik een account nodig?

Nee. Het is alleen voor synchronisatie, ranglijsten, vrienden en de community.

## Raak ik mijn save kwijt als ik bijwerk?

Nee. Saves en instellingen worden los van het programma bewaard.

## Werkt het op een iPhone of Mac?

Nee. Er zijn versies voor Windows, Linux, Android en Nintendo Switch.

## Is er een versie voor 32-bits Android-telefoons?

Nee. Het heeft een 64-bits ARM-processor, Android 10 en Vulkan nodig.

## Kan ik helpen?

Ja. [Pull requests en issues](${REPO_URL}) zijn welkom, en verbeteringen van de vertalingen ook.` },
    { slug: "technical", title: "Technische documenten", description: "Waar je leest over de runtimes, de renderer, het bouwen en de server.", body: `
Deze documenten staan in de repository, in het Engels.

## Het spel

- [Zelf bouwen](${doc("BUILDING.md")})
- [Wat is getest en wat niet](${doc("DEVELOPMENT_STATUS.md")})
- [Frametiming](${doc("docs/FRAME_TIMING.md")}): hoe de spelsnelheid van de framerate werd losgemaakt
- [60 FPS door een heel level](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): het instellingenscherm in het spel
- [De bestanden die de import nodig heeft](${doc("docs/KEYS.md")}) en waarom
- [Kennisgevingen van derden](${doc("THIRD_PARTY_NOTICES.md")})

## De rest

- [Onlineserver](${SERVER_REPO_URL}), in Rust
- [ps3recomp](${PS3RECOMP_URL}), de toolkit waaruit de runtime is gegroeid` },
  ],
  legal: { title: "Juridische kennisgeving", description: "Sonic 4 Episode I Recompiled is een onafhankelijk fanproject. Eigendom, licenties en contact.", body: `
## Een onafhankelijk project

Sonic 4 Episode I Recompiled is gemaakt door een fan. Het is niet verbonden aan, geautoriseerd, gesponsord of goedgekeurd door SEGA, Sonic Team, Sony Interactive Entertainment of Nintendo.

## Namen en beeld

*Sonic the Hedgehog* en *SEGA* zijn handelsmerken van SEGA Corporation. *PlayStation* en *PS3* zijn handelsmerken van Sony Interactive Entertainment. *Nintendo Switch* is een handelsmerk van Nintendo. Andere namen zijn van hun eigenaars.

Het spel, de personages, de muziek en het beeld zijn van SEGA. Video's en afbeeldingen op deze site zijn uit het project opgenomen en dienen alleen om het te presenteren.

## Wat er wordt verspreid

De pakketten bevatten geen spelbestanden, licenties of PlayStation 3-sleutels. Om te spelen gebruikt iedereen een eigen legaal exemplaar.

## Licenties

De code die voor het project is geschreven valt onder de [MIT-licentie](${doc("LICENSE")}). Andere onderdelen houden [hun eigen licenties](${doc("THIRD_PARTY_NOTICES.md")}). De lettertypen van deze site, Kanit, Exo 2 en Inter, vallen onder de SIL Open Font License.

## Platformiconen

Tux, de mascotte van Linux, is gemaakt door Larry Ewing (lewing@isc.tamu.edu) met The GIMP. De Android-robot is gereproduceerd uit werk dat door Google is gemaakt en gedeeld en wordt gebruikt volgens de voorwaarden van de [Creative Commons 3.0-licentie Naamsvermelding](https://creativecommons.org/licenses/by/3.0/). De iconen van Windows en Nintendo Switch zijn voor deze site getekend en zijn niet de logo's van die merken.

## Rechthebbenden

Raakt iets hier aan jouw rechten, [open dan een issue](${REPO_URL}/issues).` },
  privacy: { title: "Privacy", description: "Wat deze site en de onlineserver over je bewaren, hoelang, en hoe je het verwijdert.", body: `
## De site bezoeken

Er zijn geen advertenties, geen statistieken en geen scripts van derden. De lijst met versies komt van GitHub, maar de server van deze site vraagt die op, niet je browser. Een download gaat rechtstreeks naar GitHub.

## Cookies

Kies je een taal in het menu, dan wordt die keuze bewaard. Inloggen plaatst er nog vier, allemaal nodig voor de sessie. Tot dan zijn er geen.

| Cookie | Wat het is |
|---|---|
| \`s4_lang\` | de taal die je koos, een jaar lang |
| \`s4_access\` | je sessie, 15 minuten lang |
| \`s4_refresh\` | vernieuwt de sessie, tot 60 dagen |
| \`s4_device\` | een willekeurig getal voor deze browser, zodat opnieuw inloggen geen extra apparaat toevoegt |
| \`s4_signed_in\` | vertelt de pagina dat er een sessie is |

Scripts kunnen alleen de laatste lezen. Uitloggen verwijdert de sessie, niet de taal of het apparaatnummer.

## Je account

Het account hoort bij de onlineserver van het project en is hetzelfde als in de launcher en het spel. Deze site heeft geen eigen database.

| Bewaard | Hoelang |
|---|---|
| Gebruikersnaam, e-mail, een beveiligde vorm van het wachtwoord (Argon2id) | tot je het account verwijdert |
| Gekoppelde apparaten | tot ze worden verwijderd |
| Aanmeldingen, zonder het IP-adres | 90 dagen |
| Gesynchroniseerde saves | de laatste 50, tot je ze verwijdert |
| Prestaties, resultaten, recensies | tot je die of het account verwijdert |
| Wat je nu speelt | alleen het huidige moment, zonder geschiedenis |
| Probleemrapporten vanuit de launcher | 180 dagen |

Je e-mail wordt nooit aan andere spelers getoond. Wat vrienden en andere spelers zien, kies je in [je account](/account#settings).

## Alles verwijderen

Bij [Mijn account, Instellingen](/account#settings) wist *Mijn account verwijderen* het account en alles wat erbij hoort. Antwoorden van anderen onder je reacties blijven staan, zonder jouw naam of tekst. Gegevens over moderatie en accountgebeurtenissen worden bewaard. Saves op je apparaten blijven onaangeroerd.` },
};
export default nl;
