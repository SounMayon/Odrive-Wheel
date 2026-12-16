# ODrive-Wheel — rapport d’analyse comparative et plan d’intégration

**État : analyse pré-intégration terminée avant toute modification; intégration achevée.** Voir le [rapport final](</G:/O-W/FINAL/INTEGRATION_REPORT.md>) pour les choix réalisés, les changements et la validation.  
**Périmètre :** dépôts locaux de `G:\O-W`, lecture seule pendant cette phase.  
**Règle réseau :** aucune commande Git distante ni requête réseau n’a été utilisée.

## 1. Sources examinées

| Source | Branche locale / HEAD | État observé avant intégration | Fichiers suivis (hors gitlink) |
|---|---|---|---:|
| `EAGABRIEL` | `main`, `a408ab2` | propre | 632 |
| `ADDD` | `main`, `6da6817` | `patches/` non suivis, présents dans la source | 705 |
| `ADDD-Patched` | `HEF4021B`, `df54c8f` | gitlink OpenFFBoard signalé modifié à cause de fichiers générés non suivis dans le sous-module | 717 |

Les trois dépôts ont le même gitlink OpenFFBoard `ac68fba43ece5a33b596af1e1ee3111e9113418f` (tag local v1.17.0). Les fichiers générés déjà présents dans le sous-module de `ADDD-Patched` sont préexistants et ne seront pas nettoyés. Aucun répertoire source n’a été modifié.

## 2. Historiques locaux

Les historiques partagent l’ancêtre `a2beb5cfc9e42a103f42e0aa1cb5e2b8daf5c6a2` (26 septembre). Les commits en commun observés sont 132; EAGABRIEL contient 137 commits de l’ensemble commun, ADDD 232.

Après l’ancêtre commun, les évolutions suivent des axes différents :

- **EAGABRIEL** : cinq commits de première ligne, dont le retrait de PitHouse, puis v1.1.4 et ses corrections FFB, OscillationGuard, démonstration mains libres et nettoyage documentaire. HEAD `a408ab2`.
- **ADDD** : douze commits de première ligne axés sur outillage et configuration : environnement de développement, protection des écritures Flash, squelette de service série, ordre de sauvegarde EEPROM, éditeur de lecture, sorties ASCII, éditeur d’alimentation/frein, capabilities, snapshots, diagnostics et documentation. HEAD `6da6817`.
- **ADDD-Patched** : dérivé d’ADDD; commit `ef8d458` pour la chaîne HEF4021BT, puis documentation et schémas/captures de câblage, jusqu’à `df54c8f`.

Cela ne justifie pas une fusion de branches : EAGABRIEL est le socle plus récent pour le comportement moteur/FFB à préserver, tandis qu’ADDD et le fork contiennent des ajouts ciblés à porter.

## 3. Comparaison des contenus

Les nombres ci-dessous comparent les fichiers suivis du répertoire de travail par chemin relatif et SHA-256; le gitlink commun est compté séparément.

| Comparaison | Identiques | Différents au même chemin | Présents seulement à gauche | Présents seulement à droite |
|---|---:|---:|---:|---:|
| EAGABRIEL ↔ ADDD | 563 | 48 | 21 | 94 |
| EAGABRIEL ↔ ADDD-Patched | 559 | 52 | 21 | 106 |
| ADDD ↔ ADDD-Patched | 691 | 14 | 0 | 12 |

Les écarts ne sont pas uniquement des renommages. Les changements se concentrent dans le firmware `Odrive-Wheel`, le configurateur Web, les outils de configuration et SimHub. Le sous-module OpenFFBoard est au même commit dans les trois sources; on conservera toutefois le contenu embarqué d’EAGABRIEL comme référence.

### EAGABRIEL — fonctions de référence à garder

- `AxisSafety` : validation des plages d’axe, couples et facteurs non finis ou invalides.
- `OscillationGuard` et son raccordement à `ffb_task.cpp` : détection du shimmy mains libres, réduction du FFB de jeu et amortissement borné par le couple utilisateur.
- `EffectsCalculator` : protection de l’état, synchronisation des filtres et temps d’effet robuste quand la lecture est en pause.
- `HidFFB` : copies de rapports vérifiées, bornes de parsing et traitement d’état/actionneur durci.
- Chaîne FFB, filtres/EQ, contrôles moteur, protections ODrive et tâches de la version v1.1.4.
- Valeurs moteur `ADR_MOTOR_FF_FLAGS` / `ADR_MOTOR_BEMF_HZ_X10`, ainsi que les valeurs EEPROM propres à EAGABRIEL.
- Paramètres `DRV_GATE_CURRENT` et `BOOT_DELAY_MS` du Makefile.
- Interface Web, télémetrie et fonctions SimHub EAGABRIEL, dont l’action « Zero wheel ».

