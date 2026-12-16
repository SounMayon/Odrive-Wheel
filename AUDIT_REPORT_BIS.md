# AUDIT_REPORT_BIS.md — Audit technique indépendant de FINAL

**Date :** 16 décembre 2026  
**Branche examinée :** `FINAL`  
**Commit exact audité :** `d3f191398675735169c882a403df19a82aec3b90`  
**Références comparées :** `eagabriel/Odrive-Wheel`, `SounMayon/Odrive-Wheel:main` (ADDD), `SounMayon/Odrive-Wheel:HEF4021B` (ADDD-patched).

## 1. Périmètre et méthode

Cet audit porte sur le contenu source réellement présent dans le commit indiqué, et non sur les conclusions de `PHASE1_ANALYSIS.md`, `INTEGRATION_REPORT.md` ou de l'ancien `AUDIT_REPORT.md`. Ces documents ont été lus comme contexte, puis les affirmations importantes ont été confrontées aux sources, aux scripts, aux tests et aux journaux GitHub Actions disponibles.

Aucun code firmware, script, test ou fichier existant n'a été modifié. Le seul fichier créé par cet audit est `AUDIT_REPORT_BIS.md`.

Aucune installation, restauration de dépendances, mise à jour de sous-module, génération de code ou compilation n'a été lancée. Aucun test n'a été relancé : il n'y a pas de checkout local exploitable dans cet environnement et le script de build du dépôt peut effectuer des opérations réseau et installer des dépendances. Les journaux Actions disponibles concernent des commits antérieurs au commit audité.

Les numéros de ligne ci-dessous sont ceux des fichiers de `FINAL` au commit indiqué. Les constats de sécurité liés au MT6835 ne s'appliquent que lorsque ce mode d'encodeur est sélectionné. Le mapping physique HEF validé par l'utilisateur n'est pas remis en question.

## 2. Conclusion exécutive

**Verdict : NON RECOMMANDÉ POUR ESSAIS MATÉRIELS**

Deux défauts justifient à eux seuls ce verdict :

1. **La migration EEPROM v5→v4 efface les paramètres moteur EAGABRIEL aux adresses `0x0275/0x0276` même lorsque le masque HEF n'est pas marqué valide.** Le test de migration valide explicitement cet effacement au lieu de vérifier la conservation de ces paramètres.
2. **Les commandes MT6835 ne constituent pas une barrière sûre contre l'armement :** `sys.mtwrite` peut modifier des registres sans vérifier l'état moteur ; `sys.mteeprom?` exécute une programmation EEPROM et suspend les lectures d'angle pendant 6,5 s, alors que l'armement peut intervenir après le simple contrôle `is_armed_`.

Le pipeline de lecture HEF ne publie pas d'échantillon partiel. L'arbitrage SPI polled/HEF/DMA est correctement réservé dans les sections critiques et les clients de production identifiés utilisent le même arbitre. Les protections FlashGuard des sauvegardes runtime et de la NVM ODrive sont globalement cohérentes. Plusieurs anomalies de l'ancien `AUDIT_REPORT.md` ont effectivement été corrigées dans le code actuel ; elles ne doivent pas être recopiées comme si elles étaient encore présentes.

## 3. Synthèse des constats

| ID | Catégorie | Constat |
|---|---|---|
| C-01 | **CRITIQUE** | La migration v5→v4 efface `ADR_MOTOR_FF_FLAGS` et `ADR_MOTOR_BEMF_HZ_X10` même lorsque le masque HEF n'est pas valide ; les erreurs de lecture sont confondues avec l'absence de données. |
| C-02 | **CRITIQUE** | La programmation EEPROM MT6835 peut suspendre les lectures d'angle 6,5 s alors qu'un armement concurrent reste possible. |
| M-01 | **MAJEUR** | `sys.mtwrite` peut modifier un registre MT6835 pendant que le moteur est armé. |
| M-02 | **MAJEUR** | Les réglages EQ et plusieurs paramètres Axis/OscillationGuard sont modifiés depuis la tâche USB sans verrou commun avec le calcul FFB. |
| m-01 | **MINEUR** | Les index HID configurables des boutons GPIO peuvent entrer en collision avec les bits HEF 8–31. |
| m-02 | **MINEUR** | `s_storage_initialized` est une variable partagée non atomique, lue et écrite depuis des contextes de tâches différents. |
| m-03 | **MINEUR** | Si le masque sauvegardé est absent ou corrompu, le démarrage active un masque par défaut de 24 bits à 1 lorsque GPIO6 reste activé. |
| m-04 | **MINEUR** | La voie DMA de l'arbitre n'a pas de timeout si le callback de fin n'arrive jamais ; elle n'a toutefois aucun site d'appel productif identifié dans le firmware compilé actuel. |
| m-05 | **MINEUR** | Le script de build peut mettre à jour des sous-modules, télécharger des scripts et installer des dépendances automatiquement. |
| m-06 | **MINEUR** | La couverture de tests ne démontre pas les scénarios de lecture EEPROM en erreur, l'arbitrage SPI réel, les courses inter-tâches ni le comportement matériel HEF. |
| m-07 | **MINEUR** | Le firmware ne détecte pas la présence électrique de la chaîne HEF ; une trame de trois octets terminée par `HAL_OK` est considérée exploitable. |
| m-08 | **MINEUR** | Le transfert DRV8301 peut réserver SPI3 jusqu'à 100 ms sur un timeout HAL, pendant lesquels l'encodeur ne fait que compter des contentions et sauter des échantillons. |
| m-09 | **MINEUR** | La documentation de `transfer()` promet d'attendre un bus occupé, alors que l'implémentation retourne immédiatement `false` avec `contended=true`. |

---

## 4. Anomalies détaillées

### C-01 — Perte de paramètres moteur pendant la migration v5→v4

**Catégorie : CRITIQUE**  
**Confiance : élevée sur le chemin d'effacement ; élevée sur la perte si les anciennes valeurs sont présentes.**

