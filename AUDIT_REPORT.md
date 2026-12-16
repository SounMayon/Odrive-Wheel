# Audit technique de `FINAL`

**Date :** 13 décembre 2026  
**Périmètre :** code présent dans `G:\O-W\FINAL`, comparé au socle local `G:\O-W\EAGABRIEL`. Les rapports `PHASE1_ANALYSIS.md` et `FINAL\INTEGRATION_REPORT.md` ont été lus comme contexte, puis leurs affirmations ont été vérifiées dans les sources, scripts, tests et journaux.  
**Restrictions respectées :** audit local et en lecture seule ; aucune commande réseau ou Git distante ; aucune modification des sources. Le seul fichier créé pour cet audit est ce rapport. Aucun mapping physique de bouton n’a été remis en question.

## Conclusion exécutive

**NON RECOMMANDÉ POUR ESSAIS MATÉRIELS** dans l’état audité. Deux chemins peuvent effacer ou corrompre des paramètres EEPROM : le formatage de secours au démarrage sur erreur ou cookie inattendu, et `sys.eeformat?`, qui exécute une opération destructive tout en acceptant une lecture et rapporte un succès même si les opérations Flash échouent. La sauvegarde du masque HEF peut aussi laisser une valeur 24 bits incohérente après interruption.

Les composants centraux `AxisSafety`, `OscillationGuard`, `EffectsCalculator`, filtres/EQ et `HidFFB` sont identiques octet pour octet à EAGABRIEL selon SHA-256. Le chemin de lecture HEF publie un tampon de trois octets uniquement après `HAL_OK`, et le chemin encodeur traite séparément une réservation SPI occupée. Cela ne valide toutefois ni la coexistence électrique AS5047P/HEF ni les timings sur la carte réelle.

### Anomalies constatées

| ID | Niveau | Constat |
|---|---|---|
| C-01 | CRITIQUE | L’initialisation formate l’EEPROM sur toute erreur d’initialisation/lecture de cookie ou version inconnue. |
| C-02 | CRITIQUE | `sys.eeformat?` peut effacer les deux pages EEPROM et masque les échecs Flash. |
| M-01 | MAJEUR | L’écriture du masque HEF en deux mots n’est pas transactionnelle ; une coupure peut valider une combinaison ancienne/nouvelle. |
| M-02 | MAJEUR | Les appels SPI du DRV8301 interprètent la contention HEF comme un échec matériel. |
| M-03 | MAJEUR | `EffectsCalculator::saveFlash()` ignore les erreurs d’écriture, tandis que `sys.save!` peut annoncer `OK`. |
| m-01 | MINEUR | La configuration GPIO partagée entre tâches n’est pas synchronisée. |
| m-02 | MINEUR | Une entrée HEF absente ou flottante n’est pas détectée ; toute trame HAL réussie est considérée exploitable. |
| m-03 | MINEUR | Les tests de migration n’exercent pas les erreurs de lecture, la branche EEPROM v4 ni une interruption physique pendant les écritures. |
| m-04 | MINEUR | Des commandes de diagnostic acceptées comme lecture écrivent des mots EEPROM réservés. |
| m-05 | MINEUR | Le compteur d’erreurs HEF inclut les refus normaux de réservation SPI. |

## 1. Comparaison EAGABRIEL et protections FFB

### Composants inchangés

Les fichiers suivants de `FINAL\Odrive-Wheel` ont le même SHA-256 que ceux d’`EAGABRIEL\Odrive-Wheel` :

- `inc/AxisSafety.h` et `inc/OscillationGuard.h` ;
- `inc/EffectsCalculator.h` et `src/EffectsCalculator.cpp` ;
- `inc/Filters.h` et `inc/EqCascade.h` ;
- `inc/HidFFB.h` et `src/HidFFB.cpp`.

La logique d’effets, de calcul des gains, de filtres et d’EQ n’a donc pas été remplacée par une version ADDD dans ces composants. La génération du rapport HID FFB conserve également son implémentation de référence.

Dans `src/ffb_task.cpp`, l’appel de la mise à jour des axes puis du calcul des effets reste dans la boucle FFB (lignes 410–412). La fusion GPIO ne réalise pas de transaction SPI dans cette boucle : `gpio_inputs_update_report()` fusionne seulement l’état HEF déjà mis en cache (`src/gpio_inputs.cpp:299–301`). La lecture HEF tourne dans une tâche séparée de priorité basse, avec délai de 5 ms (`src/ffb_task.cpp:504–508, 710–713`). Cela évite un blocage SPI directement dans le calcul FFB ; l’effet sur le temps CPU et la latence reste à mesurer sur cible.