Les différences correspondantes dans ADDD sont plus anciennes ou ne comprennent pas ces protections. Aucun fichier complet de ces zones ne sera remplacé par une version ADDD.

### ADDD — ajouts candidats

- **Protection Flash** : empêche les opérations Flash runtime quand un axe est armé, demandé ou actif; bloque aussi l’armement pendant une écriture. Candidat à porter après comparaison des chemins d’écriture EAGABRIEL, notamment sauvegardes FFB, GPIO, EEPROM et NVM ODrive.
- **Service de configuration série** : propriétaire unique du port COM, commandes ordonnées, arrêt prioritaire, resynchronisation par identifiants, catalogue de paramètres, édition limitée aux propriétés sûres et vérification des capabilities. Candidat, avec adaptateur vers le plugin SimHub EAGABRIEL pour éviter deux propriétaires du même port.
- **Capabilities, snapshots, comparaisons, diagnostics et rapports** : additions utiles côté configuration. Les snapshots documentés ne sont pas des sauvegardes complètes et ne couvrent pas les effets, GPIO, FFB ou Flash; l’interface devra le dire clairement.
- **Sorties ASCII** : ADDD corrige les contrôles de longueur et le format des nombres par rapport à la version EAGABRIEL. Le chemin robuste « tout ou erreur » et le tampon plus grand sont candidats; le formatage flottant newlib-nano doit être vérifié sur cible avant d’annoncer sa prise en charge.
- **Éditeurs alimentation/frein et propriétés en lecture seule** : port sélectif possible si les capabilities sont présentes; conserver les commandes et garde-fous existants d’EAGABRIEL.
- **Interface Web** : la base EAGABRIEL est conservée. Seuls les contrôles et états nécessaires aux ajouts sélectionnés seront intégrés.

Les commits/outils/packages ADDD sans usage firmware ou dépendance démontrée seront écartés plutôt que copiés par défaut.

### ADDD-Patched — HEF4021BT

Le code réel du fork et ses deux patches ont été examinés; ils ajoutent la lecture de trois registres HEF4021B en cascade, les commandes série, les états raw/filtré, la fusion des boutons HID, le stockage du masque, l’option GPIO6, les contrôles Web et SimHub, ainsi que la documentation. Le patch ne sera pas appliqué tel quel.

La note locale `docs/hef4021bt/24Bits-out.md` fixe le câblage demandé : DATA sur MISO, CP sur SCK, PL sur GPIO6, masse commune, alimentation 3,3 V et résistance série 1 kΩ entre Q7 du troisième registre et MISO. Le mapping des boutons est déjà validé par l’utilisateur et ne sera pas redéfini.

Le datasheet local HEF4021B confirme le chargement parallèle avec PL actif à l’état haut et le décalage sur les fronts montants de CP lorsque PL est bas. L’arbitre du fork borne la fréquence avec le prescaler 64 (environ 656 kHz sur l’horloge SPI concernée) et laisse PL haut après lecture. La lecture cible de 24 bits pourra reprendre cette séquence, mais devra être déclenchée hors de la tâche FFB et conserver un échantillon uniquement si les trois octets sont reçus.

## 4. Risques détectés avant toute modification

### Collision EEPROM avérée

EAGABRIEL utilise déjà `0x0275` pour `ADR_MOTOR_FF_FLAGS` et `0x0276` pour `ADR_MOTOR_BEMF_HZ_X10`. ADDD-Patched affecte exactement ces deux adresses à `ADR_T300_MASK_LO/HI`. Une copie directe des constantes ou des valeurs pourrait interpréter le masque boutons comme des réglages moteur et perdre des paramètres EAGABRIEL.

Le firmware EAGABRIEL reformate actuellement l’EEPROM entière lorsque le cookie de version diffère. L’en-tête indique EAGABRIEL v4, tandis que le fork patched utilise v5. Une simple hausse de version détruirait donc les paramètres sauvegardés. Il faut définir une migration explicite des cookies EAGABRIEL/ADDD v4 et Patched v5, préserver les valeurs connues, déplacer les masques vers des adresses libres (candidat `0x0277/0x0278`) et initialiser les champs moteur EAGABRIEL à leurs valeurs sûres pour une ancienne EEPROM v5. La migration sera couverte par des tests de données simulées avant toute validation matérielle.

### Arbitrage SPI et chaîne FFB

Le fork appelle la lecture HEF depuis `ffb_task.cpp`; une lecture HAL bloquante avec timeout peut suspendre le tick FFB. La lecture devra donc être une tâche basse priorité autour de 5 ms, avec transfert court (3 octets) et publication atomique d’un état stable vers HID.

