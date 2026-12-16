# Rapport final — intégration ODrive-Wheel

**État :** intégration locale achevée; compilation firmware complète réussie.  
**Copie de travail :** `G:\O-W\FINAL`  
**Base :** `EAGABRIEL`, HEAD `a408ab2`; ADDD `6da6817`; ADDD-Patched `df54c8f`.  
**Réseau :** aucune opération réseau, Git distant ou publication n’a été effectuée.

## Résultat

Le firmware final part du dépôt EAGABRIEL et y ajoute le lecteur HEF4021BT, la protection des opérations Flash et la migration EEPROM nécessaires à l’intégration du fork Patched. L’arbitrage SPI existant a été renforcé afin de sérialiser le lecteur HEF avec les transferts synchrones et DMA. L’interface Web EAGABRIEL a reçu les commandes et contrôles HEF.

Les calculs FFB, effets, filtres, EQ, protections d’axe et HID de la base EAGABRIEL ont été conservés. Aucun remplacement complet de fichier FFB EAGABRIEL par une version ADDD ou Patched n’a été fait. Les vérifications locales n’ont révélé aucune régression connue; elles ne certifient pas le comportement électrique et temporel sur la carte réelle.

## Fonctionnalités intégrées

### Ajouts ADDD

- **Garde Flash runtime** : bloque les écritures/sauvegardes EEPROM et ODrive quand un axe est armé, demandé, actif, ou qu’une transition d’armement est en cours. L’armement est refusé tant que le stockage n’est pas initialisé ou qu’une opération Flash est en cours.
- **Protection des appels NVM** : les chemins de sauvegarde et d’effacement ODrive utilisent la garde. Les appels refusés sont propagés aux commandes et aux résultats de sauvegarde.
- **Diagnostics de garde** : compteurs de refus et état courant exposés pour identifier la raison d’un refus.
- Le démarrage de l’ADC conserve l’initialisation EEPROM anticipée d’EAGABRIEL; la garde ne laisse pas un stockage incomplet autoriser l’armement.

### HEF4021BT depuis ADDD-Patched

- Mode dédié sur GPIO6/PL, activation/désactivation, masque 24 bits, inversion logique et état brut/filtré.
- Lecture des trois octets via l’arbitre SPI existant, sur une tâche basse priorité avec intervalle minimum de 5 ms. Le chemin FFB ne lit pas le SPI; il ne fusionne que le dernier état publié.
- Configuration SPI en mode 1, bit de poids faible d’abord, prescaler 64 (environ 656 kHz sur l’horloge SPI visée). La séquence met PL haut pour charger les registres, le maintient 2 µs, le descend, attend 3 µs, lit les 3 octets puis remet PL haut. Un échantillon partiel ou échoué n’est pas publié.
- Réservation atomique du bus : transferts polled, lecture HEF et file DMA ne peuvent pas démarrer en concurrence. Le chemin polled conserve la configuration légère de registre EAGABRIEL et n’ajoute pas de réinitialisation HAL/Msp dans le chemin encodeur.
- État brut 24 bits conservé tel que reçu; masque, inversion et anti-rebond trois échantillons s’appliquent à l’état logique filtré. Les erreurs et succès sont comptés.
- Commandes série : `t300.enabled?`/`=0|1`, `t300.mask?`/`=valeur` (décimal ou `0x`), `t300.raw?`, `t300.state?`, `t300.stats?`; `gpio.6.mode=4` choisit le mode firmware HEF. La commande de sauvegarde existante persiste le masque et les réglages GPIO.
- L’interface Web EAGABRIEL ajoute le panneau HEF, les 24 cases du masque, l’activation, l’affichage hexadécimal brut/filtré, les indicateurs live et la sauvegarde EEPROM, avec textes PT/EN. Le mode UI affiché est adapté à sa numérotation existante et envoyé comme mode firmware 4.
- Intégration HID sans changer le schéma de rapport : les 24 états sont ajoutés aux bits HID 8 à 31. Le plugin SimHub EAGABRIEL publie déjà `ButtonsBitmask` et `Button01` à `Button32`; les bits HEF arrivent donc comme `Button09` à `Button32`. Le mapping physique validé par l’utilisateur n’a pas été modifié.

### Migration EEPROM Patched v5

EAGABRIEL et ADDD-Patched affectaient tous deux `0x0275`/`0x0276` à des valeurs différentes : paramètres moteur EAGABRIEL d’un côté, masque HEF v5 de l’autre. Une copie directe aurait corrompu le masque ou les réglages moteur.

