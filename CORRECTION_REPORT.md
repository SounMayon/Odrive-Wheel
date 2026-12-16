# Rapport de correction — ODrive-Wheel FINAL

Date de l’audit de correction : 13 décembre 2026  
Périmètre : copie locale `G:\O-W\FINAL`. Aucun accès réseau, `fetch`, `pull`, `push` ou essai matériel n’a été effectué.

## Conclusion

**PRÊT POUR ESSAIS MATÉRIELS.** Les deux anomalies critiques C-01 et C-02 ont été corrigées et leurs chemins de décision/échec ont des tests host ciblés. Le firmware se compile intégralement avec le script et la toolchain demandés. Cette conclusion autorise à commencer les essais matériels ; elle ne signifie pas que les comportements flash, EEPROM, SPI ou HEF ont été validés sur carte.

## Corrections réalisées

### C-01 — Initialisation EEPROM sans effacement sur état incertain

- `ffb_init_storage_early()` délègue maintenant la décision à `eeprom_boot_run()` (`Odrive-Wheel/src/ffb_task.cpp`, `Odrive-Wheel/src/eeprom_boot_policy.c`). Les pages sont classées avant l’appel à `EE_Init()` : les seules paires non vierges admises sont des états de transfert connus de l’émulation EEPROM.
- Un formatage de premier démarrage n’est autorisé que si les deux pages ont un statut `ERASED` **et** si le scan de leur contenu confirme que chaque demi-mot est effacé. Des pages vierges en apparence mais contenant des données, une erreur de lecture/scan, un état de page inconnu, une erreur `EE_Init()` ou un cookie inconnu entraînent un refus sans formatage.
- Un cookie absent n’est accepté que si les pages ne contiennent aucun enregistrement. L’écriture du cookie v4 est suivie d’une relecture et d’une comparaison exacte.
- La compatibilité du cookie EAGABRIEL v4 est conservée. Le cookie Patched v5 suit toujours la migration vers v4 ; l’échec ou l’échec de vérification de migration maintient le stockage non prêt.
- Tant que l’initialisation n’est pas validée, `storage_ready` reste faux et FlashGuard refuse l’armement. Les statuts et codes de retour sont exposés dans `sys.eedump?`.
- La récupération destructive est documentée dans `docs/EEPROM_RECOVERY.md`. Pour une EEPROM irrécupérable, elle demande deux commandes, axes inactifs et accès FlashGuard libre ; un succès impose un redémarrage avant l’armement.

### C-02 — Formatage EEPROM explicite et vérifié

- `sys.eeformat?` est une lecture seule de l’état courant. Elle ne modifie ni l’autorisation ni la flash.
- Le formatage manuel demande `sys.eeformat=ERASE`, puis `sys.eeformat!` dans les 30 secondes. Le jeton est exact, à usage unique, expire et est consommé à l’exécution.
- `ffb_eeformat()` exige les axes au repos et FlashGuard libre. Il contrôle le retour de déverrouillage, de `EE_Format()`, d’écriture du cookie, de sa relecture/vérification et du verrouillage Flash. Toute erreur retourne `ERR`, garde le stockage non prêt et interdit l’armement. L’état reste non prêt même après succès jusqu’au redémarrage, pour éviter de réécrire d’anciens paramètres RAM.
- Les GET de `sys.save`, `sys.eetest` et `sys.eedump` consultent l’état ou un résultat mémorisé ; ils ne lancent plus d’écriture ou d’initialisation.

### M-01 — Sauvegarde transactionnelle du masque HEF