1. **Fichiers et fonctions :**
   - `Odrive-Wheel/src/hef_eeprom_migration.c`, `hef_eeprom_migrate_patched_v5()`, lignes **19–45** et **59–64**.
   - `Odrive-Wheel/src/ffb_task.cpp`, `eeprom_migration_read()`, lignes **518–520**.
   - `Odrive-Wheel/src/ffb_task.cpp`, chargement des paramètres moteur, lignes **684–695**, et sauvegarde, lignes **1234–1243**.
   - `Odrive-Wheel/inc/eeprom_addresses.h`, définitions `ADR_MOTOR_FF_FLAGS`, `ADR_MOTOR_BEMF_HZ_X10`, `ADR_T300_MASK_LO/HI`, lignes **128–148**.
   - `Odrive-Wheel/tests/host/test_hef_eeprom_migration.cpp`, lignes **36–57** et **78–82**.

2. **Scénario de reproduction :**
   - Partir d'une EEPROM au cookie v5.
   - Laisser le bit `GPIO6_CFG_HEF4021_MASK_VALID` absent ou à zéro, par exemple parce que HEF n'a jamais été configuré/sauvegardé.
   - Conserver des valeurs moteur EAGABRIEL valides dans `0x0275` et `0x0276`.
   - Démarrer FINAL.
   - Le code fixe `mask_lo` et `mask_hi` à `0xFFFF` lorsque `mask_valid` est faux, écrit ces valeurs dans les nouvelles adresses du masque, puis efface **inconditionnellement** `ADR_MOTOR_FF_FLAGS` et `ADR_MOTOR_BEMF_HZ_X10` avant d'écrire le cookie v4.

   Un second scénario mène au même chemin : `eeprom_migration_read()` retourne seulement un booléen (`EE_ReadVariable(...) == 0`). Une erreur de lecture de `ADR_GPIO6_CFG` est donc traitée comme « configuration absente / masque non valide », sans distinguer une erreur de lecture d'une absence normale.

3. **Conséquence potentielle :**
   - `0x0275` contient en v4 `ADR_MOTOR_FF_FLAGS` (R·I feed-forward et deadband soft).
   - `0x0276` contient `ADR_MOTOR_BEMF_HZ_X10`.
   - Ces valeurs sont effectivement chargées au démarrage dans `ffb_task.cpp:688–695` et réécrites par `ffb_task.cpp:1240–1243`.
   - Leur remplacement par `0xFFFF` les fait disparaître et laisse les valeurs compilées par défaut. Cela peut modifier le comportement de la boucle de courant et constitue une perte de paramètres persistants.
   - Lorsque le masque est marqué valide dans v5, les anciennes adresses contiennent déjà le masque HEF et les anciens paramètres moteur ne sont plus récupérables depuis ces deux mots. Lorsque le masque n'est **pas** valide, ces mots peuvent encore contenir les paramètres moteur d'origine : FINAL les efface tout de même.

4. **Défaut de couverture du test :**
   - Le test `patched_v5(false)` conserve des valeurs dans `0x0275/0x0276`, mais `assert_migrated()` exige qu'elles deviennent `0xFFFF` (lignes **48–57** et **78–82**).
   - Il ne vérifie comme paramètre préservé que `0x0204`, qui n'est pas l'une des deux adresses en collision.
   - Le faux stockage ne simule aucune erreur de lecture : `read_value()` retourne seulement faux quand l'adresse est absente (lignes **15–19**).

5. **Confiance :** élevée. Le scénario `mask_valid=false` est déterministe et le test actuel valide explicitement le résultat destructif.

### C-02 — Programmation EEPROM MT6835 sans réservation contre l'armement

**Catégorie : CRITIQUE**  
**Confiance : élevée sur la course ; moyenne à élevée sur la conséquence physique, conditionnelle au mode MT6835.**

1. **Fichiers et fonctions :**
   - `Odrive-Wheel/src/odrive_bridge.cpp`, `odrive_bridge_mt6835_program_eeprom()`, lignes **215–232**.
   - `Odrive-Wheel/src/odrive_bridge.cpp`, `enc_spi_thread()`, lignes **26–42**, particulièrement **35–41**.
   - `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/motor.cpp`, `Motor::arm()`, lignes **214–257**.
   - `Odrive-Wheel/src/cmd_table.cpp`, `h_sys_mtzero()`, lignes **1088–1093**, et `h_sys_mteeprom()`, lignes **1096–1101**.

2. **Scénario de reproduction :**
   - En mode MT6835, moteur désarmé, exécuter `sys.mteeprom!` (ou `sys.mteeprom?`, qui est également accepté).
   - `h_sys_mtzero()` et `h_sys_mteeprom()` acceptent aussi `CMD_TYPE_GET` : une requête `?` exécute donc une action mutante (mise à zéro volatile ou programmation EEPROM), au lieu d'être une lecture.
   - `odrive_bridge_mt6835_program_eeprom()` vérifie `motor_.is_armed_`, fixe ensuite `mt6835_spi_pause_until_tick_ = now + 6500`, puis attend deux ticks avec `osDelay(2)`.
   - Pendant ou après cette fenêtre, demander le closed loop depuis une autre tâche.
   - `Motor::arm()` réserve uniquement le FlashGuard via `odrive_bridge_flash_arm_begin()`. La programmation MT6835 n'a pas positionné `s_flash_guard.busy` et n'a pas réservé `arm_in_progress`. L'armement peut donc réussir.

3. **Conséquence potentielle :**
   - `enc_spi_thread()` saute toutes les lectures pendant la fenêtre de pause de 6,5 s.
   - Le commentaire du code indique explicitement que `pos_abs_` reste figé pendant cette période.
   - Si le moteur s'arme pendant cette pause, la boucle FOC peut fonctionner sans nouvelles lectures d'angle MT6835 pendant plusieurs secondes. Une estimation de position figée ou périmée peut entraîner une erreur de retour de position et un couple non maîtrisé.
   - La vérification `is_armed_` au début de la fonction ne ferme pas la course avec la transition d'armement.

4. **Confiance :** élevée sur la séquence logicielle et l'absence de réservation commune ; moyenne sur le comportement mécanique exact, qui dépend de la configuration et de la dynamique de la boucle.

### M-01 — Écriture arbitraire de registres MT6835 possible moteur armé