- Le cookie de layout EAGABRIEL reste `0x0004`; il n’y a pas de hausse qui reformaterait les EEPROM v4 compatibles.
- Si le cookie Patched `0x0005` est détecté, le masque marqué valide est copié vers `0x0277`/`0x0278`, avec un marqueur de migration redémarrable à `0x0005` (adresse système libre distincte du cookie `0x0003`).
- Après vérification des destinations, les deux anciens slots sont remis à `0xFFFF` avant d’écrire le cookie EAGABRIEL v4. Ils reprennent ainsi leur sens de paramètres moteur avec les valeurs par défaut sûres.
- Une interruption pendant les écritures critiques peut être reprise au prochain démarrage; les autres valeurs EEPROM compatibles, dont les paramètres non conflictuels, restent en place. Le masque et le gain global sont inscrits dans la table de variables virtuelles.
- Si une étape critique échoue, le firmware garde le stockage non prêt et interdit armement et opérations Flash runtime. Les tests host simulent chacune des six écritures critiques défaillantes puis la reprise.

## Fonctionnalités ADDD volontairement écartées

- **`OdriveSerialService`, capabilities, Parameter Catalog, snapshots, comparaisons, diagnostics série et éditeurs de configuration/power-brake** : ADDD regroupe ces fonctions autour d’un propriétaire unique de port COM. EAGABRIEL utilise déjà son client série et son service de profils. Ajouter le service ADDD en parallèle risquerait une contention du port; remplacer proprement l’architecture nécessiterait de refactoriser et retester toutes les lectures, profils et commandes SimHub. Cette refonte n’était pas nécessaire au transfert HID du HEF; une copie partielle ajouterait un second chemin série. Les fichiers ADDD n’ont donc pas été copiés partiellement.
- **Améliorations de protocole/sorties ASCII non requises par le HEF** : aucun changement de format commun n’a été fait sans test de compatibilité des clients existants.
- **Anciennes versions FFB, GPIO, effets ou moteur** : exclues lorsqu’elles ne contenaient pas les protections et corrections présentes dans le HEAD EAGABRIEL. Les fichiers de référence n’ont pas été remplacés en bloc.
- **Code et dépendances sans usage vérifié** : non repris uniquement parce qu’ils existaient dans ADDD.

## Comparaison avec EAGABRIEL et protections conservées

Les fichiers et historiques ont été comparés avant la première modification; le détail des ancêtres et comptes par chemin figure dans [l’analyse de phase 1](</G:/O-W/PHASE1_ANALYSIS.md>). La copie finale a été créée depuis EAGABRIEL et les changements inspectés par diff.

- **FFB et effets :** `HidFFB`, `EffectsCalculator`, `Filters`, `EqCascade` et la chaîne de calcul EAGABRIEL sont conservés sans remplacement par ADDD. `ffb_task.cpp` reçoit uniquement l’initialisation/migration du stockage et le démarrage de la tâche HEF; le rapport HID réutilise le builder GPIO existant.
- **Sécurité d’axe et oscillation :** `AxisSafety`, `OscillationGuard`, ses limites de couple, les vérifications d’entrées invalides et le traitement FFB associé restent EAGABRIEL. Les changements moteur/axe ajoutent la réservation de garde et font remonter un refus d’armement/calibration.
- **Moteur et ODrive :** limites, erreurs, frein et contrôles moteur EAGABRIEL gardés. Les adresses `0x0275`/`0x0276` restent réservées à `ADR_MOTOR_FF_FLAGS` et `ADR_MOTOR_BEMF_HZ_X10`; la migration Patched les efface avant leur réutilisation.
- **Flash et compatibilité :** le cookie EAGABRIEL v4 est conservé. La migration v5 n’écrase pas une EEPROM v4 et protège les paramètres moteur en conflit.
- **HID et SimHub :** rapports HID et lecteur SimHub existants inchangés; les boutons HEF sont fusionnés dans les bits déjà pris en charge.
- **Interface Web :** l’interface EAGABRIEL a été étendue localement; elle n’a pas été remplacée par l’interface ADDD.

Cette comparaison et les tests disponibles ne démontrent pas l’absence absolue de régression matérielle. Aucun essai sur moteur, encodeur ou carte avec HEF n’a été réalisé.

## Fichiers modifiés

Dans `FINAL`, 21 fichiers suivis ont été modifiés :

```text
build-local.ps1
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.hpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/axis.cpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/axis.hpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/encoder.cpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/main.cpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/motor.cpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/motor.hpp
ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/fibre-cpp/logging.hpp
Odrive-Wheel/Makefile
Odrive-Wheel/inc/eeprom_addresses.h
Odrive-Wheel/inc/gpio_inputs.h
Odrive-Wheel/inc/odrive_bridge.h
Odrive-Wheel/src/cmd_table.cpp
Odrive-Wheel/src/eeprom_addresses.c
Odrive-Wheel/src/ffb_task.cpp
Odrive-Wheel/src/gpio_inputs.cpp
Odrive-Wheel/src/odrive_bridge.cpp
Odrive-Wheel/tests/test_forge_v108.py
Odrive-Wheel/tools/odrive-wheel.html
```