- `hef_mask_store` persiste le masque dans deux banques de trois mots (bas, haut, CRC16), puis écrit en dernier un sélecteur avec complément et séquence. La banque et le sélecteur sont relus avant validation ; le chargeur choisit uniquement une banque dont le CRC est valide et peut revenir au dernier commit valide.
- Un échec ou une coupure pendant l’écriture de la banque inactive ou du commit laisse l’ancien masque récupérable. Le chemin de compatibilité du masque v5 existant est conservé.
- `0x0275` et `0x0276` restent réservées aux paramètres moteur EAGABRIEL. Les nouveaux mots HEF sont dans les emplacements suivants ; `NB_OF_VAR` a été ajusté en conséquence.
- `gpio_inputs_save()` ne publie le bit de validité legacy qu’après la transaction du masque. Les retours d’écriture sont comptés et transmis à `sys.save!`.

### M-02 — Contention SPI DRV8301

- L’arbitre distingue une réservation occupée ou un état HAL non disponible (contention temporaire) d’un transfert HAL en échec.
- Le DRV8301 reporte les opérations contended, maintient des compteurs séparés, et ne transforme pas une contention HEF ordinaire en erreur matérielle. Une vraie erreur de transfert reste signalée comme telle.
- Une contention lors de l’initialisation reporte la tentative suivante sans répéter en boucle la séquence de reset et son délai ; les accès AS5047P restent arbitrés.
- Le test host vérifie la classification des résultats. Il ne simule pas le chronométrage physique de la coexistence DMA/polled/HEF.

### M-03 — Erreurs des sauvegardes FFB

- `EffectsCalculator::saveFlashChecked()` vérifie le résultat de chaque élément envoyé au helper d’écriture (jusqu’aux sept réglages d’effets), sans changer les adresses, valeurs, calculs FFB, filtres ni EQ.
- `ffb_save_flash()` agrège les erreurs des effets, gains, paramètres moteur, axe, EQ et GPIO, ainsi que les erreurs d’unlock/lock. `sys.save!` ne répond `OK` que si aucune écriture n’a échoué ; `sys.savestat?` expose le compte rendu.

### Synchronisation et diagnostics HEF/GPIO

- `gpio_inputs.cpp` copie `s_cfg` sous une section critique courte pour les snapshots, modifications et sauvegardes ; les appels HAL et écritures Flash sont effectués hors de cette section. L’initialisation reste antérieure au démarrage des tâches.
- La lecture HEF ne publie `raw` et `state` qu’après réception réussie des trois octets complets. Le snapshot raw/filtré/validité/âge est cohérent et protégé ; HID et l’interface utilisent ce snapshot.
- Le polling HEF conserve sa période d’environ 5 ms. Contention et erreurs SPI/HAL ont des compteurs séparés. `valid=1` signifie qu’une trame complète a été reçue ; cela ne prouve pas qu’une chaîne physique est connectée. Aucun mapping physique n’a été changé.
- Les commandes de statistiques et de snapshot sont GET en lecture seule. La page Web affiche l’absence de trame complète, l’âge et les compteurs sans prétendre détecter avec certitude une chaîne débranchée.

## Fichiers concernés

Les chemins ci-dessous sont relatifs à `FINAL`.