**Catégorie : MAJEUR**  
**Confiance : élevée sur l'absence de garde ; moyenne sur le symptôme mécanique.**

1. **Fichiers et fonctions :**
   - `Odrive-Wheel/src/cmd_table.cpp`, `h_sys_mtwrite()`, lignes **1068–1085**.
   - `Odrive-Wheel/src/odrive_bridge.cpp`, `odrive_bridge_mt6835_write_reg()`, lignes **202–205**.
   - `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/encoder.cpp`, `Encoder::mt6835_write_reg()`, lignes **810–812**.

2. **Scénario de reproduction :**
   - Sélectionner le mode MT6835.
   - Armer le moteur.
   - Envoyer `sys.mtwrite=<adresse> <valeur>` pour un registre affectant le zéro, la configuration ou la mesure de l'encodeur.
   - Le handler valide le type et les bornes adresse/valeur, mais ne vérifie pas `motor_.is_armed_`. Le bridge ne fait que vérifier les bornes `0..0xFFF` et `0..0xFF`, puis appelle `mt6835_write_reg()`.

3. **Conséquence potentielle :**
   - Une écriture sur un registre influençant l'angle ou la configuration du capteur peut modifier la mesure utilisée par le FOC alors que le moteur est armé.
   - Une discontinuité de l'angle estimé peut provoquer un à-coup de couple ou une perte de stabilité.
   - Le contrôle de désarmement présent dans `mtzero` et `mteeprom` n'est pas appliqué à la commande générique `mtwrite`.

4. **Confiance :** élevée sur le bypass ; moyenne sur l'effet, qui dépend du registre ciblé. Ce chemin est également présent dans EAGABRIEL : il s'agit d'un risque hérité, pas d'une modification introduite par FINAL.

### M-02 — Mise à jour EQ/OscillationGuard non synchronisée avec le calcul FFB

**Catégorie : MAJEUR**  
**Confiance : élevée sur l'absence de verrou commun ; moyenne sur la manifestation observable.**

1. **Fichiers et fonctions :**
   - `Odrive-Wheel/src/ffb_task.cpp`, `ffb_eq_set_gain_db()`, lignes **976–981**.
   - `Odrive-Wheel/src/EqCascade.cpp`, `EqCascade::setGain()`, lignes **46–50**, et `process()`, lignes **69–86**.
   - `Odrive-Wheel/src/ffb_task.cpp`, setters `ffb_set_axis_oscguard()` et `ffb_set_axis_oscj()`, lignes **1516–1522**.
   - `Odrive-Wheel/src/EffectsCalculator.cpp`, `calculateEffects()`, lignes **187–190**, qui prend `EffectsStateGuard`.
   - `Odrive-Wheel/src/usb_tinyusb_glue.cpp`, tâche USB de priorité `osPriorityNormal`, lignes **47–69** et **217–219** ; `ffb_task.cpp:778` crée le thread FFB en `osPriorityAboveNormal`.

2. **Scénario de reproduction :**
   - Pendant que la tâche FFB traite une trame, envoyer depuis USB une modification `eq.*` ou `axis.osc*`.
   - `ffb_eq_set_gain_db()` appelle directement `EqCascade::setGain()`. Cette fonction modifie `gain_db_`, recalcule les biquads et actualise bypass/normalisation sans section critique ni mutex.
   - Le mutex `EffectsStateGuard` pris dans `calculateEffects()` ne protège pas ce setter.
   - Les setters OscillationGuard écrivent également directement dans `s_axis_raw->oscGuard_.cfg` sans verrou commun.

3. **Conséquence potentielle :**
   - La tâche FFB peut lire des coefficients ou paramètres pendant leur mise à jour et traiter une trame avec un état intermédiaire.
   - Le symptôme attendu est un échantillon de force calculé avec des coefficients/configurations mélangés ; aucune corruption persistante n'est démontrée.
   - Les fichiers `EqCascade` et les setters concernés sont hérités d'EAGABRIEL ; ce constat ne signifie pas que FINAL a modifié l'algorithme EQ.

4. **Confiance :** élevée sur l'absence de synchronisation ; moyenne sur l'amplitude d'un éventuel transitoire.

### m-01 — Collision possible entre boutons GPIO configurables et boutons HEF

**Catégorie : MINEUR**  
**Confiance : élevée sur le chevauchement d'index.**

1. **Fichiers et fonctions :**
   - `Odrive-Wheel/src/gpio_inputs.cpp`, `gpio_cfg_t`, lignes **66–74**, `gpio_inputs_set_idx()`, lignes **374–378**, et fusion des boutons GPIO, lignes **257–265**.
   - `Odrive-Wheel/src/t300_buttons.cpp`, `t300_buttons_merge_hid()`, lignes **306–314**.

2. **Scénario de reproduction :**
   - Configurer une entrée GPIO en mode bouton avec `idx=8`.
   - Appuyer sur cette entrée, puis sur le bit HEF 0.
   - Les deux chemins écrivent le bit HID 8.

3. **Conséquence potentielle :**
   - Les boutons GPIO peuvent partager les mêmes index HID 8–31 que les 24 boutons HEF, donc Button09–Button32.
   - Le bitmask fusionné fait un OR ; le destinataire ne peut pas distinguer la source.
   - Le mapping HEF lui-même est cohérent : bit HEF 0 → bit HID 8 → Button09, jusqu'au bit HEF 23 → bit HID 31 → Button32. Le problème est l'absence de réservation/avertissement sur les index GPIO déjà configurables de 0 à 63.

4. **Confiance :** élevée sur le chevauchement ; l'impact dépend de la configuration GPIO voulue.

### m-02 — Drapeau de stockage partagé non atomique

**Catégorie : MINEUR**  
**Confiance : élevée sur l'absence de synchronisation ; faible à moyenne sur l'effet.**

1. **Fichier et fonctions :**
   - `Odrive-Wheel/src/ffb_task.cpp`, déclaration `s_storage_initialized`, ligne **509** ; lecture dans `ffb_storage_ready()`, lignes **708–710** ; écriture dans `ffb_eeformat()`, lignes **1416–1424**.
   - `Odrive-Wheel/src/t300_buttons.cpp`, lecture dans `t300_buttons_set_enabled()`, lignes **201–205**.