`fibre-cpp/logging.hpp` utilise un paramètre forwarding-reference dans `NullStream::operator<<` pour lever l’ambiguïté rencontrée avec GCC ARM 16.2. C’est une adaptation de compilation locale dans la copie.

## Fichiers ajoutés

```text
Odrive-Wheel/inc/flash_guard.h
Odrive-Wheel/inc/hef_eeprom_migration.h
Odrive-Wheel/inc/t300_buttons.h
Odrive-Wheel/src/flash_guard.c
Odrive-Wheel/src/hef_eeprom_migration.c
Odrive-Wheel/src/t300_buttons.cpp
Odrive-Wheel/tests/host/test_flash_guard.cpp
Odrive-Wheel/tests/host/test_hef_eeprom_migration.cpp
Odrive-Wheel/tests/test_simhub_plugin.ps1
```

Aucun fichier suivi n’a été supprimé. Les trois dépôts sources ont conservé leurs états de travail initiaux : EAGABRIEL propre; `ADDD/patches/` non suivi préexistant; gitlink/fichiers générés OpenFFBoard signalés comme modifiés dans ADDD-Patched avant et après.

Le script de build dans `FINAL` a été durci pour utiliser uniquement les sous-modules, générateurs Python et paquets déjà locaux. Il refuse de poursuivre si ces dépendances manquent, sans `git submodule update`, téléchargement ou installation automatique. Les paramètres de compilation et la toolchain demandée n’ont pas été remplacés.

## Validation locale

| Vérification | Résultat |
|---|---|
| `build-local.ps1 -SkipSubmoduleInit` (build complet, clean; toolchain ARM locale auto-détectée) | **Réussie**. Sorties ELF/HEX/BIN produites. |
| Binaire `Odrive-Wheel/build/odrive-wheel.bin` après correction contention SPI | 333 988 octets. |
| `arm-none-eabi-size` après correction | text 283 408; data 1 820; bss 145 152; total 430 380 (`0x6912c`). |
| Test host FlashGuard (`-Wall -Wextra -Werror`) | **Réussi**. Refus de garde, réservation d’armement et états d’axes. |
| Test host migration EEPROM (`-Wall -Wextra -Werror`) | **Réussi**. Préservation, conflit moteur/masque, reprises simulées après chacune des six écritures critiques. |
| `test_axis_safety.cpp` (`-Wall -Wextra -Werror`) | **Réussi** en compilation des assertions statiques. |
| `tests/test_forge_v108.py` | **Réussi** : gains, Pause/Continue, délais, états, Reset, wrap HAL, fréquence, accélération initiale, inversions, endstop et EQ. Avertissements de macros/types préexistants dans les headers. |
| `test_webhid_reports.cjs` | **Réussi** : syntaxe JS, deux builders et six rapports Set Effect. |
| `test_overlay_errors.cjs` | **Réussi** : erreurs HID, décodage, pause, clear, données périmées, anciens firmwares et langues. |
| `pwsh -File tests/test_simhub_plugin.ps1` | **Réussi** : parsing des octets HID, masque HEF, indexation Button01–Button32, snapshot, état et déconnexion. |
| `git diff --check` sur FINAL | **Réussi**. |
| SimHub plugin Release (`dotnet build -c Release --no-restore`) | **Réussi**, 0 erreur et 1 avertissement MSB3245 : référence explicite `System.IO.Ports` introuvable. Les assets NuGet et références locales étaient déjà présents; aucune restauration réseau n’a été exécutée. |

La compilation firmware émet encore des avertissements de dépendances/outils : `std::iterator` déprécié, types C++ avec linkage C, appels POSIX non implémentés de newlib nano et segment ELF RWX. Le build atteint la génération ELF/HEX/BIN; ces avertissements ne sont pas présentés comme une validation de sécurité mémoire.

Le smoke test SimHub appelle le parseur HID de production sans ouvrir de périphérique et vérifie que les bits 8–31 atteignent les boutons 09–32. Il ne lance pas l’interface SimHub ni le matériel HID réel. Les commandes série et chemins Flash ont aussi été audités par lecture du code et compilation, mais il n’existe pas ici de fixture de port série physique. Aucun test de persistance sur vraie EEPROM n’a pu être exécuté.

## Correctif après retour sur les erreurs encodeur

Les captures fournies après le premier build montrent `encoder.error = 0x80 (ABS_SPI_COM_FAIL)`, `axis0.error = 0x140` (défauts composants encoder/moteur propagés) et un compteur de transferts refusés non nul. Cela correspond à un défaut de classification dans l’arbitre partagé : si une lecture HEF détenait le SPI, la lecture encodeur de ce tick était refusée avant tout transfert, mais le refus était ensuite compté comme une panne de communication encodeur. Ce chemin pouvait donc faire apparaître un défaut à l’activation HEF. La capture seule ne permet pas d’attribuer tous les bits `motor.error` à cette contention.