| Groupe | Fichiers modifiés ou ajoutés |
| --- | --- |
| Démarrage, récupération et commandes EEPROM | `Odrive-Wheel/src/ffb_task.cpp`, `Odrive-Wheel/src/cmd_table.cpp`, `Odrive-Wheel/inc/eeprom_boot_policy.h`, `Odrive-Wheel/src/eeprom_boot_policy.c`, `Odrive-Wheel/inc/eeprom_recovery_auth.h`, `Odrive-Wheel/src/eeprom_recovery_auth.c`, `Odrive-Wheel/inc/eeprom_format_recovery.h`, `Odrive-Wheel/src/eeprom_format_recovery.c`, `Odrive-Wheel/inc/flash_guard.h`, `Odrive-Wheel/src/flash_guard.c` |
| Masque HEF, migration, GPIO | `Odrive-Wheel/inc/eeprom_addresses.h`, `Odrive-Wheel/src/eeprom_addresses.c`, `Odrive-Wheel/inc/hef_eeprom_migration.h`, `Odrive-Wheel/src/hef_eeprom_migration.c`, `Odrive-Wheel/inc/hef_mask_store.h`, `Odrive-Wheel/src/hef_mask_store.c`, `Odrive-Wheel/inc/t300_buttons.h`, `Odrive-Wheel/src/t300_buttons.cpp`, `Odrive-Wheel/inc/gpio_inputs.h`, `Odrive-Wheel/src/gpio_inputs.cpp` |
| SPI DRV8301 | `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/DRV8301/drv8301.cpp`, `drv8301.hpp`, `drv8301_spi_policy.h`, `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp`, `stm32_spi_arbiter.hpp` |
| Sauvegarde des effets | `Odrive-Wheel/inc/EffectsCalculator.h`, `Odrive-Wheel/src/EffectsCalculator.cpp`, `Odrive-Wheel/inc/effects_flash_store.h`, `Odrive-Wheel/src/effects_flash_store.c` |
| Tests host / régressions | `Odrive-Wheel/tests/host/test_eeprom_boot_policy.cpp`, `test_eeprom_recovery_auth.cpp`, `test_eeprom_format_recovery.cpp`, `test_hef_mask_store.cpp`, `test_hef_eeprom_migration.cpp`, `test_effects_flash_store.cpp`, `test_flash_guard.cpp`, `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Tests/host/test_drv8301_spi_policy.cpp`, `Odrive-Wheel/tests/test_forge_v108.py`, `Odrive-Wheel/tests/test_axis_safety.cpp`, `Odrive-Wheel/tests/test_webhid_reports.cjs`, `test_overlay_errors.cjs`, `test_simhub_plugin.ps1` |
| Interface et documentation | `Odrive-Wheel/tools/odrive-wheel.html`, `docs/EEPROM_RECOVERY.md`, `docs/HEF4021BT.md` |
| Build firmware | `Odrive-Wheel/Makefile` |

Le répertoire `FINAL` contenait déjà d’autres modifications de l’intégration précédente ; elles ne sont pas toutes réénumérées dans ce tableau. Les trois dépôts sources n’ont reçu aucune écriture. Les vérifications Git effectuées étaient locales et en lecture seule.

## Tests exécutés

Tous les tests listés ci-dessous ont réussi après la correction des chemins d’inclusion nécessaires à la compilation firmware.

| Test | Résultat et portée |
| --- | --- |
| `tests/host/test_eeprom_boot_policy.cpp` | PASS — v4, migration v5, vierge vérifié, erreur de lecture/scan, état non sûr, échec init/format, cookie inconnu/absent/illisible, migration et écritures en échec. |
| `tests/host/test_eeprom_recovery_auth.cpp` | PASS — GET non mutante, jeton invalide, expiration, validation à usage unique et débordement de tick. |
| `tests/host/test_eeprom_format_recovery.cpp` | PASS — succès et erreurs format, écriture, lecture et vérification du cookie. |
| `tests/host/test_hef_mask_store.cpp` | PASS — erreurs/interruption après chaque écriture, maintien du masque précédent, CRC invalide, commit interrompu et compatibilité legacy. |
| `tests/host/test_hef_eeprom_migration.cpp` | PASS — migration v5, reprise après échec des étapes d’écriture et conservation des adresses moteur. |
| `tests/host/test_effects_flash_store.cpp` | PASS — ordre et valeurs des écritures, échec injecté pour chacun des sept emplacements. |
| `tests/host/test_flash_guard.cpp` | PASS — armement refusé si stockage non prêt, accès Flash gardé et récupération uniquement à l’arrêt. |
| `Firmware/Tests/host/test_drv8301_spi_policy.cpp` | PASS — résultats succès/contention/erreur matérielle distingués. |
| `tests/test_axis_safety.cpp` | PASS — assertions statiques compilées sous C++17. |
| `python tests/test_forge_v108.py --compiler C:\msys64\ucrt64\bin\g++.exe` | PASS — cas FFB, états, filtres, EQ et protections du banc host existant. Des avertissements de macros déjà présentes sont émis. |
| `node tests/test_webhid_reports.cjs` | PASS — syntaxe JS, builders HID et rapports Set Effect. |
| `node tests/test_overlay_errors.cjs` | PASS — diagnostics, erreurs et données périmées côté interface. |
| `dotnet build -c Release --no-restore` puis `tests/test_simhub_plugin.ps1` | BUILD PASS (0 erreur) et test PASS — lecture des rapports HID, masque HEF, index Button09–Button32 et décodage d’état. Le build conserve un avertissement `MSB3245` sur la référence `System.IO.Ports`. |