2. **Scénario de reproduction :**
   - Exécuter une récupération `sys.eeformat!` pendant qu'une commande tente simultanément d'activer HEF.
   - `ffb_eeformat()` écrit `s_storage_initialized=false`, tandis que `ffb_storage_ready()` peut lire la variable depuis une autre tâche sans section critique ni opération atomique.

3. **Conséquence potentielle :**
   - Le lecteur peut observer une valeur obsolète et autoriser temporairement l'activation du polling HEF alors que le stockage vient d'être déclaré indisponible.
   - Le FlashGuard lui-même est séparément protégé par sections critiques ; cette course ne contourne donc pas la protection d'armement ni l'exclusion des écritures Flash.

4. **Confiance :** élevée sur l'accès partagé non synchronisé ; faible à moyenne sur l'impact pratique.

### m-03 — Masque par défaut « tout activé » en cas de masque invalide

**Catégorie : MINEUR**  
**Confiance : élevée sur le comportement.**

1. **Fichier et fonction :** `Odrive-Wheel/src/t300_buttons.cpp`, initialisation `t300_buttons_init()`, lignes **112–135**.

2. **Scénario de reproduction :**
   - Démarrer avec GPIO6 configuré et activé, mais avec des commits/CRC du masque HEF absents ou corrompus.
   - `hef_mask_store_load()` ne renvoie ni `OK` ni `LEGACY`.
   - Le code remplace alors le masque par `T300_BUTTON_MASK`, soit les 24 bits à 1, tandis que `s_enabled` dépend du bit ENABLED de GPIO6 et non de la validité du masque.

3. **Conséquence potentielle :**
   - Les 24 boutons sont transmis sans filtrage de masque, même si l'ancien masque utilisateur désactivait certains boutons.
   - Le statut de validité permet de diagnostiquer la situation, mais le comportement de repli n'est pas « aucun bouton ».

4. **Confiance :** élevée. L'effet utilisateur dépend des boutons réellement présents et de la configuration de l'application.

### m-04 — Voie DMA sans watchdog de fin

**Catégorie : MINEUR**  
**Confiance : élevée sur l'absence de timeout ; faible sur la probabilité actuelle.**

1. **Fichier et fonctions :** `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp`, `transfer_async()` et `start_async_queue()`, lignes **35–101**, ainsi que `on_complete()`, lignes **233–253**.

2. **Scénario de reproduction :**
   - Ajouter un client DMA, démarrer une transaction, puis empêcher le callback DMA de fin d'être délivré.
   - Aucun timeout ou mécanisme de libération périodique ne remet `async_active_` à faux dans ce cas.

3. **Conséquence potentielle :**
   - L'arbitre reste occupé ; les clients polled, encodeur et HEF refusent ensuite leurs transactions.
   - Aucun site d'appel productif à `transfer_async()` n'a été trouvé dans les sources compilées actuelles : l'encodeur utilise explicitement `transfer()` polled, le DRV8301 utilise aussi le chemin polled, et HEF utilise `transfer_latch_high()`. Le risque est donc latent dans le firmware actuel.

4. **Confiance :** élevée sur le comportement si callback perdu ; faible sur sa probabilité puisque le chemin DMA n'est pas utilisé actuellement.

### m-05 — Script de build avec actions automatiques

**Catégorie : MINEUR**  
**Confiance : élevée.**

1. **Fichier et fonctions :** `build-local.ps1`, sous-modules lignes **44–54**, `Ensure-ToolFile` et téléchargements lignes **77–89**, installation pip lignes **111–118**.

