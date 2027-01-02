<div align="center">

# YaMD

**Éditeur Markdown de bureau natif en C99 · Typora comme référence fonctionnelle**

Ouvrir et écrire, le balisage s'efface tout seul, les fichiers restent du Markdown brut.

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · [한국어](README.ko.md) · [Deutsch](README.de.md) · **Français** · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **Développement précoce (v0.3.23, état au 2027-01-01).** Des paquets d'installation sont disponibles pour Windows x64, macOS arm64 et Linux x86_64 ; l'édition principale, l'espace de travail, l'export/import et les préférences sont utilisables, et la mise à jour automatique dans l'application ne prend en charge que Windows. L'édition source, les instantanés de référence, les tests de fuzzing sur 100 millions de cas et la validation visuelle des formules/diagrammes (M7) sont terminés ; la vérification manuelle avec les logiciels de référence (M9) et la validation des objectifs de performance/stabilité 1.0 restent en cours. Les fonctions et le comportement peuvent évoluer.

## Téléchargement et installation

Récupérez la dernière version dans [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest) :

| Fichier | Description |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Installateur Windows 10 1809+ / 11 x64 : installe dans `%LOCALAPPDATA%\Programs\YaMD` (sans droits administrateur), crée un raccourci menu Démarrer, un raccourci bureau optionnel et un désinstalleur ; n'enregistre pas d'association `.md` |
| `YaMD-0.3.23-win64-portable.zip` | Version portable Windows : dézippez et lancez `yamd.exe` directement |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64 (Ubuntu 20.04+ etc.) : `sudo apt install ./yamd-0.3.23-Linux-x86_64.deb` installe `/usr/bin/yamd`, l'entrée `.desktop` et les icônes PNG/SVG |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Archive portable Linux x86_64 : dézippez et lancez `usr/bin/yamd` ; inclut l'entrée de bureau, les icônes et la documentation |
| `YaMD-0.3.23-macOS-arm64.dmg` | Image disque macOS 12+ Apple Silicon : glissez `YaMD.app` dans Applications ; signée ad-hoc, clic droit → Ouvrir au premier lancement |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | Archive portable macOS 12+ Apple Silicon : lancez `bin/yamd` ou `YaMD.app/Contents/MacOS/yamd` |

Les deux paquets Windows embarquent `vcruntime140.dll`. v0.1.0 n'a pas de mécanisme de mise à jour, il faut passer manuellement à 0.3.23 ; depuis 0.2.0, les mises à jour se vérifient et s'installent dans l'application sous Windows. Linux/macOS nécessitent un téléchargement manuel pour les mises à niveau ; toutes les publications disposent d'un digest SHA-256 vérifiable.

## Qu'est-ce que YaMD