La correction distingue désormais une réservation occupée d’un vrai échec HAL. En cas de contention, l’encodeur conserve son dernier angle validé pour ce tick, laisse le PLL poursuivre l’interpolation, et incrémente `busy`; seules les erreurs HAL réelles restent dans `xfr` et le calcul de `ABS_SPI_COM_FAIL`. Le panneau diagnostic affiche le nouveau compteur `bus busy`. Cette correction ne désactive ni ne masque une erreur réelle de transfert, de parité ou de protocole.

Après cette modification, le build firmware complet a réussi et les tests logiciels listés ci-dessus ont été exécutés. La validation sur la MKS réelle reste requise : effacer les anciens défauts, vérifier l’encodeur avec HEF désactivé puis activé, observer que `busy` peut monter sans faire monter `xfr` ni recréer `ABS_SPI_COM_FAIL`, et contrôler séparément les bits persistants de `motor.error`. La coexistence électrique sur MISO et le comportement FFB ne sont pas déclarés validés sans ces mesures.

## Vérifications matérielles restant à effectuer

1. Sur la MKS XDRIVE MINI avec trois HEF4021B à 3,3 V : vérifier PL haut au chargement, front CP, ordre des trois octets et concordance des 24 bits bruts avec le relevé matériel existant; conserver le mapping utilisateur.
2. À l’oscilloscope/analyseur logique : mesurer CP réellement inférieur ou égal à 1 MHz (cible calculée ≈656 kHz), durée PL, timing d’échantillonnage et intervalle réel des polls (~5 ms).
3. Vérifier que le CSn AS5047P reste désactivé sur chaque lecture HEF et que les lectures encoder restent correctes, sans contention ou perturbation sur MISO. La résistance 1 kΩ limite le courant de conflit, mais ne constitue pas un isolateur; confirmer le comportement électrique réel.
4. Observer les compteurs d’erreur/succès SPI et la stabilité du polling sous charge FFB; comparer la fréquence de rapport HID et la latence FFB avant/après HEF actif.
5. Valider sur carte l’activation GPIO6, le masque, l’inversion, les commandes série, les états raw/filtered, l’intégration HID/SimHub et les 24 bits reconnus tels quels.
6. Faire une sauvegarde contrôlée, démarrer sur EEPROM Patched v5 puis vérifier le cookie v4, le masque HEF déplacé, les paramètres FFB/GPIO conservés et les slots moteur réinitialisés à leurs valeurs sûres. Vérifier ensuite redémarrage, persistance du masque et fonctionnement d’une EEPROM EAGABRIEL v4 préexistante.

## Problèmes connus / limites

- La coexistence HEF/AS5047P, le timing SPI, la stabilité FFB et le bruit électrique ne sont pas validés sans carte réelle.
- Le build SimHub passe avec un avertissement MSB3245 sur la référence `System.IO.Ports`; l’application SimHub avec un volant connecté n’a pas été exercée. Le chemin HID existant d’EAGABRIEL n’a pas été modifié.
- Les avertissements de toolchain mentionnés plus haut subsistent dans la sortie du build.
- L’intégration n’inclut pas les outils ADDD de configuration et diagnostics série; les ajouter proprement suppose de migrer l’actuel client profil SimHub vers le service série unique ADDD et de pouvoir compiler/tester le plugin.

## Artefacts

- Firmware fusionné : [FINAL](</G:/O-W/FINAL/Odrive-Wheel>)
- Plugin SimHub compilé : [OdriveWheel.SimHubPlugin.dll](</G:/O-W/FINAL/Odrive-Wheel/tools/simhub-plugin/bin/Release/net48/OdriveWheel.SimHubPlugin.dll>)
- Smoke test SimHub : [test_simhub_plugin.ps1](</G:/O-W/FINAL/Odrive-Wheel/tests/test_simhub_plugin.ps1>)
- Image binaire : [odrive-wheel.bin](</G:/O-W/FINAL/Odrive-Wheel/build/odrive-wheel.bin>)
- Journal de build : [build-local-final.log](</G:/O-W/FINAL/build-local-final.log>)
- Journal SimHub : [simhub-build-final.log](</G:/O-W/FINAL/simhub-build-final.log>)
- Comparatif initial : [PHASE1_ANALYSIS.md](</G:/O-W/PHASE1_ANALYSIS.md>)

Le build SimHub a dirigé la copie automatique du `.csproj` vers `G:\O-W\FINAL\_simhub-build-staging`; l’installation SimHub sous `Program Files` n’a pas été modifiée. Ce staging local contient les cinq DLL de référence SimHub utilisées pour compiler ainsi que la DLL générée.