2. **Scénario de reproduction :**
   - Lancer le script sans `-SkipSubmoduleInit), avec un sous-module absent ou incomplet, un script outil absent ou des modules Python manquants.
   - Le script lance `git submodule update --init --recursive`, télécharge des fichiers depuis GitHub et peut lancer `pip install`.

3. **Conséquence potentielle :**
   - Le script n'est pas un test offline/read-only garanti.
   - Il peut modifier les sous-modules, télécharger des versions d'outils externes ou installer des dépendances. Il régénère aussi les fichiers autogen et nettoie/reconstruit le dossier de build dans son chemin normal.
   - Ce script n'a pas été exécuté pendant cet audit.

4. **Confiance :** élevée, les appels sont explicites dans le script.

### m-06 — Couverture de tests incomplète pour les risques identifiés

**Catégorie : MINEUR**  
**Confiance : élevée sur les scénarios absents des tests examinés.**

1. **Fichiers et tests :**
   - `Odrive-Wheel/tests/host/test_hef_eeprom_migration.cpp:15–28, 36–57, 67–82`.
   - `Odrive-Wheel/tests/host/test_flash_guard.cpp:6–57`.
   - `Odrive-Wheel/tests/host/test_hef_mask_store.cpp:52–130`.
   - `Odrive-Wheel/tests/test_simhub_plugin.ps1:44–71`.
   - `Odrive-Wheel/tests/test_webhid_reports.cjs:1–48`.

2. **Scénario non couvert :**
   - Injecter une erreur de lecture de `ADR_GPIO6_CFG` pendant la migration.
   - Vérifier la conservation de `ADR_MOTOR_FF_FLAGS` et `ADR_MOTOR_BEMF_HZ_X10` lorsque le masque n'est pas valide.
   - Simuler les interruptions physiques à l'intérieur des opérations Flash EEPROM, et pas uniquement un callback write qui échoue avant mutation.
   - Exécuter des accès SPI DMA/polled/HEF simultanés, un timeout réel, un CSn observé au scope et une panne de callback DMA.
   - Tester les courses EQ/Axis avec le thread FFB et le thread USB.
   - L'arbre contient `test_drv8301_spi_policy.cpp`, qui teste la classification/politique DRV8301, mais aucun test host dédié `test_spi_arbiter` ou `test_t300_buttons` n'a été trouvé.
   - Tester le vrai navigateur Web UI HEF ; `test_webhid_reports.cjs` porte sur des rapports HID FFB, pas sur le panneau HEF.
   - Le test SimHub vérifie le parsing du bitmask et l'indexation Button01–Button32, mais ne charge pas le plugin dans une instance SimHub réelle.
   - Le test FlashGuard est un test séquentiel du modèle d'état, pas une simulation d'ordonnancement RTOS.

3. **Conséquence potentielle :**
   - Les tests démontrent certaines propriétés unitaires, mais ne couvrent pas les chemins inter-tâches, la migration avec erreurs de lecture, ni l'intégration électrique et temporelle.

4. **Confiance :** élevée sur les limites visibles dans les tests.

### m-07 — Absence de détection de présence de la chaîne HEF

**Catégorie : MINEUR**  
**Confiance : élevée sur l'absence de détection ; moyenne sur le symptôme électrique.**

1. **Fichier et fonction :** `Odrive-Wheel/src/t300_buttons.cpp`, `make_spi_config()`, lignes **41–54**, et `t300_buttons_update()`, lignes **154–194**.

2. **Scénario de reproduction :**
   - Activer HEF avec la chaîne absente ou MISO non piloté.
   - Si le transfert de trois octets termine tout de même avec `HAL_OK`, le code assemble et publie le mot reçu après l'anti-rebond.

3. **Conséquence potentielle :**
   - Une ligne MISO flottante ou un état électrique constant peut être interprété comme des boutons, après trois échantillons stables.
   - Le code ne dispose ni de CRC HEF ni d'un identifiant de présence. Le mapping physique validé n'est pas remis en cause.

4. **Confiance :** élevée sur l'absence de détection ; moyenne sur l'apparition de boutons fantômes, dépendante du câblage et des niveaux électriques.

### m-09 — Contrat de timeout documenté différemment du comportement réel

**Catégorie : MINEUR**  
**Confiance : élevée.**

1. **Fichiers et fonctions :** `stm32_spi_arbiter.hpp:61–79` et `stm32_spi_arbiter.cpp:108–125`.
2. **Scénario de reproduction :** appeler `transfer()` pendant que `bus_reserved_`, `async_active_` ou une tâche DMA est active.
3. **Conséquence potentielle :** le commentaire public promet une attente jusqu'à libération ou timeout ; l'implémentation renvoie immédiatement `false` et marque la contention. Les clients actuels inspectés traitent ce retour, mais un futur client pourrait le prendre pour une erreur matérielle ou croire qu'un délai d'attente a été respecté.
4. **Confiance :** élevée sur l'écart documentation/implémentation ; aucun défaut observé dans les clients actuels.

### m-08 — Timeout DRV8301 long pouvant monopoliser SPI3

**Catégorie : MINEUR**  
**Confiance : élevée sur la durée de réservation ; moyenne sur l'effet moteur.**

1. **Fichiers et fonctions :** `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/DRV8301/drv8301.cpp`, `Drv8301::transfer_word()`, lignes **260–270** ; `stm32_spi_arbiter.cpp:148–173` ; `MotorControl/encoder.cpp:716–730`.
2. **Scénario de reproduction :** provoquer un transfert HAL DRV8301 qui ne termine pas normalement. Le client passe `timeout_ms=100` à l'arbitre ; pendant l'attente, `bus_reserved_` reste détenu. Les demandes encodeur arrivent en contention et sont sautées.
3. **Conséquence potentielle :** jusqu'à 100 ms de réservation SPI3 sur ce chemin d'erreur, avec plusieurs échantillons encodeur non lus et extrapolation PLL de la dernière position. Le FFB ne bloque pas sur SPI, mais la fraîcheur de l'angle peut être réduite. Le chemin normal termine bien avant le timeout ; ce constat concerne le cas de panne HAL.
4. **Confiance :** élevée sur le timeout et l'exclusion ; moyenne sur le résultat mécanique, qui dépend de la réaction des protections moteur à la panne DRV.

---

## 5. Vérifications conformes dans le code actuel

### 5.1 Chaîne FFB, filtres, EQ, AxisSafety, OscillationGuard, EffectsCalculator et HidFFB

Comparaison SHA des fichiers de `FINAL` avec `eagabriel/Odrive-Wheel` :

| Fichier | Résultat |
|---|---|
| `inc/AxisSafety.h` | Identique — SHA `86eb944e0563f5bc856d635a65377d408d0c6291` |
| `inc/OscillationGuard.h` | Identique — SHA `a501f95d854d69501cfb55872ad2943a35338da6` |
| `inc/Filters.h` / `src/Filters.cpp` | Identiques |
| `inc/EqCascade.h` / `src/EqCascade.cpp` | Identiques |
| `inc/HidFFB.h` / `src/HidFFB.cpp` | Identiques |
| `inc/EffectsCalculator.h` | Différence limitée à la déclaration de `saveFlashChecked()` (ligne **120**) |
| `src/EffectsCalculator.cpp` | Différence limitée au chemin de persistance et au comptage d'erreurs, lignes **664–719** |

La logique de calcul des effets et de génération HID n'a pas été remplacée. `EffectsCalculator::saveFlashChecked()` passe les valeurs à `effects_flash_store_write()` et remonte les nombres d'écritures/erreurs. `ffb_save_flash()` additionne ces erreurs aux autres écritures et les expose via `sys.save`/`sys.savestat` (`ffb_task.cpp:1190–1193`, `cmd_table.cpp:186–199`). L'ancien défaut M-03 de `AUDIT_REPORT.md` — ignorer les retours des écritures effets — est donc corrigé dans le chemin de sauvegarde réellement utilisé.

Dans `ffb_task.cpp`, le calcul FFB reste dans sa boucle dédiée ; le polling HEF est une tâche séparée de priorité basse. La fusion HID lit l'état HEF déjà mis en cache et ne réalise aucune transaction SPI dans la boucle FFB.

Réserve distincte : les setters EQ/OscillationGuard ne prennent pas le même verrou que le calcul, comme décrit en M-02. L'absence de modification des algorithmes de référence ne prouve donc pas l'absence de course lors d'un réglage live.

### 5.1 bis Modifications firmware moteur/ODrive par rapport à EAGABRIEL

Les différences importantes relevées dans les sources moteur sont les suivantes :

- **`Motor::arm()` — `MotorControl/motor.cpp:214–257` :** ajout de `odrive_bridge_flash_arm_begin/end`. La réservation est prise avant la libération du frein et relâchée après le résultat d'armement. Elle empêche une sauvegarde/effacement Flash concurrent avec l'armement. Le calcul de courant et la loi de couple ne sont pas modifiés par cet ajout.
- **`Axis::run_lockin_spin()` — `MotorControl/axis.cpp:185–220` :** ajout d'un callback `on_armed`, appelé seulement après que `Motor::arm()` a réussi. Les calibrations encodeur déplacent dans ce callback l'initialisation des compteurs/états de mesure ; une tentative refusée par FlashGuard ne détruit donc pas les valeurs précédemment calibrées.
- **Gestion de refus d'armement et arrêt — `MotorControl/axis.cpp:264–264, 334–358, 383–423` :** les chemins qui démarrent le closed loop et le homing propagent le refus ; l'état homed et l'erreur endstop précédente sont restaurés si le démarrage a été refusé. L'arrêt annule aussi une calibration anticogging partielle. Ces changements protègent l'état de configuration ; ils ne changent pas le calcul FFB.
- **`Encoder` — `MotorControl/encoder.cpp:296–302, 348–352, 415–425` :** les états de calibration index/hall ne sont initialisés qu'après armement effectif. Pour le transfert SPI absolu, l'encodeur utilise le chemin polled de l'arbitre ; une contention est comptée comme échantillon manqué et laisse le PLL interpoler la dernière position valide (`encoder.cpp:716–730`). Une vraie erreur HAL reste transmise au callback d'erreur encodeur.
- **`Drv8301` — `Drivers/DRV8301/drv8301.cpp:89–127, 148–170, 234–311` :** ajout d'un résultat SPI à trois états (succès, contention, erreur matérielle), d'un cache des derniers registres de statut et d'une temporisation de reprise après contention. Cela évite de transformer une réservation HEF/encodeur normale en faux défaut matériel. Les transferts restent sur l'arbitre partagé.
- **NVM ODrive — `MotorControl/main.cpp:175–221` :** les opérations de sauvegarde et d'effacement NVM sont entourées de `odrive_bridge_flash_begin/end`. Le chargement de configuration au démarrage reste une lecture et n'est pas bloqué.
- **`ffb_task.cpp` :** ajouts de l'initialisation stockage précoce, du chemin de migration, du thread HEF et du comptage des erreurs de sauvegarde. La boucle de calcul FFB existante n'a pas été remplacée.
- **`board_v3.cpp` et `stm32_spi_arbiter.cpp/.hpp` :** les deux DRV8301, les encodeurs et HEF partagent l'instance SPI3 ; les callbacks SPI3 rejoignent le même arbitre.

Ces changements sont cohérents avec l'objectif d'exclusion des opérations Flash et de contention SPI. Leur innocuité reste conditionnée par les réserves identifiées en C-01, C-02, M-01 et M-02 : FlashGuard ne couvre pas automatiquement les opérations de maintenance MT6835, et les paramètres FFB live ne sont pas tous synchronisés.

### 5.2 Lecture HEF : ordre des octets, brut, filtré, anti-rebond et publication

Fichier `Odrive-Wheel/src/t300_buttons.cpp` :

- `make_spi_config()`, lignes **41–54** : SPI maître, 8 bits, CPOL bas, deuxième front, LSB-first, préscaler 64 (commenté environ 656 kHz).
- `t300_buttons_update()`, lignes **154–165** : tampon local `rx[3]`, appel unique à `transfer_latch_high()`; en cas d'échec, la fonction sort sans publier.
- Lignes **169–173** : assemblage 24 bits dans l'ordre `rx[0]` → bits 0–7, `rx[1]` → bits 8–15, `rx[2]` → bits 16–23 ; l'inversion s'applique ensuite à l'état logique, pas au brut.
- Lignes **175–190** : anti-rebond puis publication du brut et de l'état filtré dans une section critique.
- Lignes **158–164** : contention SPI et vraie erreur de transfert ont des compteurs distincts.

**Échantillon partiel : CONFORME.** Aucun octet n'est copié dans les variables publiques avant le succès complet du transfert de trois octets. Un tampon local partiellement rempli après timeout n'est pas publié. Le brut et le filtré sont des états distincts ; les instantanés cohérents passent par la fonction de snapshot.

Le masque 24 bits est appliqué au moment de la fusion HID (`t300_buttons.cpp:306–314`), pas à la valeur brute de diagnostic. Les commandes série exposent brut, état filtré, masque, activation et statistiques dans `cmd_table.cpp:416–480`. Le panneau Web traduit le numéro de mode UI 5 vers le mode firmware 4 et utilise les commandes HEF dans `tools/odrive-wheel.html` (notamment autour des lignes **6187–6231**, **6344–6379** et **6430–6515**).

### 5.3 Concurrence des données HEF et configuration GPIO

- `s_raw_frame`, `s_state`, `s_mask`, `s_enabled`, `s_reading`, les compteurs et les drapeaux de reset sont manipulés par des opérations atomiques dans `t300_buttons.cpp`.
- Les variables de candidat et compteurs d'anti-rebond sont écrits par la seule tâche de polling ; le reset inter-tâches est demandé par un drapeau atomique.
- `gpio_inputs.cpp:76–80` copie `s_cfg` dans une section critique ; getters et setters utilisent ce snapshot ou une section critique. L'ancien constat m-01 de `AUDIT_REPORT.md` sur une structure GPIO non synchronisée est donc périmé.
- `t300_buttons_set_enabled()` réinitialise l'état publié dans une section critique et le changement de mode GPIO6 refuse la transition si une lecture HEF est en cours (`gpio_inputs.cpp:343–365`).
- La réserve restante est le drapeau `s_storage_initialized` non atomique décrit en m-02.

### 5.4 HID et publication SimHub

- `t300_buttons_merge_hid()` applique `state & mask`, puis décale de 8 : les 24 bits occupent bien les positions HID 8 à 31, donc Button09 à Button32.
- Le format de rapport HID FFB et `HidFFB.cpp` sont identiques à EAGABRIEL.
- `tests/test_simhub_plugin.ps1:44–53` vérifie le bitmask `0xFFFFFF00` et l'indexation Button01–Button32.
- Le code SimHub lit le bitmask 64 bits ; aucun changement de descripteur HID n'est nécessaire pour cette plage.
- La seule réserve d'indexation est la collision possible avec les boutons GPIO configurables, m-01.

### 5.5 Arbitrage SPI3

Fichiers examinés :
- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.cpp`
- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/stm32_spi_arbiter.hpp`
- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/MotorControl/encoder.cpp`
- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/DRV8301/drv8301.cpp`
- `Odrive-Wheel/src/t300_buttons.cpp`
- `Odrive-Wheel/src/board_v3.cpp`
- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Board/v3/Src/spi.c`
- `ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Board/v3/Src/stm32f4xx_it.c`

