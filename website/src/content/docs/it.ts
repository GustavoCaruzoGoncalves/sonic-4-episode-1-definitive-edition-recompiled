import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const it: Docs = {
  title: "Documentazione", description: "Come installare, aggiornare e giocare a Sonic 4 Episode I Recompiled, con comandi, funzioni online e risposte alle domande più comuni.",
  lead: "Quello che serve sapere per giocare. I documenti tecnici più approfonditi sono nel repository.",
  guides: [
    { slug: "install", title: "Installazione e primo avvio", description: "Dal download al primo atto, su ogni piattaforma.", body: `
## Prima di iniziare

Ti serve la tua copia legale dell'edizione europea di *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): il \`.pkg\` del PSN e la sua licenza \`.rap\`. Nessun'altra edizione funziona.

[Scarica il pacchetto per il tuo sistema](/download), poi segui la sua parte qui sotto.

## Windows

1. Avvia il programma di installazione. Installa solo per il tuo utente. Con lo ZIP portatile, basta estrarlo in una cartella.
2. Apri **Sonic 4 Recompiled** dal menu Start, oppure \`Sonic4RecompLauncher.exe\` nella cartella.
3. Se Windows dice che manca una DLL, installa il [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** rendilo eseguibile con \`chmod +x\` e aprilo.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Su Fedora usa questo: include SPIRV-Cross, che il sistema non ha.
- **Portatile:** estrai il \`tar.gz\` e avvia \`Sonic4RecompLauncher\`.

## Android

Apri l'APK sul dispositivo e consenti l'installazione quando Android lo chiede. Le nuove versioni si installano sopra quella vecchia.

## Nintendo Switch

Questa versione è homebrew. La tua console deve già poterlo eseguire; questo progetto non tratta quella parte.

1. Copia la cartella \`switch\` dello ZIP nella radice della scheda SD.
2. Copia il tuo \`.pkg\` e il tuo \`.rap\` in una cartella qualsiasi della scheda.
3. Tieni premuto **R** mentre apri un qualsiasi gioco installato per entrare nell'Homebrew Menu con tutta la memoria. L'Album non ne dà abbastanza.
4. Apri **Sonic 4 Launcher**.

## Importare il gioco

1. Nel launcher, scegli uno ZIP con il PKG e il RAP, oppure i due file uno alla volta.
2. Resta online per la prima importazione. Il launcher scarica file pubblici del progetto RPCS3, necessari per leggere il pacchetto. Le successive funzionano senza connessione.
3. Quando finisce, premi **Gioca**.

Su Windows, Linux e Android il launcher può poi misurare il tuo dispositivo e scegliere la grafica.

## Dove sono i tuoi dati

| Sistema | Cartella |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | la memoria privata dell'app |
| Switch | \`/switch/Sonic4Recompiled/game\` |

Su Windows e Linux, disinstallare il programma conserva questa cartella. Su Android, disinstallare l'app elimina i suoi dati.` },
    { slug: "update", title: "Aggiornamento", description: "Aggiorna dal launcher o a mano, senza perdere i salvataggi.", body: `
Il launcher cerca le nuove versioni su GitHub, scarica il pacchetto del formato che usi e lo controlla prima di installarlo. Impostazioni, salvataggi e gioco importato non fanno parte del pacchetto, quindi restano.

## Per formato

| Formato | Che cosa succede |
|---|---|
| Programma di installazione per Windows | Il launcher si chiude e avvia il nuovo programma di installazione. |
| ZIP per Windows, tar.gz per Linux | I file vengono sostituiti e il launcher si riapre. |
| AppImage | Il file viene sostituito. |
| .deb e .rpm | Il sistema chiede l'autorizzazione. |
| Android | Android ti chiede di confermare il nuovo APK. |
| Switch | I file vengono sostituiti. Apri di nuovo il launcher. |

## Se hai la 1.0.0

Lo ZIP per Windows, il tar.gz per Linux e la versione Switch della 1.0.0 non possono aggiornarsi da soli. Fallo a mano una volta: estrai il nuovo pacchetto, o copia la nuova cartella \`switch\` sopra quella vecchia.

## Versioni preliminari

Il launcher propone solo versioni stabili. Quelle sperimentali si possono attivare nelle sue Impostazioni.

## Con RecompLauncher

Quando il gioco viene avviato da RecompLauncher, gli aggiornamenti arrivano da lì.` },
    { slug: "controls", title: "Comandi e mosse", description: "Tastiera, controller, touch, Drop Dash e Peel Out.", body: `
## Mosse

I nomi sono quelli del controller PlayStation 3. Il gioco mostra le icone del controller che hai in mano.

| Mossa | Comando |
|---|---|
| Saltare | Croce o Cerchio |
| Attacco a ricerca | salta, poi premi di nuovo Croce |
| Spin Dash | tieni premuto Giù e premi Croce, poi lascia Giù |
| Drop Dash | salta, poi tieni premuto Quadrato finché Sonic atterra |
| Peel Out | tieni premuto Su e premi Croce, poi lascia Su |
| Super Sonic | Triangolo in aria, con i sette smeraldi e 50 anelli |

Su un controller Xbox, Croce è A e Quadrato è X.

## Tastiera

| Tasto | Pulsante |
|---|---|
| Frecce | Croce direzionale |
| Z | Croce |
| X | Cerchio |
| A | Quadrato |
| S | Triangolo |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | menu rapido |

## Drop Dash e Peel Out

Entrambi sono attivi all'inizio e nessuno dei due era nel gioco originale. Nella pagina Giocabilità del launcher, **Gioco originale** li disattiva. Le stesse opzioni sono nel gioco, in Guida e opzioni, *Recomp Options*. Il Drop Dash può usare anche Croce.

I risultati ottenuti con uno dei due attivo non entrano nelle classifiche online.

## Comandi di movimento

La Fase speciale ha i comandi di movimento dell'originale: inclina per girare il labirinto, solleva di scatto per saltare. All'inizio sono disattivati. Attivali nel gioco, in Guida e opzioni, Impostazioni, *Comandi della Fase speciale*.

Usano i Joy-Con e il Pro Controller su Switch, i sensori del telefono o un controller su Android, e i controller con sensori su Windows e Linux. Finora sono stati provati a mano solo su una Switch con i Joy-Con agganciati e su un telefono.

## Menu rapido

Si apre durante il gioco, mette in pausa il livello e contiene il pannello delle prestazioni e il ritorno al launcher.

| Sistema | Come aprirlo |
|---|---|
| Windows, Linux | Esc, oppure Start e Select insieme |
| Android | MENU sullo schermo, Indietro, oppure Start e Select insieme |
| Switch | + e − insieme, oppure MENU sullo schermo |

## Impostazioni

Assegnazione dei pulsanti, zona morta, sensibilità e vibrazione sono nel launcher. Android e Switch hanno anche pulsanti touch, con un editor per posizione e dimensione.` },
    { slug: "online", title: "Account e online", description: "A che cosa serve un account, chi vede cosa e come si classificano i risultati.", body: `
L'account è facoltativo. Senza, o senza connessione, il gioco funziona come sempre. Il server è di questo progetto. Non è il PSN e non usa account PSN.

## Che cosa ti offre

- I tuoi progressi su tutti i dispositivi. Quando due salvataggi sono diversi, scegli tu, e dell'altro resta una copia.
- I tuoi obiettivi in un unico posto.
- Il menu Classifiche del gioco stesso.
- Recensioni e commenti, nel launcher e [su questo sito](/community).
- Amici, su questo sito, nel launcher e nel gioco.

## Creare un account

[Crealo qui](/register) o nel launcher. È lo stesso account. Poi conferma la tua e-mail con il codice che ti inviamo: serve per richieste di amicizia, recensioni, commenti e risultati in classifica.

## Più di un giocatore

Su Windows, Linux e Android un dispositivo può tenere più account, ognuno con il suo salvataggio e i suoi obiettivi. Su Switch, ogni utente della console ha i propri.

## Amici

Un giocatore diventa tuo amico quando accetta la tua richiesta. Ti serve il suo nome utente esatto. Gli amici possono vedere che sei online, l'atto in cui sei, da quanto tempo e quando hai giocato l'ultima volta. Puoi disattivare ogni voce, o tutte, nel [tuo account](/account#friends).

## Classifiche

- I risultati vengono inviati mentre giochi con l'accesso effettuato. Quelli ottenuti offline aspettano sul dispositivo.
- I risultati ottenuti con Drop Dash o Peel Out attivi non entrano in classifica.
- Arrivano dal dispositivo di ogni giocatore, quindi non si possono dimostrare del tutto. Quelli insoliti aspettano un moderatore.

## Che cosa viene inviato

Quello che vedi nel tuo profilo, il salvataggio quando la sincronizzazione è attiva, e i tuoi risultati. File del gioco, licenze e chiavi non vengono mai inviati. Vedi [privacy](/privacy).` },
    { slug: "troubleshooting", title: "Risoluzione dei problemi", description: "Problemi noti e che cosa fare.", body: `
## L'importazione non riesce

- I file devono essere dell'edizione europea, \`NPEB00153\`, e il \`.rap\` deve appartenere a quel \`.pkg\`.
- La prima importazione richiede una connessione a internet.

## Windows dice che manca una DLL

Installa il [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Il gioco non parte su Linux

Avvia \`check-deps.sh\`, nella cartella del \`tar.gz\`. Elenca quello che manca. Su Fedora usa il \`.rpm\`.

## Schermo nero su Android

Le versioni precedenti alla 1.1.0 possono restare nere su alcuni telefoni, visto su un chip grafico Adreno recente. La versione 1.1.0 lo corregge.

## Il gioco è lento

- Esegui di nuovo la grafica automatica nel launcher, o scegli una risoluzione più bassa.
- I telefoni più economici restano sotto i 60 FPS. La velocità del gioco non cambia con i fotogrammi al secondo.

## La versione Switch si chiude o non si apre

Apri l'Homebrew Menu tenendo premuto **R** mentre avvii un gioco, non dall'Album. È stato provato solo il primo modello (V1).

## "Aggiornamento non riuscito"

Lo ZIP per Windows, il tar.gz per Linux e la versione Switch della 1.0.0 richiedono [un aggiornamento a mano](/docs/update).

## Android rifiuta la nuova versione

Il nuovo APK deve avere la stessa firma di quello installato. Usa solo i file delle [versioni di questo progetto](/download).

## Non funziona ancora?

[Apri una segnalazione](${REPO_URL}/issues) con il tuo dispositivo, la versione e quello che hai fatto. Non allegare file del gioco o chiavi, per favore. Puoi anche chiedere su [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Domande frequenti", description: "Risposte brevi sul gioco, i file e il progetto.", body: `
## È un emulatore?

No. Il codice del gioco è stato tradotto in C e C++ in anticipo e compilato per ogni sistema. Mentre giochi non viene tradotto nulla.

## Il gioco è incluso?

No. Ti serve la tua copia legale: il \`.pkg\` e il \`.rap\` dell'edizione europea.

## È gratis?

Sì. Il codice del progetto è aperto, con licenza MIT.

## È ufficiale?

No. È un progetto di un fan, senza legami con SEGA, Sonic Team o Sony.

## Quali lingue ha?

Sedici, nel launcher e nel gioco. Le traduzioni che l'originale non aveva non sono state riviste da madrelingua.

## Mi serve un account?

No. Serve solo per sincronizzazione, classifiche, amici e comunità.

## Perdo il salvataggio quando aggiorno?

No. Salvataggi e impostazioni sono separati dal programma.

## Funziona su iPhone o Mac?

No. Ci sono versioni per Windows, Linux, Android e Nintendo Switch.

## C'è una versione per telefoni Android a 32 bit?

No. Servono un processore ARM a 64 bit, Android 10 e Vulkan.

## Posso aiutare?

Sì. [Pull request e segnalazioni](${REPO_URL}) sono benvenute, e anche le revisioni delle traduzioni.` },
    { slug: "technical", title: "Documenti tecnici", description: "Dove leggere dei runtime, del renderer, della compilazione e del server.", body: `
Questi documenti sono nel repository, in inglese.

## Il gioco

- [Come compilare](${doc("BUILDING.md")})
- [Che cosa è stato provato e che cosa no](${doc("DEVELOPMENT_STATUS.md")})
- [Ritmo dei fotogrammi](${doc("docs/FRAME_TIMING.md")}): come la velocità del gioco è stata separata dai fotogrammi al secondo
- [60 FPS per un livello intero](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): la schermata delle impostazioni dentro il gioco
- [I file che servono all'importazione](${doc("docs/KEYS.md")}) e perché
- [Avvisi di terze parti](${doc("THIRD_PARTY_NOTICES.md")})

## Il resto

- [Server online](${SERVER_REPO_URL}), in Rust
- [ps3recomp](${PS3RECOMP_URL}), gli strumenti da cui è nato il runtime` },
  ],
  legal: { title: "Note legali", description: "Sonic 4 Episode I Recompiled è un progetto indipendente di un fan. Proprietà, licenze e contatti.", body: `
## Un progetto indipendente

Sonic 4 Episode I Recompiled è fatto da un fan. Non è affiliato, autorizzato, sponsorizzato o approvato da SEGA, Sonic Team, Sony Interactive Entertainment o Nintendo.

## Nomi e grafica

*Sonic the Hedgehog* e *SEGA* sono marchi di SEGA Corporation. *PlayStation* e *PS3* sono marchi di Sony Interactive Entertainment. *Nintendo Switch* è un marchio di Nintendo. Gli altri nomi appartengono ai rispettivi proprietari.

Il gioco, i personaggi, la musica e la grafica appartengono a SEGA. I video e le immagini di questo sito sono stati registrati dal progetto e servono solo a presentarlo.

## Che cosa viene distribuito

I pacchetti non contengono file del gioco, licenze o chiavi della PlayStation 3. Per giocare, ognuno usa la propria copia legale.

## Licenze

Il codice scritto per il progetto ha la [licenza MIT](${doc("LICENSE")}). Gli altri componenti mantengono [le proprie licenze](${doc("THIRD_PARTY_NOTICES.md")}). I caratteri di questo sito, Kanit, Exo 2 e Inter, sono sotto SIL Open Font License.

## Icone delle piattaforme

Tux, la mascotte di Linux, è stato creato da Larry Ewing (lewing@isc.tamu.edu) con The GIMP. Il robot Android è riprodotto da un'opera creata e condivisa da Google e usato secondo i termini della [licenza Creative Commons 3.0 Attribuzione](https://creativecommons.org/licenses/by/3.0/). Le icone di Windows e Nintendo Switch sono state disegnate per questo sito e non sono i loghi di quei marchi.

## Titolari dei diritti

Se qualcosa qui riguarda i tuoi diritti, [apri una segnalazione](${REPO_URL}/issues).` },
  privacy: { title: "Privacy", description: "Che cosa conservano di te questo sito e il server online, per quanto tempo e come eliminarlo.", body: `
## Visitare il sito

Non ci sono pubblicità, analisi del traffico o script di terze parti. L'elenco delle versioni viene da GitHub, ma lo chiede il server di questo sito, non il tuo browser. Un download va direttamente a GitHub.

## Cookie

Scegliere una lingua nel menu salva la scelta. L'accesso ne crea altri quattro, tutti necessari alla sessione. Fino ad allora non ce ne sono.

| Cookie | Che cos'è |
|---|---|
| \`s4_lang\` | la lingua che hai scelto, per un anno |
| \`s4_access\` | la tua sessione, per 15 minuti |
| \`s4_refresh\` | rinnova la sessione, fino a 60 giorni |
| \`s4_device\` | un numero casuale per questo browser, così un nuovo accesso non aggiunge un altro dispositivo |
| \`s4_signed_in\` | dice alla pagina che c'è una sessione |

Gli script possono leggere solo l'ultimo. Uscire elimina la sessione, non la lingua o il numero del dispositivo.

## Il tuo account

L'account appartiene al server online del progetto ed è lo stesso del launcher e del gioco. Questo sito non ha un database proprio.

| Che cosa si conserva | Per quanto tempo |
|---|---|
| Nome utente, e-mail, una forma protetta della password (Argon2id) | finché non elimini l'account |
| Dispositivi collegati | finché non vengono rimossi |
| Accessi, senza l'indirizzo IP | 90 giorni |
| Salvataggi sincronizzati | gli ultimi 50, finché non li elimini |
| Obiettivi, risultati, recensioni | finché non elimini quelli o l'account |
| A che cosa stai giocando ora | solo il momento presente, senza cronologia |
| Segnalazioni di problemi inviate dal launcher | 180 giorni |

La tua e-mail non viene mai mostrata agli altri giocatori. Che cosa vedono gli amici e gli altri si sceglie nel [tuo account](/account#settings).

## Eliminare tutto

In [Il mio account, Impostazioni](/account#settings), *Elimina il mio account* cancella l'account e ciò che gli appartiene. Le risposte scritte da altri sotto i tuoi commenti restano, senza il tuo nome né il tuo testo. I registri di moderazione e degli eventi dell'account vengono conservati. I salvataggi sui tuoi dispositivi non vengono toccati.` },
};
export default it;