### Fichiers de contrôle modifiés

- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/axis.cpp` et `axis.hpp` ajoutent la vérification/propagation des refus d’armement et des chemins de stockage. Le code `Motor::arm()` réserve le garde avant la libération du frein et refuse avant cette action si le stockage est indisponible ou occupé (`.../motor.cpp:214–224`). La réservation est relâchée après publication de l’état armé (`:227–258`). Aucun remplacement des calculs de protection `AxisSafety` ou `OscillationGuard` n’a été observé.
- `.../MotorControl/main.cpp:175–205, 208–221` entoure les opérations de sauvegarde et d’effacement NVM ODrive par le garde. `config_manager` et les appels `NVM_write` restent dans le chemin de sauvegarde protégé ; `NVM_erase` est dans le chemin d’effacement protégé.
- `.../MotorControl/encoder.cpp:715–731` traite `contended=true` comme un échantillon encodeur manqué : il incrémente le compteur de sauts et conserve l’angle valide précédent, sans appeler le callback d’erreur encodeur. Une vraie erreur HAL continue, elle, à passer par `abs_spi_cb(ok)`. C’est une distinction cohérente, mais les interruptions répétées et l’interpolation PLL n’ont pas été mesurées sur le matériel.
- Les modifications de `stm32_spi_arbiter.cpp/.hpp` et les risques liés au DRV8301 sont détaillés à la section 3.

**Réserve de persistance :** bien que `EffectsCalculator.cpp` soit identique à EAGABRIEL, son `saveFlash()` ignore les résultats de plusieurs `Flash_Write()` ; voir M-03. Les wrappers d’intégration ne transforment pas ces échecs en erreurs visibles pour la commande de sauvegarde.

## 2. HEF4021BT, GPIO6, HID, série et interface Web

### Lecture et publication des trames

Dans `src/t300_buttons.cpp` :

- la période est réglée à 5 ms et le filtre anti-rebond à trois échantillons (`:19–20`) ;
- la broche de latch est `GPIOB/GPIO_PIN_2`, correspondant à GPIO6/PB2 (`:21` et `src/gpio_inputs.cpp:43–49`) ;
- SPI est configuré en maître, 8 bits, mode 1, bit de poids faible en premier et préscaler 64, commenté à environ 656 kHz (`:36–50`) ;
- la lecture se fait dans un tampon local `rx[3]` ; la valeur brute est assemblée comme `rx[0]` dans les bits 0–7, `rx[1]` dans 8–15 et `rx[2]` dans 16–23 (`:139–154`) ;
- l’inversion et l’anti-rebond n’altèrent pas l’état brut (`:148–154`) ;
- en cas d’échec SPI, le compteur d’erreurs augmente et aucun nouvel état brut ou filtré n’est publié (`:142–145`) ; après succès, les deux mots de 32 bits sont mis à jour atomiquement (`:161–168`).

**Échantillons partiels :** le code ne publie pas les octets au fur et à mesure. La trame n’est assemblée et stockée qu’après le retour `HAL_OK` de l’unique réception de trois octets. Un timeout après quelques octets peut remplir partiellement le tampon local, mais le chemin d’erreur ne le copie pas dans l’état public. Le brut et le filtré sont deux atomiques séparés : une lecture de diagnostic entre deux publications peut donc juxtaposer deux générations, mais aucune valeur de trame partielle n’est créée. Le filtré peut aussi légitimement être en retard du brut à cause des trois échantillons d’anti-rebond.

La séquence PL/CP est réalisée dans `transfer_latch_high()` : PL haut pendant 2 µs, PL bas, attente de 3 µs, réception complète puis PL haut (`stm32_spi_arbiter.cpp:212–230`). La configuration LSB-first et le regroupement des octets sont vérifiés dans le code ; le mapping physique validé par l’utilisateur n’a pas été réévalué.

Il n’existe pas de test de présence des registres. Si MISO est flottant ou si les registres ne sont pas raccordés, une réception électrique peut quand même finir avec `HAL_OK` et alimenter le brut/filtré. Cela peut produire un état de boutons indéterminé, mais **le code seul ne permet pas de relier ce fait à une erreur encodeur**. Voir m-02.

**MINEUR — m-02.**

1. **Fichier/fonctions/lignes :** `src/t300_buttons.cpp`, `t300_buttons_update()` (`:139–168`) et `make_spi_config()` (`:36–50`).
2. **Reproduction :** activer HEF alors que la chaîne de registres est absente et que MISO n’est pas maintenu à un niveau défini ; si l’horloge reçoit trois octets et HAL renvoie `HAL_OK`, la trame est publiée comme valide.
3. **Conséquence :** l’état brut/filtré peut refléter le bruit ou le niveau flottant et déclencher des bits HID après anti-rebond. Il n’y a pas de marqueur de présence ou de cohérence de trame au protocole HEF décrit dans ce code. La conséquence électrique dépend de l’état réel du bus et ne démontre pas une erreur encodeur.
4. **Confiance :** élevée sur l’absence de détection ; moyenne sur les boutons fantômes, qui dépend du câblage et des niveaux électriques.

### État, masque, inversion et cohérence des interfaces

- `s_raw_frame`, `s_state`, masque, activation et compteurs utilisent des accès `__atomic` (`t300_buttons.cpp:23–31, 161–210`). Les variables de candidat et compteurs d’anti-rebond ne sont utilisés que par la tâche de polling ; la remise à zéro est demandée via un drapeau atomique (`:53–80, 156–159`).
- Le masque est limité à 24 bits. La fusion HID applique le masque à l’état filtré, puis décale les bits de 8 (`:185–190, 227–232`). Les commandes `t300.raw?` et `t300.state?` renvoient le brut et l’état filtré non masqués (`src/cmd_table.cpp:412–421`). Cela correspond à des diagnostics de la trame reçue ; le masque concerne la sortie HID.
- Le protocole série déclare `t300.enabled`, `t300.mask`, `t300.raw`, `t300.state` et `t300.stats` (`src/cmd_table.cpp:391–430, 1216–1220`). Le parseur du masque accepte les bases prises en charge par `strtoul(..., 0)` et rejette une valeur supérieure à `0xFFFFFF` (`:400–409`). Le mode HEF est limité au GPIO6 (`src/gpio_inputs.cpp:315–321`).
- Le code de GPIO6 conserve le mode/inversion et ajoute les indicateurs HEF dans la configuration EEPROM (`src/gpio_inputs.cpp:86–100`). La configuration du pin est appliquée lors de son initialisation ; le mode HEF demande une sortie PL haut (`src/gpio_inputs.cpp:124–133`). Changer le mode désactive d’abord HEF et refuse la transition si une lecture est en cours (`:315–335`).
- L’interface Web traduit le numéro de mode firmware/UI, charge puis sauvegarde masque et activation, et interroge brut/filtré dans `tools/odrive-wheel.html` (notamment `:6187–6231, 6273–6276, 6344–6379, 6430–6439, 6511–6515`). Le libellé physique n’a pas été modifié dans cet audit.
- La sortie HID HEF occupe les bits 8–31, soit les boutons HID Button09–Button32. Le plugin SimHub lit le bitmask 64 bits depuis l’offset 1 (`tools/simhub-plugin/OdriveHidReader.cs:184–194`) et publie `Button01` à `Button32` via les bits 0 à 31 (`OdriveWheelPlugin.cs:198–200, 256–258`). Le smoke test existant construit `0xFFFFFF00` et vérifie que seuls Button09–Button32 sont actifs (`tests/test_simhub_plugin.ps1:12–19, 44–58`). Les fichiers principaux `OdriveHidReader.cs` et `OdriveWheelPlugin.cs` sont identiques à EAGABRIEL ; l’extension HEF exploite donc la plage de boutons déjà comprise par le plugin, sans changement du format HID.

### Course sur la configuration GPIO

**MINEUR — m-01.**

1. **Fichier/fonctions/lignes :** `src/gpio_inputs.cpp`, `s_cfg` (`:65–73`), `gpio_inputs_update_report()` (`:222–237`) et les getters/setters (`:311–379`), ainsi que `t300_buttons_update()` qui lit mode et inversion (`src/t300_buttons.cpp:123–154`).
2. **Reproduction :** pendant que la tâche FFB ou HEF lit le mode, l’inversion ou les limites, modifier simultanément le même champ via une commande série ou l’interface Web.
3. **Conséquence :** la structure n’est pas atomique ni protégée par section critique/verrou. Il existe une course C++ entre tâches ; une lecture peut observer une configuration transitoire et la sémantique du programme n’est pas garantie par le langage. Le chemin HEF relit activation/mode avant publication et le changement de mode tient compte du drapeau `s_reading`, ce qui réduit le risque de transaction SPI sur PB2 reconfiguré, mais ne synchronise pas tous les champs GPIO.
4. **Confiance :** élevée sur l’absence de synchronisation ; moyenne sur la manifestation observable. Le chemin concerné est principalement l’entrée HID/GPIO, pas le calcul de couple FFB.

## 3. SPI partagé et arbitrage

Les deux fichiers demandés ont été examinés : `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp` et `.hpp`.

### Vérifications conformes

- Un transfert polled réserve le bus sous `CRITICAL_SECTION()` seulement si aucune réservation, file DMA ou transaction async n’existe (`:108–125`). Il libère le bus après avoir remonté CSn (`:148–173`).
- La file DMA positionne `async_active_` dans la section critique avant d’appeler le démarrage DMA hors section (`:63–78, 80–101`). Les lecteurs polled/HEF voient donc l’arbitre occupé avant le début du démarrage : aucune fenêtre de réservation polled entre décision et démarrage DMA n’est visible dans cet enchaînement. La méthode HEF réserve aussi sous section critique et vérifie l’état HAL `READY` (`:176–195`).
- Les configurations des lecteurs polled et HEF changent les registres CR1/CR2 sans `HAL_SPI_DeInit/Init` (`:127–145, 198–210`). Les appels `DeInit/Init` sont dans le chemin de lancement DMA seulement (`:35–39`), pas dans la lecture encodeur polled.
- Le CSn du périphérique polled est mis bas après réservation et remonté avant libération (`:148–173`). La fin DMA remonte le CSn avant de retirer la transaction (`:233–253`). Quand HEF obtient le bus par l’arbitre, le propriétaire précédent a donc terminé son chemin de désactivation CSn. HEF lui-même utilise PL, sans manipuler le CSn AS5047P.
- Après HEF, la structure `hspi->Init` conserve la dernière configuration. La prochaine transaction arbitré compare sa configuration et réécrit CR1/CR2 si nécessaire. Il n’y a pas de restauration immédiate, mais tous les lecteurs détectés passent par le même arbitre.
- La réception HEF a un timeout de 1 ms. Quel que soit son statut, `transfer_latch_high()` remonte PL, libère sa réservation et ne renvoie vrai que pour `HAL_OK` (`:217–230`). En mode maître deux lignes, `HAL_SPI_Receive()` redirige vers `HAL_SPI_TransmitReceive()` (`ThirdParty/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_spi.c:617–629`), dont le chemin commun d’erreur remet le handle à `READY` et le déverrouille (`:1023–1026`).
- La tâche HEF est `osPriorityLow`; le calcul FFB est sur une tâche séparée. Le polling peut faire manquer un échantillon d’un autre client, mais n’attend pas dans la boucle FFB.
- Les références SPI3 trouvées sont : AS5047P/MT6835 via `encoder.cpp` et l’arbitre, les deux DRV8301 via `board_v3.cpp:32–50` et `drv8301.cpp`, et HEF via `t300_buttons.cpp:140`. Les fonctions HAL de callback SPI3 redirigent vers l’arbitre (`board_v3.cpp:457–470`). Aucun appel direct `HAL_SPI_Transmit*`/`HAL_SPI_Receive*` de production hors de l’arbitre/initialisation SPI3 n’a été trouvé. `transfer_async()` n’a pas de site d’appel productif repéré dans les sources compilées ; la voie DMA est donc protégée par le mécanisme mais non exercée par le firmware actuel identifié.

### Contention non distinguée dans le pilote DRV8301

**MAJEUR — M-02.**

1. **Fichier/fonctions/lignes :** `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp:122–124` marque une réservation occupée via `contended`; `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/DRV8301/drv8301.cpp`, `read_reg()` (`:202–226`), `write_reg()` (`:229–237`), `init()` (`:100–115`) et `get_error()` (`:191–199`).
2. **Reproduction :** faire coïncider une transaction DRV8301 avec la réservation du bus par une lecture HEF. L’arbitre retourne immédiatement `false` pour le pilote DRV, sans que celui-ci demande le booléen `contended`.
3. **Conséquence :** un bus simplement occupé est traité comme échec de lecture/écriture matérielle. Une écriture de configuration peut faire échouer une tentative `init()` ; une lecture diagnostique peut renvoyer `0xFFFFFFFF`. Les effets exacts dépendent de l’appelant et de ses tentatives ultérieures. Ce n’est pas une preuve que l’erreur encodeur rapportée est causée par HEF.
4. **Confiance :** élevée sur le chemin de retour et le défaut de distinction ; moyenne sur le symptôme moteur, qui dépend de la simultanéité et du traitement supérieur.

### Portée réelle de l’exclusion et risque matériel

La réservation protège les clients qui passent par cet objet. Elle ne force pas explicitement le CSn encodeur à l’état haut à l’intérieur de `transfer_latch_high()` ; l’état haut est une conséquence de la fin des chemins arbiter précédents et de l’initialisation matérielle. Le scan local n’a révélé aucun utilisateur SPI3 direct échappant à l’arbitre, ce qui rend cette hypothèse cohérente pour les sources examinées. Elle reste à confirmer au scope logique sur la carte, particulièrement au démarrage, après une erreur HAL et pendant les lectures AS5047P.

Le timeout de 1 ms borne le blocage de la tâche HEF, mais une transaction SPI bloquée peut retenir le bus jusqu’à ce timeout et faire manquer une lecture encodeur/DRV. Aucun essai temporel ne valide la durée réelle du polling ou la charge FFB.

**MINEUR — m-05.**

1. **Fichier/fonctions/lignes :** `.../Firmware/Drivers/STM32/stm32_spi_arbiter.cpp`, `transfer_latch_high()` (`:185–195`) renvoie `false` si le bus ou HAL est occupé ; `Odrive-Wheel/src/t300_buttons.cpp`, `t300_buttons_update()` (`:140–145`) augmente `s_error_count` pour tout `false`.
2. **Reproduction :** provoquer une collision normale entre la lecture périodique d’encodeur et un polling HEF.
3. **Conséquence :** `t300.stats err` agrège une trame HEF non lue parce que le bus était réservé et une vraie erreur HAL. Cela peut faire apparaître des erreurs de lecture HEF au diagnostic lors d’une contention ordinaire, sans signifier que l’AS5047P a échoué.
4. **Confiance :** élevée sur la fusion des deux cas ; moyenne sur la fréquence, qui dépend de l’alignement réel des tâches.

## 4. EEPROM, migration v5→v4 et FlashGuard

### Adresses et migration

Le tableau `VirtAddVarTab` de `src/eeprom_addresses.c:3–36` contient 61 entrées correspondant à `NB_OF_VAR 61`. Le contrôle des valeurs résolues des macros n’a trouvé aucune adresse dupliquée dans ce tableau. Les adresses de destination du masque HEF sont `0x0277/0x0278`; les paramètres moteur EAGABRIEL restent `0x0275/0x0276` (`inc/eeprom_addresses.h:128–148`).

`hef_eeprom_migrate_patched_v5()` (`src/hef_eeprom_migration.c:10–71`) vérifie le cookie v5 au démarrage, copie les mots de masque v5 vers les destinations v4 avant d’écrire le marqueur de migration (`:19–45`), puis valide les valeurs destination si le marqueur existe (`:47–57`). Ensuite elle efface les deux anciennes adresses en les remettant au sentinel `0xFFFF`, écrit le cookie v4, puis retire le marqueur en best effort (`:59–70`). Les paramètres moteur stockés ailleurs, par exemple `ADR_AXIS1_POWER` `0x0204`, ne sont pas écrasés par le code de migration ; le test vérifie cette valeur (`tests/host/test_hef_eeprom_migration.cpp:42–45, 57`).

La branche cookie v4 existant est un simple chemin prêt : `ffb_init_storage_early()` ne réécrit pas le cookie ni les paramètres quand `EE_Init()` et `EE_ReadVariable()` réussissent et que la version vaut `EE_LAYOUT_VERSION` (`src/ffb_task.cpp:547–563`). Une migration v5 échouée retourne avec `storage_ready=false` (`:576–580`) ; le garde refuse alors l’armement et les opérations runtime (`src/flash_guard.c:21–37, 48–55`). Cette séquence protège les deux adresses moteur réutilisées avant leur réinterprétation. Les interruptions entre écritures atomiques sont rejouables tant que l’EEPROM source v5 reste disponible jusqu’à la validation du marqueur.

### Couverture de test de la migration

Le test host `tests/host/test_hef_eeprom_migration.cpp:60–82` vérifie le succès v5, les échecs simulés de chacune des six écritures critiques puis une reprise, et le cas où le masque n’est pas marqué valide. Le faux stockage refuse une écriture avant mutation (`:22–29`) : il ne simule ni effacement partiel de page, ni interruption au milieu du driver STM32 EEPROM, ni perte d’alimentation réelle.

**MINEUR — m-03.**

1. **Fichier/fonctions/lignes :** `tests/host/test_hef_eeprom_migration.cpp:8–29, 60–82` ; initialisation et branche v4 dans `src/ffb_task.cpp:547–563`.
2. **Reproduction :** exécuter la suite existante : elle ne construit ni EEPROM v4 déjà remplie ni échec de lecture/cookie/EE_Init, et son faux write ne produit pas d’écriture partielle.
3. **Conséquence :** la reprise après une erreur de fonction write est testée, mais pas la conservation de tous les paramètres v4, les erreurs de lecture ni l’interruption physique à toutes les phases. L’absence de test n’établit pas à elle seule une corruption, mais laisse ces cas non démontrés.
4. **Confiance :** élevée sur les scénarios absents du test ; aucune conclusion négative sur le code v4, dont le chemin est simple et lisible.

### Formatage de secours au démarrage

**CRITIQUE — C-01.**

1. **Fichier/fonction/lignes :** `src/ffb_task.cpp`, `ffb_init_storage_early()`, `:547–572`.
2. **Reproduction :** démarrer avec une EEPROM auparavant valide et provoquer un échec transitoire de `EE_Init()`, de lecture de `ADR_FLASH_VERSION`, ou présenter un cookie inconnu. Ces cas tombent dans le `else` (`:564–571`).
3. **Conséquence :** `EE_Format()` reformate le stockage et le code écrit ensuite le cookie v4. Une panne de lecture transitoire peut ainsi effacer des paramètres valides EAGABRIEL et rendre la version v4 apparemment établie. Si le formatage échoue, l’armement reste correctement interdit ; s’il réussit, `storage_ok` permet de reprendre le fonctionnement avec les valeurs perdues/réinitialisées.
4. **Confiance :** élevée. Cette voie de reformatage est présente dans le code effectif ; elle est décrite comme héritée du chemin de base dans les commentaires/diff d’intégration, mais demeure un risque de perte de paramètres.

### Formatage runtime accessible en lecture

**CRITIQUE — C-02.**

1. **Fichier/fonction/lignes :** `src/cmd_table.cpp`, `h_sys_eeformat()` `:286–294` accepte `CMD_TYPE_GET` et `CMD_TYPE_EXEC` ; `src/ffb_task.cpp`, `ffb_eeformat()` `:1301–1354`.
2. **Reproduction :** envoyer la forme de commande GET `sys.eeformat?` lorsque le stockage est prêt et les axes sont désarmés. La garde permet alors le formatage (`ffb_task.cpp:1303`).
3. **Conséquence :** la fonction efface explicitement PAGE0 et PAGE1 (`:1310–1318, 1327–1338`), réécrit un header/cookie, mais ne restaure aucun paramètre sauvegardé. Les codes `rc_e0`, `rc_pgm`, `rc_e1` sont uniquement inclus dans la chaîne de retour ; l’échec de `EE_WriteVariable()` est ignoré (`:1340–1354`) et la fonction retourne toujours `0`. L’appelant peut donc obtenir un résultat présenté comme réussi alors que le stockage est incomplet. Lorsque `storage_ready=false`, la garde empêche aussi cette commande de servir de récupération (`:1303`, `flash_guard.c:21–27`).
4. **Confiance :** élevée ; le type GET est explicitement accepté et les deux effacements/retours sont visibles dans le code.

### Écritures runtime et garde Flash

Les chemins d’écriture runtime examinés sont `ffb_save_flash`, `gpio_inputs_save`, `t300_buttons_save`, les commandes de diagnostic EEPROM, et les chemins `ODrive::save_configuration()`/`erase_configuration()`. Les sauvegardes FFB et diagnostics appellent `odrive_bridge_flash_begin/end`; les écritures NVM ODrive sont enveloppées par la même garde (`MotorControl/main.cpp:175–221`). Les opérations EEPROM d’initialisation/migration ont lieu au démarrage avant de déclarer le stockage prêt, ce qui les laisse possibles sans autoriser l’armement. Aucun chemin d’écriture runtime identifié ne passe directement autour de la garde. Les helpers génériques de `flash_helpers.h` ne font toutefois pas eux-mêmes la vérification : la protection dépend de leurs appelants.

`sys.eetest?` et `sys.eedump?` ont eux aussi des effets d’écriture (`cmd_table.cpp:201–207, 212–215`; `ffb_task.cpp:1275–1279`). Ils passent par la garde mais un GET n’est pas strictement en lecture seule. C’est une surprise fonctionnelle de diagnostic, de gravité limitée par rapport au formatage complet.

**MINEUR — m-04.**

1. **Fichier/fonctions/lignes :** `src/cmd_table.cpp`, `h_sys_eetest()` accepte GET (`:201–207`) et `h_sys_eedump()` accepte GET (`:212–215`) ; `src/ffb_task.cpp`, `ffb_eetest()` écrit le slot `0x04F1` (`:1242–1254`) et `ffb_eedump()` appelle `EE_WriteVariable(0x04F2, 0x5A5A)` (`:1265–1279`).
2. **Reproduction :** exécuter les commandes GET correspondantes (`sys.eetest?`, `sys.eedump?`).
3. **Conséquence :** ces requêtes modifient l’EEPROM, même si les slots sont réservés au diagnostic et si l’opération reste sous FlashGuard. Un outil qui suppose les commandes `?` non mutantes peut écrire la Flash sans le signaler à l’utilisateur.
4. **Confiance :** élevée sur l’effet d’écriture ; faible sur un impact durable sur d’autres paramètres, les adresses étant réservées aux diagnostics dans le code examiné.

### Masque HEF sauvegardé en deux mots

**MAJEUR — M-01.**

1. **Fichier/fonctions/lignes :** `src/t300_buttons.cpp`, `t300_buttons_save()` `:213–224` ; bit de validité écrit dans `gpio_inputs_save()` via `pack_cfg()` (`src/gpio_inputs.cpp:86–94, 188–201`) ; ordre d’appel dans `ffb_save_flash()` (`src/ffb_task.cpp:1219–1229`).
2. **Reproduction :** partir d’un masque validé, changer le masque, puis couper l’alimentation ou provoquer une erreur EEPROM après l’écriture du mot bas et avant celle du mot haut. Le drapeau de validité existant reste vrai ; `gpio_inputs_save()` est ensuite appelé si l’exécution continue.
3. **Conséquence :** au redémarrage, `t300_buttons_init()` accepte la paire dès que le drapeau est valide et que le mot haut est <= `0xFF` (`t300_buttons.cpp:91–108`). Il peut donc combiner le mot bas du nouveau masque avec le mot haut de l’ancien. Cette valeur erronée devient l’état de masque exporté à HID/SimHub. Il n’y a ni marqueur transactionnel propre à la paire ni relecture comparative avant de publier le masque sauvegardé.
4. **Confiance :** élevée sur l’ordre de deux écritures non atomiques et l’absence de rollback ; élevée sur le scénario d’interruption ; la manifestation dépend de la frontière précise de coupure.

### Résultat non vérifié dans la sauvegarde des effets

**MAJEUR — M-03.**

1. **Fichier/fonctions/lignes :** `src/EffectsCalculator.cpp`, `EffectsCalculator::saveFlash()`, `:668–699` ; appel et comptage dans `src/ffb_task.cpp:1094–1115` ; résultat exposé par `h_sys_save()` (`src/cmd_table.cpp:182–186`).
2. **Reproduction :** provoquer l’échec d’une écriture de filtre ou de gain FFB tout en laissant réussir les écritures vérifiées plus bas dans `ffb_save_flash()`.
3. **Conséquence :** les sept appels `Flash_Write()` d’effets/filtres ignorent leur valeur de retour. `s_last_save_errors` ne compte que les écritures exécutées après `saveFlash()` ; la commande peut renvoyer `OK` alors qu’un paramètre d’effet reste à son ancienne valeur.
4. **Confiance :** élevée sur le chemin de contrôle ; moyenne sur le scénario matériel d’échec. La fonction de calcul est identique à EAGABRIEL, mais le nouveau statut global de sauvegarde ne couvre pas ses échecs.

## 5. Tests, script de build et limites de validation

### Vérifications exécutées pendant l’audit

Sans installation, restauration de packages ni changement de source, les tests locaux existants suivants ont été relancés :

- `node tests/test_webhid_reports.cjs` — PASS : syntaxe JS, générateurs de rapports HID et rapports Set Effect couverts par ce test ;
- `node tests/test_overlay_errors.cjs` — PASS : décodage/affichage d’erreurs HID et états d’overlay couverts ;
- `pwsh -NoProfile -File tests/test_simhub_plugin.ps1` — PASS : parsing HID, bitmask HEF, indexation Button01–Button32 et décodage d’état.

Ces tests n’exercent pas un vrai périphérique SimHub, un encodeur, les accès SPI concurrents, le comportement électrique, ni les écritures Flash réelles.

### Compilation rapportée dans les journaux locaux

Le script impératif `FINAL\build-local.ps1` a été lu. Il prend `-ToolchainBin`, `-MsysBash`, `-NoClean`, `-SkipSubmoduleInit` et `-DrvGateCurrent` (`:1–8`), vérifie Bash MSYS2, la toolchain Arm et Python avec `yaml`, `jinja2`, `jsonschema`, régénère plusieurs fichiers `autogen`, puis lance `mingw32-make` (`:34–46, 77–105, 108–144`). Par défaut il lance un `make clean` ; son exécution n’est donc pas neutre sur l’arbre de travail.

Je n’ai pas relancé ce script durant l’audit : l’instruction demandait de ne créer/modifier que le rapport, et son fonctionnement normal régénère des fichiers et nettoie/reconstruit `build`. Le journal existant `FINAL\build-local-final.log` indique une compilation réussie et produit `build/odrive-wheel.bin` ; taille rapportée : text 296336, data 1812, bss 144920 octets. Le journal antérieur `build-local-rerun.log` documente un échec de linkage sur `hef_eeprom_migrate_patched_v5`, suivi plus tard par la compilation réussie du journal final. Cette preuve est celle d’un build préexistant, pas d’une compilation refaite pendant l’audit.

Le build SimHub existant (`FINAL\simhub-build-final.log`) se termine avec 0 erreur et 1 avertissement MSB3245 : référence `System.IO.Ports` non résolue, DLL `net48` émise. Le smoke test du plugin passe, mais la résolution de l’assembly et le fonctionnement dans SimHub installé ne sont pas validés par ce seul journal.

### Couverture insuffisante pour une conclusion « sans régression »

- aucun test automatisé d’exclusion SPI DMA/polled/HEF ou de CSn ;
- aucune injection de contention DRV8301/HEF ;
- aucune mesure de fréquence SPI, PL, cadence réelle, temps de blocage ou latence FFB ;
- aucun test de l’absence physique des registres ou d’une entrée MISO flottante ;
- les tests migration n’exercent pas les cas détaillés en m-03 ;
- le test SimHub est un test de parsing d’assembly, pas un essai du plugin chargé dans SimHub ;
- le build final est attesté par un journal, et non reproduit pendant cette revue.

## 6. Vérifications matérielles à effectuer avant validation

1. Avec une sonde logique, vérifier PL haut puis bas, CP/horloge, trois octets, bit de poids faible en premier et fréquence réelle inférieure à 1 MHz.
2. Vérifier au scope le CSn AS5047P haut pendant chaque capture HEF, y compris au démarrage et après timeout/erreur, et confirmer le retour aux paramètres SPI encodeur avant la lecture suivante.
3. Comparer les erreurs encodeur/compteurs de contention avec HEF désactivé, activé sans chaîne physique, puis chaîne raccordée ; vérifier l’état électrique de MISO dans ces trois cas.
4. Mesurer la périodicité de polling, les lectures encodeur manquées, la latence FFB/HID et l’absence de dérive pendant un fonctionnement prolongé.
5. Valider le brut, l’état filtré et les sorties HID/SimHub sur les 24 bits avec le montage validé par l’utilisateur, sans changer le mapping.
6. Sur banc EEPROM avec sauvegarde récupérable, tester la reprise de migration v5 après interruption à chaque écriture et vérifier la conservation des valeurs v4. Ne pas utiliser `sys.eeformat?` comme diagnostic de routine : son implémentation actuelle efface les pages.

## 7. Conclusion par niveau

- **Conforme :** protections FFB de référence citées plus haut inchangées ; trame HEF complète assemblée avant publication ; polling isolé de la boucle FFB ; arbitrage SPI commun aux clients SPI3 trouvés ; migration v5 ordonnée et rejouable pour les échecs de write simulés ; adresse EEPROM du masque séparée des adresses moteur EAGABRIEL ; refus d’armement quand le stockage n’est pas prêt.
- **À corriger avant d’autoriser l’essai sur la carte :** C-01, C-02, M-01, M-02 et M-03. Les trois derniers ont des conséquences fonctionnelles/persistance, mais C-01/C-02 justifient à eux seuls la conclusion restrictive.
- **Verdict demandé : `NON RECOMMANDÉ POUR ESSAIS MATÉRIELS`.** Les journaux de build et tests software réussis ne neutralisent pas les voies de perte EEPROM. La cause exacte des erreurs encodeur observées avec HEF activé n’est pas démontrée par l’audit statique : l’arbitre encodeur évite de transformer une simple contention en erreur encodeur, tandis que l’interaction électrique et la contention DRV8301 doivent encore être vérifiées sur banc.