L’arbitre EAGABRIEL protège son transfert polled avec `in_transfer_`, tandis que `transfer_async()` met en file puis peut démarrer un transfert DMA sans respecter ce verrou. La fonction HEF du fork vérifie que la file est vide, mais la vérification et le démarrage asynchrone ne sont pas atomiques avec l’entrée en lecture HEF. Il faut fermer cette course dans l’arbitre lui-même, s’assurer que CSn AS5047P est désactivé pendant PL/CP, restaurer la configuration SPI de manière sûre et ne jamais réinitialiser HAL/Msp dans le chemin FFB. En cas d’arbitrage occupé ou d’erreur, conserver la dernière lecture complète et signaler l’échec; ne pas publier de mot partiel.

La résistance 1 kΩ limite le courant de conflit, mais ne constitue pas un isolateur logique. La coexistence avec la sortie MISO AS5047P doit donc être observée matériellement, CSn haut, avant de déclarer la sécurité électrique validée.

### Dépendances/outils

`build-local.ps1` peut appeler `git submodule update`, télécharger des fichiers avec `Invoke-WebRequest` ou installer des paquets Python. Il ne sera exécuté qu’après neutralisation locale de ces voies réseau dans la copie `FINAL`, avec les dépendances déjà présentes et `-SkipSubmoduleInit`. Le script de la source ne sera pas altéré. La compilation utilisera `C:\msys64\ucrt64\bin` explicitement et les options du script existant.

## 5. Plan d’intégration proposé

1. **Point de restauration** : copier intégralement EAGABRIEL vers `G:\O-W\FINAL`, git local inclus; vérifier les empreintes des fichiers source avant/après copie. Les trois sources restent intactes.
2. **Protection de la base** : garder le sous-module, FFB, sécurité moteur, protections, Makefile, interface et plugin SimHub EAGABRIEL. Porter par petits changements, sans remplacement de fichiers de référence.
3. **Flash guard** : comparer chaque chemin d’écriture ADDD au code EAGABRIEL; ajouter la garde aux chemins runtime compatibles, conserver le comportement de sauvegarde/NVM actuel et vérifier qu’aucun chemin boot sûr n’est bloqué.
4. **Série et outils** : porter capabilities, catalogue et contrôles sûrs; intégrer un propriétaire unique COM dans le plugin EAGABRIEL. Ajouter snapshots/diagnostics seulement avec leur périmètre et leurs limites documentés. Garder l’interface Web EAGABRIEL et y ajouter uniquement les contrôles compatibles.
5. **HEF4021BT** : ajouter GPIO6 et le mode HEF sans modifier le mapping; corriger d’abord l’arbitrage SPI. Lire les 24 bits à ≤1 MHz dans une tâche séparée, filtrer/publiquer un état cohérent, préserver l’état brut, intégrer HID/SimHub et les commandes série/Web.
6. **Persistance** : attribuer de nouvelles adresses au masque, définir une migration EEPROM v4/v5 testable et transactionnelle; valider les valeurs EAGABRIEL moteur/FFB avant et après.
7. **Sorties ASCII** : intégrer les corrections de capacité et de format seulement si les tests host et la compilation cible sont compatibles avec la toolchain présente.
8. **Validation locale** : tests host existants et ajoutés, JavaScript/SimHub si les dépendances locales le permettent, audit des commandes série et de tous les appels SPI/Flash, puis compilation complète via le script local durci. Les essais électriques et fonctionnels sur MKS/AS5047P/HEF restent des essais matériels à faire sur la carte.
9. **Rapport final** : répertorier les fichiers réellement changés/ajoutés/supprimés dans FINAL, les ajouts écartés et pourquoi, résultats de tests/build, comparaison des fonctions EAGABRIEL, limites et plan d’essais matériels.

## 6. Décision après intégration

La base EAGABRIEL a été conservée; l’analyse a conduit à une intégration ciblée plutôt qu’à une fusion de branches. Le firmware HEF4021BT, l’arbitrage SPI sérialisé, la garde Flash ADDD et une migration EEPROM Patched v5 vers le layout EAGABRIEL v4 ont été ajoutés dans la copie `G:\O-W\FINAL`. Les protections FFB EAGABRIEL restent en place. Le service série, les capabilities, le catalogue et les écrans de configuration ADDD n’ont pas été copiés, car leur raccordement exige de remplacer l’actuel propriétaire SimHub du port COM; un montage en parallèle créerait des accès concurrents. Le lecteur HID SimHub EAGABRIEL expose déjà les 32 bits de boutons nécessaires.

La compilation complète via `build-local.ps1` et le build Release du plugin SimHub ont réussi avec les dépendances locales déjà présentes. Les tests locaux de garde Flash, migration simulée, AxisSafety, FFB, JavaScript Web et le smoke test du parseur HID SimHub passent. Le build du plugin garde un avertissement de référence `System.IO.Ports` non résolue. Aucune validation sur MKS XDrive Mini ou matériel AS5047P/HEF n’a été faite; la liste des vérifications restantes figure dans le rapport final.
