import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const fr: Docs = {
  title: "Documentation", description: "Installer, mettre à jour et jouer à Sonic 4 Episode I Recompiled, avec les commandes, les fonctions en ligne et les réponses aux questions courantes.",
  lead: "Ce qu'il faut savoir pour jouer. Les documents techniques plus poussés sont dans le dépôt.",
  guides: [
    { slug: "install", title: "Installation et premier lancement", description: "Du téléchargement au premier acte, sur chaque plateforme.", body: `
## Avant de commencer

Il vous faut votre propre copie légale de l'édition européenne de *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`) : le \`.pkg\` du PSN et sa licence \`.rap\`. Aucune autre édition ne fonctionne.

[Téléchargez le paquet de votre système](/download), puis suivez la partie correspondante ci-dessous.

## Windows

1. Lancez l'installateur. Il installe le jeu pour votre utilisateur seulement. Avec le ZIP portable, extrayez-le simplement dans un dossier.
2. Ouvrez **Sonic 4 Recompiled** depuis le menu Démarrer, ou \`Sonic4RecompLauncher.exe\` dans le dossier.
3. Si Windows signale qu'une DLL est manquante, installez le [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage :** rendez-le exécutable avec \`chmod +x\` et ouvrez-le.
- **Debian, Ubuntu, Mint :** \`sudo apt install ./file.deb\`
- **Fedora :** \`sudo dnf install ./file.rpm\`. Prenez celui-ci sur Fedora : il apporte SPIRV-Cross, absent du système.
- **Portable :** extrayez le \`tar.gz\` et lancez \`Sonic4RecompLauncher\`.

## Android

Ouvrez l'APK sur l'appareil et autorisez l'installation quand Android le demande. Les nouvelles versions s'installent par-dessus l'ancienne.

## Nintendo Switch

Cette version est un homebrew. Votre console doit déjà pouvoir en lancer ; ce projet n'aborde pas cette partie.

1. Copiez le dossier \`switch\` du ZIP à la racine de la carte SD.
2. Copiez votre \`.pkg\` et votre \`.rap\` dans n'importe quel dossier de la carte.
3. Maintenez **R** en ouvrant n'importe quel jeu installé pour entrer dans le Homebrew Menu avec toute la mémoire. L'Album n'en donne pas assez.
4. Ouvrez **Sonic 4 Launcher**.

## Importer le jeu

1. Dans le launcher, choisissez un ZIP contenant le PKG et le RAP, ou les deux fichiers l'un après l'autre.
2. Restez connecté pour la première importation. Le launcher télécharge des fichiers publics du projet RPCS3, nécessaires pour lire le paquet. Les suivantes fonctionnent sans connexion.
3. Quand c'est terminé, appuyez sur **Jouer**.

Sur Windows, Linux et Android, le launcher peut ensuite mesurer votre appareil et choisir les graphismes.

## Où sont vos données

| Système | Dossier |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | le stockage privé de l'application |
| Switch | \`/switch/Sonic4Recompiled/game\` |

Sur Windows et Linux, désinstaller le programme conserve ce dossier. Sur Android, désinstaller l'application efface ses données.` },
    { slug: "update", title: "Mise à jour", description: "Mettez à jour depuis le launcher ou à la main, sans perdre vos sauvegardes.", body: `
Le launcher cherche les nouvelles versions sur GitHub, télécharge le paquet du format que vous utilisez et le vérifie avant de l'installer. Les réglages, les sauvegardes et le jeu importé ne font pas partie du paquet : ils restent en place.

## Par format

| Format | Ce qui se passe |
|---|---|
| Installateur Windows | Le launcher se ferme et lance le nouvel installateur. |
| ZIP Windows, tar.gz Linux | Les fichiers sont remplacés et le launcher se rouvre. |
| AppImage | Le fichier est remplacé. |
| .deb et .rpm | Votre système demande une autorisation. |
| Android | Android vous demande de confirmer le nouvel APK. |
| Switch | Les fichiers sont remplacés. Rouvrez le launcher. |

## Depuis la version 1.0.0

Le ZIP Windows, le tar.gz Linux et la version Switch de la 1.0.0 ne peuvent pas se mettre à jour seuls. Faites-le une fois à la main : extrayez le nouveau paquet, ou copiez le nouveau dossier \`switch\` par-dessus l'ancien.

## Préversions

Le launcher ne propose que les versions stables. Les versions expérimentales s'activent dans ses Paramètres.

## Avec RecompLauncher

Quand le jeu est lancé depuis RecompLauncher, les mises à jour viennent de là.` },
    { slug: "controls", title: "Commandes et mouvements", description: "Clavier, manettes, tactile, Drop Dash et Peel Out.", body: `
## Mouvements

Les noms sont ceux de la manette PlayStation 3. Le jeu affiche les icônes de la manette que vous tenez.

| Mouvement | Commande |
|---|---|
| Sauter | Croix ou Rond |
| Attaque téléguidée | sautez, puis Croix à nouveau |
| Spin Dash | maintenez Bas et appuyez sur Croix, puis relâchez Bas |
| Drop Dash | sautez, puis maintenez Carré jusqu'à l'atterrissage |
| Peel Out | maintenez Haut et appuyez sur Croix, puis relâchez Haut |
| Super Sonic | Triangle en l'air, avec les sept émeraudes et 50 anneaux |

Sur une manette Xbox, Croix est A et Carré est X.

## Clavier

| Touche | Bouton |
|---|---|
| Flèches | Croix directionnelle |
| Z | Croix |
| X | Rond |
| A | Carré |
| S | Triangle |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | menu rapide |

## Drop Dash et Peel Out

Les deux sont activés par défaut et aucun n'existait dans le jeu d'origine. Dans la page Jouabilité du launcher, **Jeu original** les désactive. Les mêmes options se trouvent dans le jeu, sous Aide et options, *Recomp Options*. Le Drop Dash peut aussi utiliser Croix.

Les résultats obtenus avec l'un des deux activé n'entrent pas dans les classements en ligne.

## Commandes par mouvement

L'étape spéciale a les commandes par mouvement de l'original : inclinez pour faire tourner le labyrinthe, relevez d'un coup sec pour sauter. Elles sont désactivées par défaut. Activez-les dans le jeu, dans Aide et options, Réglages, *Commandes de l'étape spéciale*.

Elles utilisent les Joy-Con et la manette Pro sur Switch, les capteurs du téléphone ou une manette sur Android, et les manettes à capteurs sur Windows et Linux. Pour l'instant, elles n'ont été testées à la main que sur une Switch avec les Joy-Con attachés et sur un téléphone.

## Menu rapide

Il s'ouvre pendant le jeu, met l'étape en pause et contient le panneau de performances et le retour au launcher.

| Système | Comment l'ouvrir |
|---|---|
| Windows, Linux | Échap, ou Start et Select ensemble |
| Android | MENU à l'écran, Retour, ou Start et Select ensemble |
| Switch | + et − ensemble, ou MENU à l'écran |

## Réglages

L'affectation des touches, la zone morte, la sensibilité et les vibrations sont dans le launcher. Android et Switch ont aussi des boutons tactiles, avec un éditeur pour leur place et leur taille.` },
    { slug: "online", title: "Compte et fonctions en ligne", description: "À quoi sert un compte, qui voit quoi et comment les résultats sont classés.", body: `
Le compte est facultatif. Sans lui, ou sans connexion, le jeu fonctionne comme d'habitude. Le serveur appartient à ce projet. Ce n'est pas le PSN et il n'utilise pas les comptes PSN.

## Ce qu'il apporte

- Votre progression sur tous vos appareils. Quand deux sauvegardes diffèrent, vous choisissez, et une copie de l'autre est conservée.
- Vos succès réunis au même endroit.
- Le menu Classements du jeu lui-même.
- Des avis et des commentaires, dans le launcher et [sur ce site](/community).
- Des amis, sur ce site, dans le launcher et dans le jeu.

## Créer un compte

[Créez-le ici](/register) ou dans le launcher. C'est le même compte. Confirmez ensuite votre e-mail avec le code que nous envoyons : il est nécessaire pour les demandes d'ami, les avis, les commentaires et les résultats classés.

## Plusieurs joueurs

Sur Windows, Linux et Android, un appareil peut garder plusieurs comptes, chacun avec sa sauvegarde et ses succès. Sur Switch, chaque utilisateur de la console a les siens.

## Amis

Un joueur devient votre ami après avoir accepté votre demande. Il vous faut son nom d'utilisateur exact. Vos amis peuvent voir que vous êtes en ligne, l'acte où vous êtes, depuis combien de temps, et quand vous avez joué pour la dernière fois. Vous pouvez désactiver chaque information, ou toutes, dans [votre compte](/account#friends).

## Classements

- Les résultats sont envoyés pendant que vous jouez connecté à votre compte. Ceux obtenus hors ligne attendent sur l'appareil.
- Les résultats obtenus avec le Drop Dash ou le Peel Out activé ne sont pas classés.
- Ils viennent de l'appareil de chaque joueur et ne peuvent donc pas être entièrement prouvés. Les résultats inhabituels attendent un modérateur.

## Ce qui est envoyé

Ce que vous voyez dans votre profil, votre sauvegarde quand la synchronisation est activée, et vos résultats. Les fichiers du jeu, les licences et les clés ne sont jamais envoyés. Voir [confidentialité](/privacy).` },
    { slug: "troubleshooting", title: "Dépannage", description: "Les problèmes connus et comment les résoudre.", body: `
## L'importation échoue

- Les fichiers doivent venir de l'édition européenne, \`NPEB00153\`, et le \`.rap\` doit correspondre à ce \`.pkg\`.
- La première importation demande une connexion Internet.

## Windows signale une DLL manquante

Installez le [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Le jeu ne démarre pas sous Linux

Lancez \`check-deps.sh\`, dans le dossier du \`tar.gz\`. Il indique ce qui manque. Sur Fedora, utilisez le \`.rpm\`.

## Écran noir sur Android

Les versions antérieures à la 1.1.0 peuvent rester noires sur certains téléphones, constaté sur une puce graphique Adreno récente. La version 1.1.0 corrige ce problème.

## Le jeu est lent

- Relancez les graphismes automatiques dans le launcher, ou choisissez une résolution plus basse.
- Les téléphones d'entrée de gamme restent sous 60 FPS. La vitesse du jeu ne change pas avec le nombre d'images par seconde.

## La version Switch se ferme ou ne s'ouvre pas

Ouvrez le Homebrew Menu en maintenant **R** au lancement d'un jeu, pas depuis l'Album. Seul le premier modèle (V1) a été testé.

## "Échec de la mise à jour"

Le ZIP Windows, le tar.gz Linux et la version Switch de la 1.0.0 ont besoin d'[une mise à jour à la main](/docs/update).

## Android refuse la nouvelle version

Le nouvel APK doit avoir la même signature que celui installé. N'utilisez que les fichiers des [versions de ce projet](/download).

## Toujours bloqué ?

[Ouvrez un ticket](${REPO_URL}/issues) avec votre appareil, votre version et ce que vous avez fait. Merci de ne pas joindre de fichiers du jeu ni de clés. Vous pouvez aussi demander sur [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Questions fréquentes", description: "Des réponses courtes sur le jeu, les fichiers et le projet.", body: `
## Est-ce un émulateur ?

Non. Le code du jeu a été traduit en C et C++ à l'avance, puis compilé pour chaque système. Rien n'est traduit pendant que vous jouez.

## Le jeu est-il inclus ?

Non. Il vous faut votre propre copie légale : le \`.pkg\` et le \`.rap\` de l'édition européenne.

## Est-ce gratuit ?

Oui. Le code du projet est ouvert, sous licence MIT.

## Est-ce officiel ?

Non. C'est un projet de fan, sans lien avec SEGA, Sonic Team ou Sony.

## Quelles langues sont disponibles ?

Seize, dans le launcher et dans le jeu. Les traductions absentes de l'original n'ont pas été relues par des locuteurs natifs.

## Me faut-il un compte ?

Non. Il sert seulement à la synchronisation, aux classements, aux amis et à la communauté.

## Vais-je perdre ma sauvegarde en mettant à jour ?

Non. Les sauvegardes et les réglages sont gardés à part du programme.

## Le jeu tourne-t-il sur iPhone ou Mac ?

Non. Il existe des versions pour Windows, Linux, Android et Nintendo Switch.

## Y a-t-il une version pour les téléphones Android 32 bits ?

Non. Il faut un processeur ARM 64 bits, Android 10 et Vulkan.

## Puis-je aider ?

Oui. Les [pull requests et les tickets](${REPO_URL}) sont les bienvenus, tout comme les relectures des traductions.` },
    { slug: "technical", title: "Documents techniques", description: "Où en savoir plus sur les runtimes, le moteur de rendu, la compilation et le serveur.", body: `
Ces documents se trouvent dans le dépôt, en anglais.

## Le jeu

- [Comment compiler](${doc("BUILDING.md")})
- [Ce qui a été testé, et ce qui ne l'a pas été](${doc("DEVELOPMENT_STATUS.md")})
- [Cadence des images](${doc("docs/FRAME_TIMING.md")}) : comment la vitesse du jeu a été séparée du nombre d'images par seconde
- [60 FPS sur un niveau entier](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}) : l'écran de réglages dans le jeu
- [Les fichiers nécessaires à l'importation](${doc("docs/KEYS.md")}) et pourquoi
- [Mentions des tiers](${doc("THIRD_PARTY_NOTICES.md")})

## Le reste

- [Serveur en ligne](${SERVER_REPO_URL}), en Rust
- [ps3recomp](${PS3RECOMP_URL}), la boîte à outils dont le runtime est issu` },
  ],
  legal: { title: "Mentions légales", description: "Sonic 4 Episode I Recompiled est un projet de fan indépendant. Propriété, licences et contact.", body: `
## Un projet indépendant

Sonic 4 Episode I Recompiled est réalisé par un fan. Il n'est ni affilié à SEGA, Sonic Team, Sony Interactive Entertainment ou Nintendo, ni autorisé, sponsorisé ou approuvé par eux.

## Noms et œuvres

*Sonic the Hedgehog* et *SEGA* sont des marques de SEGA Corporation. *PlayStation* et *PS3* sont des marques de Sony Interactive Entertainment. *Nintendo Switch* est une marque de Nintendo. Les autres noms appartiennent à leurs propriétaires.

Le jeu, ses personnages, sa musique et ses graphismes appartiennent à SEGA. Les vidéos et les images de ce site ont été enregistrées à partir du projet et ne servent qu'à le présenter.

## Ce qui est distribué

Les paquets ne contiennent ni fichiers du jeu, ni licences, ni clés PlayStation 3. Pour jouer, chacun utilise sa propre copie légale.

## Licences

Le code écrit pour le projet est sous [licence MIT](${doc("LICENSE")}). Les autres composants gardent [leurs propres licences](${doc("THIRD_PARTY_NOTICES.md")}). Les polices de ce site, Kanit, Exo 2 et Inter, sont sous SIL Open Font License.

## Icônes des plateformes

Tux, la mascotte de Linux, a été créé par Larry Ewing (lewing@isc.tamu.edu) avec The GIMP. Le robot Android est reproduit à partir d'une œuvre créée et partagée par Google et utilisé selon les termes de la [licence Creative Commons 3.0 Attribution](https://creativecommons.org/licenses/by/3.0/). Les icônes de Windows et de Nintendo Switch ont été dessinées pour ce site et ne sont pas les logos de ces marques.

## Ayants droit

Si quelque chose ici concerne vos droits, [ouvrez un ticket](${REPO_URL}/issues).` },
  privacy: { title: "Confidentialité", description: "Ce que ce site et le serveur en ligne conservent sur vous, pendant combien de temps, et comment l'effacer.", body: `
## Visiter le site

Pas de publicité, pas de mesure d'audience, pas de scripts tiers. La liste des versions vient de GitHub, mais c'est le serveur de ce site qui la demande, pas votre navigateur. Un téléchargement va directement à GitHub.

## Cookies

Choisir une langue dans le menu enregistre ce choix. Se connecter en ajoute quatre, tous nécessaires à la session. Avant cela, il n'y en a aucun.

| Cookie | Ce que c'est |
|---|---|
| \`s4_lang\` | la langue que vous avez choisie, pendant un an |
| \`s4_access\` | votre session, pendant 15 minutes |
| \`s4_refresh\` | renouvelle la session, jusqu'à 60 jours |
| \`s4_device\` | un nombre aléatoire pour ce navigateur, afin qu'une nouvelle connexion n'ajoute pas un autre appareil |
| \`s4_signed_in\` | indique à la page qu'une session existe |

Les scripts ne peuvent lire que le dernier. Se déconnecter supprime la session, pas la langue ni le numéro de l'appareil.

## Votre compte

Le compte appartient au serveur en ligne du projet : c'est le même que dans le launcher et le jeu. Ce site n'a pas de base de données propre.

| Ce qui est conservé | Pendant combien de temps |
|---|---|
| Nom d'utilisateur, e-mail, une forme protégée du mot de passe (Argon2id) | jusqu'à la suppression du compte |
| Appareils liés | jusqu'à leur retrait |
| Connexions, sans l'adresse IP | 90 jours |
| Sauvegardes synchronisées | les 50 dernières, jusqu'à ce que vous les supprimiez |
| Succès, résultats, avis | jusqu'à ce que vous les supprimiez, ou le compte |
| Ce à quoi vous jouez en ce moment | seulement l'instant présent, sans historique |
| Rapports de problème envoyés depuis le launcher | 180 jours |

Votre e-mail n'est jamais montré aux autres joueurs. Ce que voient vos amis et les autres joueurs se choisit dans [votre compte](/account#settings).

## Tout effacer

Dans [Mon compte, Réglages](/account#settings), *Supprimer mon compte* efface le compte et ce qui lui appartient. Les réponses écrites par d'autres sous vos commentaires restent, sans votre nom ni votre texte. Les traces de modération et d'activité du compte sont conservées. Les sauvegardes de vos appareils ne sont pas touchées.` },
};
export default fr;