Constats conformes :

1. **Exclusion mutuelle :** le transfert polled et le transfert HEF prennent `bus_reserved_` sous `CRITICAL_SECTION` seulement si aucun transfert polled, DMA ou queue active ne possède le bus (`stm32_spi_arbiter.cpp:108–125`, **176–195**).
2. **Réservation avant DMA :** `transfer_async()` positionne `async_active_` et ajoute la tâche dans la section critique avant l'appel à `start_async_queue()` hors section (`63–101`). Les clients polled voient donc l'arbitre occupé avant le démarrage DMA ; aucune fenêtre entre réservation et lancement n'apparaît dans ce chemin.
3. **CSn AS5047P :** le transfert polled met CSn bas après réservation et le remonte avant de libérer le bus (`148–173`). La fin DMA remonte CSn avant de retirer la tâche (`233–253`). HEF ne manipule que PL ; il obtient le bus après libération du client précédent. Il n'y a pas de remise à zéro du CSn AS5047P dans le chemin HEF, mais la séquence normale de l'arbitre garantit que le propriétaire précédent l'a déjà remonté.
4. **Configuration SPI :** les chemins polled et HEF changent CR1/CR2 directement (`127–146`, **198–213**). Ils ne font pas de `HAL_SPI_DeInit/Init`. Le chemin DMA, lui, fait `HAL_SPI_DeInit/Init` dans `start()` (`35–39`), mais ce chemin n'est pas celui de l'encodeur.
5. **Restauration :** il n'y a pas de restauration immédiate après HEF. La configuration est restaurée paresseusement au début de la transaction suivante, qui fournit sa propre `SPI_InitTypeDef` et réécrit CR1/CR2 si nécessaire. C'est cohérent tant que tous les clients SPI3 passent par cet arbitre.
6. **Timeout/erreur :** la réception HEF a un timeout de 1 ms ; PL est remonté et la réservation libérée après le retour HAL (`217–230`). Le chemin encodeur utilise le transfert polled, et la contention est comptée comme échantillon manqué plutôt que comme erreur HAL. Le DRV8301 distingue également contention et erreur matérielle via sa politique SPI.
7. **Tâche FFB :** le thread HEF est `osPriorityLow` et attend 5 ms ; la boucle FFB ne fait que fusionner l'état HEF en cache. Aucun appel SPI n'est dans le calcul FFB. Une contention peut faire manquer un échantillon encodeur, mais le FFB ne bloque pas en attendant la lecture HEF.