### Compilation firmware complète

Commande utilisée depuis `FINAL` :

```powershell
.\build-local.ps1 -ToolchainBin 'C:\msys64\ucrt64\bin' -SkipSubmoduleInit
```

Résultat : **Build OK**, fichier `Odrive-Wheel/build/odrive-wheel.bin` créé (353 464 octets). La sortie `make size` indique `text=302872`, `data=1832`, `bss=144984`. Le journal complet est `correction-build.log`.

La compilation émet encore des avertissements (redéfinitions `INTERNAL_SCALER_*`, dépréciation `std::iterator`, stubs libc `_close`/`_read` etc. et segment ELF RWX), mais aucun n’a empêché le build ; aucune erreur de compilation ou de linkage ne reste.

## Anomalies non corrigées et limites

- **Aucune anomalie critique C-01/C-02 connue ne reste dans les chemins testés.** Les tests host injectent les erreurs au niveau des politiques/helpers ; ils ne reproduisent pas physiquement une panne de lecture mémoire flash STM32 ou une coupure d’alimentation pendant un erase/program réel.
- La contention simultanée DMA, transfert polled, AS5047P et HEF doit être vérifiée sur la carte à l’oscilloscope/logs. Le test host DRV8301 ne simule que la classification de la réservation.
- Les tests ne valident pas sur matériel la fréquence SPI HEF, la réception des 24 bits, le polling à 5 ms, la coexistence électrique avec l’AS5047P, le FFB en charge ou le redémarrage après migration/format.
- La détection certaine d’une chaîne HEF physiquement débranchée n’est pas disponible par ce protocole ; une ligne flottante peut encore donner une trame complète apparente.
- La compilation SimHub conserve `MSB3245` (« impossible de résoudre System.IO.Ports »). Le test exécute le parseur HID sans port COM ; le chemin série réel du plugin reste à valider.
- Le projet SimHub a exécuté son target local `CopyToSimHub` pendant `dotnet build` et a copié le DLL vers `C:\Program Files (x86)\SimHub`. Aucun restore ni téléchargement n’a été exécuté. Cette copie locale est un effet de bord du projet ; elle est laissée en place faute de sauvegarde antérieure connue.

## Essais matériels à planifier

1. Démarrage avec EEPROM v4 existante et vérification de la conservation des paramètres moteur/FFB.
2. Démarrage avec image v5 Patched, puis coupures contrôlées à chaque étape de migration ; vérifier que l’armement reste bloqué jusqu’à validation.
3. Simuler des secteurs vierges, une page en état inconnu, un cookie inconnu et une récupération `sys.eeformat=ERASE` / `sys.eeformat!` ; vérifier l’absence d’effacement hors confirmation et l’état après redémarrage.
4. Relire le masque HEF après coupures lors de chaque étape de sauvegarde ; confirmer que l’ancienne valeur reste active avant le commit.
5. Mesurer le SPI HEF et contrôler CSn AS5047P, fréquence (≤2 MHz), ordre des octets et absence d’échantillon partiel ; mapping physique non modifié.
6. Vérifier les compteurs contention/erreur DRV8301, la reprise après contention et le temps de boucle FFB avec l’AS5047P et HEF actifs.
7. Vérifier sauvegarde/lecture série et SimHub avec le plugin réellement chargé et son port COM.