YaMD est un éditeur Markdown de bureau écrit en C99 sur [CUI](https://github.com/yappologistic/CUI). Il prend Typora 1.14.18 comme référence fonctionnelle et vise à conserver « ouvrir et écrire, le balisage s'efface, les fichiers restent des fichiers ordinaires » tout en faisant de la vitesse de démarrage, de l'empreinte mémoire et de la stabilité des exigences strictes.

Il n'embarque pas de moteur de navigateur, ne reste pas en arrière-plan et ne collecte aucune télémétrie ; hormis le téléchargement unique dans le cache local des images distantes référencées par un document, il n'effectue aucune requête réseau (sauf vérification manuelle ou mise à jour automatique activée). Les documents restent du texte brut sur le disque ; la mise en page, le curseur et la sélection découlent de la source, donc l'enregistrement ne perd aucune mise en forme.

**Pour** : les personnes qui écrivent manuscrits, articles, documentation technique et bases de connaissances dans des dossiers locaux ; celles qui migrent de Typora sans convertir fichiers ni thèmes ; celles qui attachent de l'importance au démarrage rapide et à la fluidité sur de gros documents.

**Pas pour** : mobile, web, synchronisation cloud/comptes, extensions chargeant du code natif, scripts embarqués dans les documents, télémétrie.

## Ce qui fonctionne aujourd'hui

| Domaine | Fonctionnalités livrées |
|---|---|
| Écriture | Édition WYSIWYG (états rendu / déployé / édition), vue source, lecture seule ; aperçu dérivé de la source ; enregistrement automatique, instantané de récupération toutes les 10 s, détection des modifications externes et alerte de conflit avant enregistrement, récupération après plantage |
| Markdown | Les 652 exemples CommonMark 0.31.2 passent ; tableaux GFM, listes de tâches, barré, liens automatiques, tagfilter ; extensions Typora : Front Matter, encadrés, indice/exposant et surlignage, emoji, notes de bas de page, sommaire |
| Tableaux et blocs de code | Création/édition de tableaux, navigation entre cellules, ajout/suppression de lignes et colonnes, largeur de colonne par glisser, réordonnancement lignes/colonnes, barre d'outils au survol et poignées ; coloration syntaxique des blocs clôturés (30+ langages intégrés, session incrémentale ligne par ligne et calcul en arrière-plan par lots, numéros de ligne, retour à la ligne, saisie et complétion du langage, grammaires personnalisées et couleurs de thème) |
| Images | Insertion, redimensionnement, mise à jour des références, emplacement d'image cassée et intégration corbeille ; images locales et distantes en cache ; PNG (Wuffs), JPEG (libjpeg-turbo), WebP, AVIF (dav1d), SVG (resvg), GIF/BMP/TGA ; préréglages d'envoi et envoi annulable |
| Formules et diagrammes | Composition des formules (fractions, racines, matrices, numérotation et `\ref`) et des diagrammes (organigrammes, diagrammes de séquence), rendus en lecture, à l'export PDF, à l'export image et à l'export HTML (SVG en ligne) ; édition interactive encore en cours |
| Fichiers et espace de travail | Onglets multiples réordonnables, confirmation avant fermeture d'un onglet non enregistré, restauration de session et d'état de fenêtre, barre latérale arbre de fichiers / liste de fichiers / plan / recherche / liens entrants, ouverture rapide (`Ctrl+P`), nouvelle fenêtre, actions sur l'arbre (nouveau/renommer/dupliquer/corbeille/copier le chemin/afficher dans le gestionnaire de fichiers), ligne de commande `--new` / `--reopen-file` / `--new-window` |
| Export et import | Export HTML, PDF, images PNG/JPEG, DOCX, ODT, RTF, ePub, LaTeX, MediaWiki avec options d'export, travail en arrière-plan et annulation, découpe de sélection, menu d'export personnalisé et export par commande externe ; import intégré HTML, LaTeX, DOCX, ePub, OPML, reStructuredText, Org, MediaWiki, DokuWiki, Textile |
| Personnalisation et localisation | Neuf sections de préférences (General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts) ; raccourcis personnalisés (`keybindings.jsonc`) avec détection de conflits ; paires automatiques et ponctuation intelligente ; fichiers de thème `themes/` (sous-ensemble CSS, cascade `<thème>.css` → `base.user.css` → `<thème>.user.css` et rechargement à chaud) ; chinois simplifié et anglais intégrés (693 chaînes), packs de langue `<dossier config>/lang/<id>.json` et choix automatique selon la langue du système |
| Mise à jour automatique | **Help > Check for Updates...** vérifie GitHub Releases et affiche les notes de version, la progression et l'annulation ; l'installateur est vérifié par le condensé SHA-256 de l'actif puis écrit atomiquement ; **Restart and Install** quitte, installe silencieusement et redémarre (Windows). La vérification au démarrage s'active dans Preferences > General (désactivée par défaut) |

## Mise à jour automatique

- La vérification au démarrage est désactivée par défaut ; activez **Preferences > General > Check for updates automatically**. Une fois activée, elle vérifie discrètement au démarrage et ne prévient qu'en présence d'une version plus récente ; à jour ou en cas d'échec, elle reste silencieuse.
- Vérification manuelle : **Help > Check for Updates...**. La boîte de dialogue couvre : vérification, à jour, nouvelle version (notes de version), progression/annulation du téléchargement, prêt à redémarrer pour installer, erreur avec nouvelle tentative.
- Le programme de mise à jour privilégie l'actif `*setup.exe` de la release et ignore le zip portable ; l'actif doit porter un condensé SHA-256 (champ GitHub `digest`). Taille et SHA-256 sont vérifiés après téléchargement ; en cas d'échec l'ancien fichier n'est jamais écrasé. Les releases sans condensé sont refusées.
- L'installation silencieuse passe par un script d'assistance PowerShell distinct : il attend la fin du processus courant, lance l'installateur avec `/S`, puis relance `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`. Les builds macOS/Linux signalent que la plateforme n'est pas prise en charge.

## Plateformes et prérequis

| Plateforme | État |
|---|---|
| Windows 10 1809+ / 11 x64 | Installateur et paquet portable ; édition complète, export, import et mise à jour automatique |
| macOS 12+ (Apple Silicon) | Paquets `.dmg` et `.tar.gz` (bundle `.app` avec icône icns) ; édition, export et import complets ; pas de mise à jour automatique |
| Linux x86_64 (Ubuntu 20.04+) | Paquets `.deb` et `.tar.gz` (entrée de bureau et icônes) ; édition, export et import complets ; pas de mise à jour automatique |

## Qualité et vérification

- Suite de tests : `yamd_tests` en local **533 cas / 44 012 vérifications, toutes réussies** (les nombres évoluent avec le développement).
- Analyse : CommonMark 0.31.2 **652/652** ; tests de grappes de graphèmes UAX #29 ; 10 millions d'itérations de fuzzing texte et 1 million de fuzzing du modèle d'édition ; immersion ASan de 24 h (86 503,7 s cumulées / 163,15 millions d'opérations, aucune assertion en échec, aucun rapport de sanitizer).
- Performance : seuils numériques pour le démarrage à chaud, la première image, l'édition/ouverture/enregistrement de gros documents, l'export et le défilement ; outils et références dans `tools/bench/` et `tests/data/`.
- CI : compilation et tests Windows MSVC, Linux GCC/Clang, macOS Clang, plus builds avec sanitizers et seuils de performance ; le flux de publication construit, vérifie et téléverse les paquets des trois plateformes vers GitHub Releases.

Ce sont les relevés actuels de l'espace de travail ; voir [docs/05-nfr.md](docs/05-nfr.md) et `docs/verification/` pour les critères 1.0 et les preuves.

## Principes de conception

1. **Les fichiers sont les données.** Les documents restent du texte brut sur le disque ; pas de base privée, aucune modification non demandée.
2. **La source est l'unique vérité.** Mise en page, curseur et sélection dérivent des offsets source ; chaque action est une transaction source annulable ; l'enregistrement ne perd aucune mise en forme.
3. **Ne jamais perdre ni corrompre les fichiers de l'utilisateur.** Sécurité des données d'abord, puis fonctions, performances, apparence.
4. **Ne jamais faire attendre.** Ouverture, saisie, défilement et recherche ne bloquent pas quand le document grandit ; le travail inachevé est découpé en arrière-plan.
5. **Ne pas peser sur le système.** Aucun processus résident, aucune modification des réglages système ; uniquement les E/S locales nécessaires et des actions réseau explicites.
6. **Mesuré vaut terminé.** Chaque fonction a des tests d'acceptation, chaque exigence non fonctionnelle un seuil numérique.

## Architecture

```text
Couche UI           shell · editor · render · ui_cui        (seule couche appelant CUI)
   ↓
Couche cœur         cmd · model · md · text · layout · font  (testable sans fenêtre)
   ↓
Couche services     file · workspace · io · search · config
   ↓
Couche plateforme   Win32 · Cocoa · X11 · polices · presse-papiers
```

| Choix | Approche | Pourquoi c'est important |
|---|---|---|
| Source comme unique vérité | Le modèle de document ne stocke que la source ; mise en page, curseur et sélection dérivent des offsets | Aucune perte de format à l'enregistrement ; annuler est une transaction source ; interopère avec les fichiers Typora |
| Table de morceaux + index de lignes ordonné | Texte original et inséré stocké en morceaux ; index reconstruit paresseusement après édition | L'édition ne déplace pas tout le document ; recherche de ligne logarithmique sur gros fichiers |
| Composition par fenêtre visible | Seuls les blocs proches de la zone visible sont analysés, composés et dessinés ; les autres utilisent des hauteurs estimées | Le coût par image est découplé de la longueur du document |
| Analyse et coloration incrémentales | Réanalyse des blocs modifiés par plage ; coloration du code incrémentale par bloc et par lots en arrière-plan | La latence de saisie ne croît pas avec la taille du document |
| C99 + CUI | CUI pour fenêtres, menus et onglets ; composition, éditeur et analyseur maison | Pas de Chromium/Node ; démarrage et surface de plantage maîtrisés |
| Enregistrement atomique | Fichier temporaire dans le même dossier → écriture → remplacement atomique ; instantané de récupération périodique | Une interruption ne corrompt jamais l'original |
| Architecture testable | Le cœur n'appelle pas CUI ; les tests injectent les entrées, relisent le rendu et capturent des fenêtres cachées | Tests de spécification, fuzzing et seuils CI automatiques |

Les composants tiers sont figés dans `third_party/` ; versions, licences et cibles de compilation dans [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Feuille de route

| Jalon | État |
|---|---|
| M0 base · M1 cœur texte · M2 analyse Markdown | Terminé (M1 fonctions et vérification terminées, acceptation finale en attente) |
| M3 composition/rendu · M4 WYSIWYG · M5 fichiers/espace de travail · M6 tableaux/code/images/préférences | L'essentiel est livré : composition de texte et rendu d'images, automate d'édition, chemin de commande et de validation IME, boucles fichiers/espace de travail, tableaux/coloration de code/interactions images, neuf sections de préférences et i18n |
| M7 formules/diagrammes · M8 efficacité d'édition | Noyau M7, édition source avec aperçu en direct, messages d'erreur, instantanés (300/60), 100 millions de fuzzing et validation visuelle humaine terminés. M8 paires automatiques et ponctuation intelligente livrées |
| M9 import/export · M10 personnalisation | Neuf formats d'export (images inclus), dix formats d'import intégrés, export par commande externe, raccourcis personnalisés, langues d'interface et packs de langue livrés ; revue manuelle M9 avec logiciels de référence en cours |
| M11 durcissement et publication | Installateur/portable Windows, `.app`/`.dmg` macOS, `.deb`/`.tar.gz` Linux, icône d'application/boîte À propos et mise à jour automatique Windows livrés ; mise à jour automatique Linux/macOS et durcissement restant à faire |

## Compilation et exécution

### Dépendances

- CMake 3.20 ou plus récent
- Compilateur C99 : MSVC 2022, GCC ou Clang
- Rust 1.89+ et Cargo : compile l'ABI C statique de resvg (`third_party/resvg-capi`)
- Linux : iconv (inclus dans glibc)
- Pas besoin de NASM/Meson/pkg-config : dav1d est compilé depuis des sources C, libjpeg-turbo désactive SIMD et utilise son ExternalProject
- Les tests nécessitent une police chinoise système : Microsoft YaHei sous Windows, PingFang sous macOS ; sur Linux minimal, installez `fonts-wqy-microhei` ou `fonts-noto-cjk`
- CUI et tous les décodeurs d'images sont figés dans `third_party/` ; aucune installation séparée ni connexion réseau nécessaire

### Windows (MSVC + Ninja)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Exécution

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Avec Ninja sous Windows, l'exécutable est `build\bin\yamd.exe` ; avec un générateur multi-configuration (Visual Studio), `build\bin\RelWithDebInfo\yamd.exe`.

Sur machine bruyante, `YAMD_TEST_TIMING=0` garde l'affichage des temps d'image sans verdicts P99/images perdues, `-DYAMD_BENCH_GATE=OFF` désactive les seuils de performance et `-DYAMD_SANITIZE=ON` active les builds sanitizers.

## Emplacements de configuration

- Configuration : `%APPDATA%\YaMD\config.jsonc` (`$XDG_CONFIG_HOME/yamd/config.jsonc` ou `~/.config/yamd/config.jsonc` sous Linux/macOS ; `YAMD_CONFIG` pour remplacer)
- Packs de langue : `<dossier config>/lang/<id>.json`
- Thèmes : `<dossier config>/themes/`
- Cache d'images : par défaut `<dossier config>/cache/images/`, modifiable dans les préférences ou via `image_cache_dir`
- Installateurs téléchargés : `<dossier config>/updates/`

## Structure du projet

```text
src/
  core/       cœur texte, modèle de document, analyseur Markdown, table de commandes, composition, polices, formules et diagrammes
  service/    E/S fichiers, réglages, thèmes, coloration syntaxique, décodage/cache d'images, import/export, mise à jour et SHA-256
  shell/      UI : coque de fenêtre, éditeur canvas, dialogue de mise à jour, préférences
  app/        cycle de vie, onglets, espace de travail et tâches d'arrière-plan
  support/    pools mémoire, horloge, journalisation, chemins et aides plateforme
tests/        tests unitaires, d'intégration, de spécification, d'interaction et fixtures
  data/       CommonMark 0.31.2, UAX #29, références de performance
tools/        benchmarks, jeux de données, fuzzing, packaging de release (NSIS) et tests de mutation
third_party/  CUI 1.6.0 et décodeurs d'images (versions figées)
docs/         produit, matrice de fonctions, interaction, architecture, NFR, TDD, risques et rapports de vérification
```

## Documentation

| Document | Contenu |
|---|---|
| [01 Périmètre produit](docs/01-product-scope.md) | Public, périmètre, non-objectifs, différences documentées avec Typora |
| [02 Matrice de fonctions](docs/02-feature-matrix.md) | Comparaison détaillée de 159 fonctions, priorités et jalons |
| [03 Interaction et disposition](docs/03-interaction-layout.md) | Structure de fenêtre, états d'affichage, menus et raccourcis |
| [04 Architecture et modèle de données](docs/04-architecture.md) | Couches, modèle de données, threads, lacunes CUI, thèmes et extensions |
| [05 Exigences non fonctionnelles](docs/05-nfr.md) | Seuils numériques de démarrage, latence, mémoire, stabilité et sécurité |
| [06 Plan TDD](docs/06-tdd-plan.md) | Séquences rouge-vert-refactor et critères d'acceptation par jalon |
| [07 Risques et priorités](docs/07-risks-and-priorities.md) | Règles de priorité, ordre de réduction, risques et parades |
| [Rapports de vérification](docs/verification/) | Progrès M0–M7, couverture, performance et comptes rendus d'acceptation |

Les identifiants de fonction sont `FR-domaine-n°`, non fonctionnels `NFR-domaine-n°`, de cas de test `TC-domaine-n°`, les jalons M0–M11. Voir [06 §6.3](docs/06-tdd-plan.md) pour la numérotation et les niveaux de test.

## Contribuer

Le projet est jeune et les interfaces comme la documentation évoluent vite. Avant de proposer une modification, lisez [04 §4.1](docs/04-architecture.md) et [06 §6.2](docs/06-tdd-plan.md), et assurez-vous que :

- `ctest` passe en local ;
- une correction de bug inclut un test qui échoue d'abord puis réussit ;
- la couche cœur n'appelle pas CUI ; les nouveaux appels UI à CUI vivent dans la couche d'adaptation `ui_cui`.

## Licence

YaMD est publié sous [licence MIT](LICENSE), Copyright (c) 2026 YaMD contributors. Vous pouvez l'utiliser, le modifier et le redistribuer librement, y compris à des fins commerciales, à condition que les copies conservent la mention de copyright et de licence. `third_party/cui/` est CUI 1.6.0 (commit figé `29d34e4`), également sous licence MIT ; sources, versions et licences des autres composants tiers dans [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md).

## Références

- [CUI](https://github.com/yappologistic/CUI) : fenêtres, contrôles, canvas dessiné sur mesure et interfaces de test
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/) : références d'acceptation de l'analyse Markdown
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0 : segmentation en grappes de graphèmes
- [Documentation Typora](https://support.typora.io/) : référence fonctionnelle