**Utilisateurs SPI3 actifs identifiés :**
- les deux DRV8301 via `spi3_arbiter` ;
- les deux encodeurs via `spi3_arbiter` ;
- HEF via `transfer_latch_high()` ;
- `board_v3.cpp` partage le même objet arbitre entre les périphériques et redirige les callbacks SPI3 vers `on_complete()`.
- `spi.c` initialise SPI3 et `stm32f4xx_it.c` distribue l'IRQ HAL ; ces fichiers ne constituent pas des clients de transfert applicatif indépendants.
- Le Makefile compile `Odrive-Wheel/src/board_v3.cpp` ; le fichier upstream `Firmware/Board/v3/board.cpp` n'est pas le fichier board applicatif compilé par cette configuration.
- Aucun autre client SPI3 applicatif direct n'a été identifié dans les sources actives examinées.

**Limites SPI :** `transfer_async()` n'a pas de timeout/watchdog si le callback DMA ne survient jamais (m-04). Le chemin DMA n'a toutefois pas de site d'appel productif identifié actuellement. Aucune mesure de durée réelle, de fréquence, de CSn ou de jitter n'a été faite au scope.

### 5.6 EEPROM, FlashGuard et NVM ODrive

**Adresses :**
- Le tableau `VirtAddVarTab` contient 67 entrées correspondant à `NB_OF_VAR`; les valeurs résolues dans le tableau courant ne présentent pas de doublon.
- Dans FINAL : `ADR_MOTOR_FF_FLAGS=0x0275`, `ADR_MOTOR_BEMF_HZ_X10=0x0276`, `ADR_T300_MASK_LO/HI=0x0277/0x0278), banques/CRC/commits suivants, et marqueur migration `0x0005`.
- Dans HEF4021B v5, `ADR_T300_MASK_LO/HI` étaient `0x0275/0x0276`. La collision entre versions est réelle, même si le tableau final ne contient plus de doublon.

**EEPROM v4 existante :**
- `eeprom_boot_run()` renvoie `EEPROM_BOOT_READY_V4` lorsque le cookie vaut v4, sans appeler la migration ni le formatage (`eeprom_boot_policy.c:65–71`).
- Le chemin normal ne réécrit donc pas les valeurs d'une EEPROM v4 existante.

**Reprise v5 :**
- Pour un masque marqué valide, l'ordre copie les mots de masque vers les nouvelles adresses, écrit le marqueur de migration, puis efface les anciennes adresses et écrit le cookie v4. Les échecs de write simulés sont rejouables.
- La reprise après interruption au niveau des retours de fonction write est testée ; la perte de paramètres décrite en C-01 et les erreurs de lecture ne le sont pas.
- Les données moteur ODrive stockées dans la NVM ODrive ne sont pas directement modifiées par la migration EEPROM FFB. Les deux mots moteur EAGABRIEL en collision, eux, le sont.

**Armement avant stockage prêt :**
- `ffb_init_storage_early()` garde `storage_ready=false` pendant init/migration et ne le met à vrai qu'après succès.
- `Motor::arm()` réserve le FlashGuard avant la libération du frein et garde cette réservation jusqu'à publication de `is_armed_` (`motor.cpp:218–257`).
- Les wrappers `odrive_bridge_flash_begin/end`, `flash_recovery_begin` et `flash_arm_begin/end` sérialisent l'état dans des sections critiques (`odrive_bridge.cpp:251–309`).
- Les opérations de sauvegarde/effacement NVM ODrive sont entourées par le garde dans `MotorControl/main.cpp:175–221`.
- Les écritures runtime MCU identifiées (`ffb_save_flash`, `ffb_eetest`, formatage de récupération, sauvegarde GPIO/HEF/effets) passent par les wrappers de garde. Les helpers génériques EEPROM/Flash ne sont pas eux-mêmes protégés : la sécurité dépend de leurs appelants.
- Les opérations de démarrage `EE_Init`/migration restent possibles avant `storage_ready=true`, tandis que l'armement est refusé.

**Anomalies historiques corrigées dans le code courant :**
- L'ancien formatage automatique sur cookie inconnu/erreur de lecture n'est plus présent : `eeprom_boot_policy.c:39–63, 65–110` ne formate que deux pages vérifiées vierges et sans données ; une erreur ou un cookie inconnu bloque le stockage.
- `sys.eeformat?` est maintenant un statut ; le formatage demande `sys.eeformat=ERASE` puis `sys.eeformat!` avec fenêtre de confirmation (`cmd_table.cpp:293–319`).
- `sys.eetest?` renvoie le statut ; l'écriture test est en EXEC. `sys.eedump?` est en lecture seule (`cmd_table.cpp:202–221`).
- Le masque HEF n'est plus sauvegardé en deux mots sans transaction : `hef_mask_store.c:150–218` écrit la banque inactive, relit les données, vérifie CRC, écrit le commit en dernier et relit le commit/la banque.
- Le DRV8301 distingue désormais une contention SPI d'une vraie erreur matérielle.
- `EffectsCalculator::saveFlashChecked()` remonte les échecs d'écriture.

L'ancien `AUDIT_REPORT.md` est donc périmé sur C-01, C-02, M-01, M-02, M-03 et plusieurs constats mineurs. Son affirmation que `EffectsCalculator` est identique à EAGABRIEL est également inexacte : la déclaration et l'implémentation `saveFlashChecked()` sont des ajouts vérifiés dans FINAL.

---

## 6. Compatibilité avec les anciens firmwares

1. **EAGABRIEL v4 / ADDD main v4 :** les paramètres moteur historiques restent aux adresses `0x0275/0x0276`. Le chemin v4 de FINAL ne lance pas de migration et les paramètres connus sont conservés. Les firmwares plus anciens qui ne connaissent pas les nouvelles adresses HEF ignoreront ces données ; le masque HEF et ses commits ne sont pas rétrocompatibles avec eux.
2. **ADDD-patched / HEF4021B v5 :** incompatibilité de layout explicite. Ce firmware stocke le masque à `0x0275/0x0276` et utilise le cookie v5 ; FINAL déplace le masque à partir de `0x0277` et revient au cookie v4. Reflasher HEF4021B après FINAL n'est pas sûr : il ne comprend ni la nouvelle banque/CRC/commit ni la nouvelle signification des anciennes adresses. Prévoir sauvegarde et procédure de retour dédiée.
3. **Web UI ancienne :** une UI qui ne connaît pas les commandes `t300.*` et la traduction du mode GPIO6 ne peut pas administrer correctement HEF sur FINAL.
4. **HID/SimHub :** le format HID FFB n'a pas changé ; les bits HEF sont dans la plage 8–31 déjà représentable par le bitmask 64 bits. Le test SimHub confirme la numérotation Button09–Button32.

## 7. Scripts, journaux et tests

- L'arbre Git de FINAL au commit audité ne contient aucun fichier `.log`. Les fichiers locaux cités par l'ancien rapport (`build-local-final.log`, `build-local-rerun.log`, `simhub-build-final.log`) ne sont donc pas vérifiables à partir du dépôt GitHub.
- Deux exécutions GitHub Actions « Build Firmware » sont visibles sur la branche, mais la plus récente réussie examinée porte le commit `56204cb5caf960b6bbdb4b40cf34e5a223a66837`, pas le commit audité `d3f191398675735169c882a403df19a82aec3b90`. Elle contient les étapes « Install Dependencies », génération autogen et build firmware ; elle ne constitue pas un test de la tête actuelle et n'exécute pas les tests host décrits plus haut.
- Aucun workflow de build/test réussi n'est associé au commit exact audité dans les exécutions consultées.
- Aucun test n'a été relancé pendant cet audit. Le script `build-local.ps1` peut mettre à jour les sous-modules, télécharger des scripts et installer pip ; l'exécuter aurait contrevenu à la contrainte de ne lancer aucune installation/restauration/mise à jour automatique.
- Aucun build firmware, test host, test navigateur, test SimHub réel ou essai matériel n'est revendiqué par cet audit.

## 8. Verdict final

**NON RECOMMANDÉ POUR ESSAIS MATÉRIELS.**

Avant tout essai matériel, les points bloquants sont :

1. corriger la logique de migration afin de ne jamais effacer les anciens paramètres moteur lorsque le masque v5 n'est pas explicitement valide, et distinguer erreur de lecture / donnée absente ;
2. protéger toutes les opérations MT6835 affectant le zéro, les registres et la programmation EEPROM par une réservation qui bloque réellement l'armement jusqu'à la fin de l'opération ;
3. synchroniser les modifications live EQ/OscillationGuard avec le calcul FFB ;
4. compléter les tests de migration, d'accès concurrents, de timeout SPI et d'intégration HEF/SimHub.

Les vérifications conformes sur le chemin SPI et la publication HEF ne compensent pas la perte potentielle de paramètres moteur ni les chemins MT6835 non exclusifs. Le mapping physique validé par l'utilisateur n'a pas été remis en cause.
