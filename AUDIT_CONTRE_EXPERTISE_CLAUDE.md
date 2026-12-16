# Contre-expertise de l'audit Claude — branche FINAL

**Date :** 16 décembre 2026  
**Dépôt :** `SounMayon/Odrive-Wheel`  
**Branche source contrôlée :** `FINAL`, HEAD `9b215d0c405a9ce9d3b549f0c0d9fe7a8b80c698`  
**Code correspondant au rapport Claude :** `d3f191398675735169c882a403df19a82aec3b90`  
**Méthode :** relecture ciblée du rapport Claude et des fichiers source, tests et rapports de FINAL sur GitHub. Aucun fichier firmware, script ou test n'a été modifié. Aucun build, test, flash ou essai matériel n'a été lancé. Aucune installation, restauration ou mise à jour automatique n'a été lancée.

## 0. Conclusion exécutive

L'audit Claude est **globalement sérieux sur les six constats**, mais il contient des nuances importantes :

| ID Claude | Contre-expertise | Niveau retenu | Décision |
|---|---|---|---|
| M-01 — timeout HEF 1 tick | Défaut de conception confirmé ; fréquence « 4 % » non démontrée ; désynchronisation d'une lecture suivante plausible mais non prouvée sur carte | **MAJEUR** | À corriger/mesurer avant de considérer la lecture HEF fiable |
| M-02 — sauvegarde SimHub | Confirmé de bout en bout | **MAJEUR** | Le plugin peut annoncer une sauvegarde réussie alors que rien n'a été persisté |
| M-03 — Erase global | Confirmé ; le détail de l'interface est plus trompeur que « attente infinie » | **MAJEUR** | Le formatage EEPROM réussit, mais l'effacement NVM ODrive est refusé |
| M-04 — migration v5 | Confirmé ; le scénario d'interruption est effectivement possible dans le code Patched v5 | **MAJEUR** | Une EEPROM v5 partielle peut rester non amorçable sans récupération destructive |
| M-05 — cookie ancien | Confirmé, mais limité aux anciens layouts non pris en charge ; le refus est un choix fail-closed | **MAJEUR** | Prévoir une procédure de migration/récupération explicite |
| M-06 — rapports | Partiellement confirmé ; le nombre « 57 fichiers modifiés » est mal formulé et la gravité est surévaluée | **MINEUR** | Documentation et traçabilité à remettre en cohérence |

**Aucune anomalie CRITIQUE n'est établie par cette contre-expertise limitée aux six constats Claude.** Cela ne vaut pas validation globale de FINAL : cinq anomalies MAJEURES sont confirmées ou confirmées avec réserves. Je ne considérerais donc pas le rapport Claude comme une autorisation sans condition pour des essais prolongés.

### Identité du code contrôlé

Le HEAD actuel de FINAL est postérieur au commit audité par Claude. Le comparatif GitHub entre `d3f1913` et le HEAD actuel montre **un seul fichier ajouté : `AUDIT_REPORT_BIS.md`**. Aucun fichier firmware, script ou test n'a changé entre ces deux commits. Les constats source de Claude s'appliquent donc toujours au code présent.

---

## 1. M-01 — Timeout HEF de 1 tick et état du périphérique SPI après erreur

**Verdict : confirmé sur le défaut de timeout ; partiellement confirmé sur la trame décalée.**  
**Niveau : MAJEUR.**  
**Confiance : élevée sur le timeout trop court et le nettoyage incomplet ; moyenne sur la désynchronisation effective des octets sur la carte.**

### Preuves source

- `Odrive-Wheel/src/t300_buttons.cpp:142–157` : polling minimum de 5 ms, puis appel à `transfer_latch_high(..., 2U, 1U, ...)`. Le timeout HAL transmis est donc **1 ms**.
- `Odrive-Wheel/src/ffb_task.cpp:511–515` : la tâche HEF appelle `t300_buttons_update()`, puis `osDelay(5U)`.
- `Odrive-Wheel/src/ffb_task.cpp:781–784` : tâche HEF de priorité `osPriorityLow`, distincte du thread FFB `osPriorityAboveNormal`.
- `FreeRTOSConfig.h:101` : `configTICK_RATE_HZ = 1000` ; `Board/v3/Src/stm32f4xx_hal_timebase_TIM.c:100–119` configure aussi la base HAL TIM14 à 1 ms.
- `stm32_spi_arbiter.cpp:221–234` : l'arbitre appelle `HAL_SPI_Receive()`, remonte PL, libère la réservation et retourne uniquement `status == HAL_OK`.
- HAL embarqué `ThirdParty/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_spi.c:617–630` : en maître 2 lignes, `HAL_SPI_Receive` délègue à `HAL_SPI_TransmitReceive`.
- Même HAL, lignes `938–969` : la boucle de transfert teste le timeout après les opérations d'émission/réception et sort sur `HAL_TIMEOUT`.
- Même HAL, lignes `1017–1026` : le nettoyage OVR est dans le chemin normal avant l'étiquette `error`. Un `goto error` depuis la boucle saute ce nettoyage.

### Scénario et conséquence

Une lecture HEF dure environ 40–45 µs à la fréquence SPI visée (~656 kHz), hors préemption. Un timeout de 1 ms est donc normalement très supérieur au temps de transfert, mais il expire si le tick avance pendant l'appel. Une préemption par une tâche plus prioritaire peut aussi consommer le délai.

Si le timeout survient après l'émission d'un octet et avant la lecture de sa réponse, le HAL retourne sans abort explicite ni purge RXNE/OVR. L'arbitre remet ensuite le bus à disposition. Le prochain appel HAL peut donc rencontrer un octet reçu en retard ou un état OVR résiduel. Une trame ultérieure peut alors ne plus correspondre aux trois octets de la capture PL courante.

### Ce que Claude affirme trop fortement

- Le taux « environ 4 % par lecture » n'est **pas démontré**. Il suppose des phases de démarrage uniformément distribuées. Le polling est nominalement à 5 ms ; le tick FreeRTOS et la base HAL TIM14 sont tous deux à 1 ms, mais ce sont deux bases temporelles distinctes. Leur phase relative et la gigue de scheduling ne sont pas mesurées. Le comportement peut donc être très différent de 4 % (aucun timeout, ou des timeouts répétitifs si la phase tombe mal).
- La trame décalée est un risque techniquement plausible à partir du chemin d'erreur HAL, mais aucun test host ni capture matérielle ne prouve que le registre DR contient effectivement l'octet résiduel dans la séquence réelle.
- Le code ne publie pas le buffer de l'appel qui retourne `HAL_TIMEOUT` : `t300_buttons.cpp:158–164` sort sans modifier `s_raw_frame`, `s_state` ou `s_have_sample`. La faiblesse est qu'un **appel ultérieur retournant HAL_OK** pourrait, selon l'état périphérique, publier des octets mal alignés. Il faut distinguer cela d'une publication directe d'un buffer partiel.

L'anti-rebond à trois échantillons identiques réduit le risque qu'une lecture fausse isolée déclenche un bouton HID, mais n'établit pas l'intégrité de la donnée brute ni l'absence de séquences répétées.

### Couverture de test

Aucun test host du timeout HAL de 1 ms, de l'état RXNE/OVR après timeout, ni de la récupération de la transaction SPI suivante n'est présent dans la liste des tests contrôlés. Le test `test_drv8301_spi_policy` vérifie la classification DRV8301, pas ce scénario HEF.

**Conclusion M-01 :** le constat mérite d'être conservé, mais remplacer le « 4 % confirmé » par « timeout dépendant de la phase et de la préemption ; désynchronisation plausible à vérifier sur cible ».

---

## 2. M-02 — Sauvegarde SimHub : résultat refusé ignoré

**Verdict : confirmé de bout en bout.**  
**Niveau : MAJEUR.**  
**Confiance : élevée.**

### Preuves source

- `Odrive-Wheel/src/flash_guard.c:21–37` : `odrive_bridge_flash_begin` refuse si `storage_ready` est faux, si une opération Flash est déjà en cours, si un armement est en cours, ou si un axe est armé/demandé/actif.
- `Odrive-Wheel/src/ffb_task.cpp:1166–1171` : `ffb_save_flash()` retourne immédiatement 0 si `odrive_bridge_flash_begin()` échoue.
- `Odrive-Wheel/src/cmd_table.cpp:186–191` : `sys.save!` convertit ce résultat en réponse `FAIL`.
- `ODrive-fw-v0.5.6/.../MotorControl/main.cpp:175–205` : `ODrive::save_configuration()` retourne `false` si la garde refuse l'opération.
- `ODrive-fw-v0.5.6/.../communication/ascii_protocol.cpp:574–587` : `ss` appelle `save_configuration()`, mais ne renvoie pas de statut explicite au client.
- `Odrive-Wheel/tools/simhub-plugin/OdriveProfileService.cs:234–240` : `SaveToFlash()` appelle `ExecOffb("sys.save")`, ignore sa valeur de retour, puis appelle `ODriveSave()`.
- `Odrive-Wheel/tools/simhub-plugin/OdriveSerialCli.cs:143–148` : `ExecOffb` sait retourner la valeur de réponse, mais l'appelant ne la vérifie pas.
- Même fichier, `174–179` : `ODriveSave()` lit la réponse de `ss`, mais retourne toujours `true`.
- `SettingsControl.xaml.cs:614–634` : après le retour sans exception de `SaveToFlash()`, l'interface affiche `saved. board rebooting…`.
- `OdriveProfileService.cs:299–303` : le chemin d'auto-load peut aussi appeler `SaveToFlash()` si `SaveToFlashOnAutoLoad` est activé.

### Scénario et conséquence

Avec un axe armé ou actif, lancer « Save to flash » dans le plugin :

1. `sys.save!` est refusé par FlashGuard et répond `FAIL`.
2. Le plugin ignore cette réponse.
3. `ss` est refusé par FlashGuard ; `save_configuration()` retourne sans redémarrer.
4. `ODriveSave()` retourne quand même `true`.
5. L'interface SimHub affiche un succès et annonce un redémarrage qui n'a pas eu lieu.

Les paramètres peuvent donc rester uniquement en RAM, sans persistance, tandis que le plugin présente l'opération comme réussie. Le refus de sauvegarder axe armé est une protection intentionnelle ; le défaut est l'absence de propagation/contrôle de ce refus dans le plugin.

### Couverture de test

Le test FlashGuard vérifie bien qu'une sauvegarde/armement est refusé quand l'axe est armé ou que le stockage n'est pas prêt. Aucun test de contrat du plugin ne vérifie toutefois la propagation d'un `FAIL` de `sys.save!` ni le cas où `ss` ne provoque pas de reboot.

**Conclusion M-02 :** constat Claude confirmé. Le plugin doit traiter les deux résultats comme des résultats indépendants et ne déclarer la sauvegarde réussie qu'après preuve de persistance/redémarrage.

---

## 3. M-03 — « Erase global » : EEPROM formatée, NVM ODrive non effacée

**Verdict : confirmé ; la description de l'attente UI doit être précisée.**  
**Niveau : MAJEUR.**  
**Confiance : élevée.**

### Preuves source

- `odrive-wheel.html:21197–21235` : `formatOffbEEPROM()` autorise le formatage en deux étapes et accepte comme résultat valide une réponse contenant `ready=0` et `reboot required`.
- `ffb_task.cpp:1413–1463` : après le formatage, `ffb_eeformat()` met `s_storage_initialized = false` et appelle `odrive_bridge_flash_set_storage_ready(false)` aux lignes 1423–1424. Le stockage reste non prêt jusqu'au redémarrage.
- `flash_guard.c:21–37` : une opération Flash normale est refusée quand `storage_ready` est faux.
- `odrive_bridge.cpp:264–271` : `odrive_bridge_flash_begin()` utilise cette garde.
- `MotorControl/main.cpp:208–222` : `ODrive::erase_configuration()` retourne immédiatement si `odrive_bridge_flash_begin()` échoue ; le `NVM_erase()` et le `NVIC_SystemReset()` ne sont donc pas exécutés.
- `ascii_protocol.cpp:574–587` : la commande `se` appelle cette fonction sans réponse d'erreur explicite.
- `odrive-wheel.html:21240–21257` : le bouton Erase formate d'abord l'EEPROM OFFB, puis envoie `se`.
- `odrive-wheel.html:21056–21084` : `sendCmdAndAutoReconnect()` ferme la connexion, attend cinq secondes, puis tente de rouvrir le port.

### Scénario et conséquence

Axes inactifs, cliquer « Erase global » :

1. Le formatage EEPROM OFFB réussit.
2. Le firmware désactive `storage_ready`.
3. L'UI envoie `se`.
4. L'effacement ODrive est refusé par FlashGuard, donc NVM n'est pas effacée et le firmware ne redémarre pas.
5. L'UI ferme tout de même le port, attend cinq secondes, puis peut se reconnecter à **la même carte qui n'a pas redémarré**. Si la reconnexion réussit, le code du bouton peut afficher `erase complete`.

La conséquence n'est donc pas nécessairement une attente infinie : c'est une opération partielle, sans effacement NVM, avec un chemin de reconnexion qui ne prouve pas qu'un redémarrage a eu lieu. Le firmware reste en `storage_ready=false` jusqu'à un redémarrage manuel ; l'armement et les opérations Flash runtime restent bloqués.

**Conclusion M-03 :** constat Claude confirmé, avec correction de formulation : la reconnexion automatique peut aboutir sur la carte non redémarrée, et l'UI peut alors annoncer une réussite trompeuse.

---

## 4. M-04 — Migration Patched v5 : marqueur valide avant disponibilité du masque

**Verdict : confirmé.**  
**Niveau : MAJEUR.**  
**Confiance : élevée sur le chemin logiciel ; moyenne sur la fréquence d'une panne réelle d'écriture/coupure.**

### Preuves côté firmware Patched v5

La migration doit accepter l'état laissé par la branche `HEF4021B`, pas seulement les sauvegardes transactionnelles de FINAL :

- `HEF4021B: Odrive-Wheel/src/gpio_inputs.cpp:85–94` : `pack_cfg()` pose `GPIO6_CFG_HEF4021_MASK_VALID` dans le mot de configuration GPIO6.
- `HEF4021B: Odrive-Wheel/src/gpio_inputs.cpp:188–205` : `gpio_inputs_save()` écrit d'abord les mots de configuration GPIO (dont GPIO6 et son bit MASK_VALID), puis appelle `t300_buttons_save()`.
- `HEF4021B: Odrive-Wheel/src/t300_buttons.cpp:199–210` : `t300_buttons_save()` écrit séparément le mot bas à `0x0275` et le mot haut à `0x0276`. Il ne s'agit pas d'une transaction atomique.
- `HEF4021B: Odrive-Wheel/src/ffb_task.cpp:1107–1113` : le chemin de sauvegarde appelle `gpio_inputs_save()`.

L'ordre est donc bien : **marqueur de masque valide, puis mots du masque**. Une coupure après l'écriture du mot de configuration et avant l'écriture des deux mots, ou entre les deux mots, peut laisser un marqueur valide avec un ou deux mots absents.

### Preuves côté migration actuelle FINAL

- `Odrive-Wheel/src/hef_eeprom_migration.c:23–36` : si le bit MASK_VALID est présent, les lectures de `0x0275` et `0x0276` sont obligatoires ; l'absence d'un seul mot fait retourner `false`.
- `hef_eeprom_migration.c:38–45` : le marqueur de migration n'est écrit qu'après les deux destinations ; cela protège les écritures de destination, mais ne répare pas une source v5 incomplète.
- `Odrive-Wheel/src/eeprom_boot_policy.c:72–85` : l'échec de migration produit `EEPROM_BOOT_MIGRATION_ERROR`.
- `Odrive-Wheel/src/ffb_task.cpp:644–650` : cet état n'est pas accepté comme stockage prêt ; l'initialisation retourne sans autoriser l'armement.

### Couverture de test réelle

`tests/host/test_hef_eeprom_migration.cpp` :
- `15–19` : le faux EEPROM sait retourner « lecture absente » ;
- `36–45` : le jeu de données Patched v5 nominal initialise toujours les deux mots source ;
- `67–75` : le test injecte des échecs d'écriture de migration puis teste la reprise ;
- `78–82` : teste MASK_VALID absent, pas MASK_VALID présent avec un mot source absent.

Il n'existe donc pas de test du cas précis M-04 : **marqueur MASK_VALID présent + lecture absente de 0x0275 ou 0x0276**. Les tests de reprise après échec des six écritures critiques ne couvrent pas ce scénario.

### Conséquence

La carte reste non armable à chaque démarrage tant que l'EEPROM v5 n'est pas récupérée. Le chemin documenté de récupération est un formatage destructif, qui efface les paramètres FFB/GPIO. Le masque incomplet n'est pas automatiquement remplacé par un masque par défaut.

**Conclusion M-04 :** constat Claude confirmé. La mention « coupure entre deux mots » est exacte compte tenu de l'ordre de sauvegarde Patched v5.

---

## 5. M-05 — Cookie EEPROM ancien ou inconnu

**Verdict : confirmé, avec une limite de population importante.**  
**Niveau : MAJEUR pour une EEPROM concernée ; confiance élevée sur le comportement.**

### Preuves source

- `Odrive-Wheel/inc/eeprom_addresses.h:14–27` : l'historique documente les layouts `0x0001` à `0x0004`, le layout courant étant `0x0004`.
- `Odrive-Wheel/src/eeprom_boot_policy.c:68–85` : seuls les cookies v4 et Patched v5 sont acceptés ; tout autre cookie lu produit `EEPROM_BOOT_UNKNOWN_COOKIE`.
- `Odrive-Wheel/src/ffb_task.cpp:644–650` : `UNKNOWN_COOKIE` ne fait pas partie des états autorisant `storage_ready`.
- `flash_guard.c:63–70` : l'armement est refusé lorsque `storage_ready` est faux.
- `tests/host/test_eeprom_boot_policy.cpp:131–136` : le test vérifie qu'un cookie arbitraire `0x1234` produit `UNKNOWN_COOKIE` sans formatage.

L'historique EAGABRIEL contient un ancien layout cookie `0x0002` (commit `80abf5222b7c2232c9dc2a39b5696fa4b097e622`). En revanche, EAGABRIEL au commit de référence `a408ab2` et ADDD `main` utilisent le cookie v4. Une migration directe depuis ces deux versions de référence n'est donc pas touchée par M-05.

### Scénario et conséquence

Une carte possédant une EEPROM S1/S2 avec un cookie historique `0x0002` démarre, lit ce cookie, retourne `UNKNOWN_COOKIE`, laisse le stockage non prêt et refuse l'armement. La récupération proposée par le firmware est un formatage explicite ; elle ne préserve pas les paramètres historiques.

C'est un comportement fail-closed intentionnel, préférable à l'interprétation hasardeuse de données d'un layout inconnu. Mais ce n'est pas une migration transparente et cela doit être annoncé avant mise à jour.

**Réserve historique supplémentaire :** le layout `0x0001` était associé à l'ancienne implantation EEPROM S10/S11, alors que le layout v2 a déplacé l'EEPROM en S1/S2. Le code de démarrage actuel inspecte les pages configurées par le build courant ; aucune migration v1/S10-S11 n'a été identifiée dans les sources examinées. Les utilisateurs venant d'une image aussi ancienne ne doivent pas supposer que leurs paramètres seront repris.

**Conclusion M-05 :** le constat de blocage est exact. Il faut toutefois le présenter comme une incompatibilité avec des firmwares antérieurs au layout v4, et non comme un défaut pour les mises à jour depuis EAGABRIEL HEAD ou ADDD main.

---

## 6. M-06 — Rapports d'intégration, décompte, scripts et journaux

**Verdict : partiellement confirmé ; gravité Claude trop élevée.**  
**Niveau retenu : MINEUR.**  
**Confiance : élevée sur les écarts documentaires observés.**

### Décompte exact des changements

Le comparatif GitHub entre EAGABRIEL `a408ab2` et le commit de code audité par Claude `d3f1913` retourne :

- **57 fichiers changés au total** ;
- **27 fichiers modifiés** ;
- **30 fichiers ajoutés** ;
- 4 295 insertions et 420 suppressions.

Le rapport Claude écrit « 57 fichiers modifiés ». Le nombre 57 correspond au nombre de chemins changés, pas au nombre de fichiers dont le statut Git est `modified`.

`INTEGRATION_REPORT.md:66–105` liste 21 fichiers modifiés et 9 ajoutés, soit 30 chemins. Ce relevé est donc incomplet pour le code cumulé au commit `d3f1913`, après les corrections et ajouts supplémentaires. Il est plus juste de parler d'un rapport d'intégration devenu obsolète que de conclure que son décompte était nécessairement faux au moment de sa rédaction.

### Script de build : affirmation incorrecte

- `INTEGRATION_REPORT.md:110` affirme que `build-local.ps1` a été durci pour ne plus faire de mise à jour, téléchargement ou installation automatique.
- Pourtant, le blob SHA de `build-local.ps1` dans FINAL est **identique** à celui d'EAGABRIEL `a408ab2`.
- Le script contient toujours :
  - `build-local.ps1:47–54` : `git submodule update --init --recursive`, sauf si `-SkipSubmoduleInit` est fourni ;
  - `:77–89` : téléchargement par `Invoke-WebRequest` si les scripts générateurs sont absents ;
  - `:111–118` : installation automatique des paquets Python par `pip install` si les imports échouent.

`-SkipSubmoduleInit` ne neutralise ni les téléchargements ni le `pip install`. **Je n'ai pas exécuté ce script.** Cette vérification statique suffit à invalider l'affirmation « aucune installation/téléchargement automatique » pour le script actuel.

### Documentation et journaux absents

- `CORRECTION_REPORT.md:19` cite `docs/EEPROM_RECOVERY.md`, et `:65` cite aussi `docs/HEF4021BT.md`. Aucun de ces deux fichiers n'existe dans l'arbre actuel de FINAL.
- `INTEGRATION_REPORT.md:163–164` référence `build-local-final.log` et `simhub-build-final.log`. Aucun fichier correspondant n'est suivi dans l'arbre Git actuel.
- L'absence de journaux dans Git ne prouve pas qu'ils n'existaient pas dans le répertoire local de Claude ; elle signifie seulement qu'ils ne sont pas livrés et ne peuvent pas être vérifiés depuis le dépôt.

### Conséquence et niveau

Ces écarts dégradent la traçabilité et la reproductibilité, et le script peut modifier l'environnement de build si on l'exécute sans ses options/prérequis. Ils ne constituent pas en eux-mêmes une anomalie d'exécution FFB ou une corruption moteur. C'est pourquoi je rétrograde M-06 de MAJEUR à **MINEUR**, tout en confirmant les écarts.

---

## 7. Ce que les tests de Claude démontrent — et ne démontrent pas

La lecture des sources de tests confirme plusieurs points du rapport Claude :

- `test_flash_guard.cpp` vérifie le refus d'armement quand `storage_ready=false`, la réservation d'armement et le refus d'écriture en état armé.
- `test_eeprom_boot_policy.cpp` vérifie le cookie inconnu, l'échec de migration et le refus de formatage automatique.
- `test_hef_eeprom_migration.cpp` vérifie les échecs d'écriture de migration et les reprises, mais pas le mot source absent avec MASK_VALID présent.
- Aucun test hôte lu ne simule le timeout HAL de 1 ms et l'état matériel SPI après abandon.
- Aucun test hôte lu ne couvre le scénario complet plugin SimHub « axe armé → sys.save refusé → ss sans reboot → UI annonce saved ».
- Aucun test hôte lu ne couvre le flux Web « format EEPROM réussi → storage_ready=false → se refusé → reconnexion sans reboot ».

Les tests listés comme PASS dans le rapport Claude n'ont pas été réexécutés dans cette contre-expertise. Les journaux de build/test ne sont pas présents dans le dépôt. Je ne certifie donc pas ici leur exécution, seulement le contenu et la portée des tests source.

---

## 8. Verdict de la contre-expertise

**PRÊT SOUS RÉSERVE DE CORRECTIONS — uniquement au sens du périmètre de ces six constats, pas comme validation globale du firmware.**

Avant de considérer le logiciel prêt pour des essais matériels prolongés, je recommande de traiter dans cet ordre :

1. **M-04 migration v5** : définir une récupération non destructive ou un repli explicite lorsque MASK_VALID est présent mais qu'un des deux mots source manque ; ajouter le cas au test.
2. **M-01 HEF** : remplacer le timeout 1 tick par une borne cohérente avec la transaction et garantir le nettoyage/abort du SPI après timeout ; ajouter un test de la transaction suivante. Mesurer `err` et la cohérence raw sur carte avant de se fier aux boutons.
3. **M-03 Erase global** : ne pas envoyer `se` tant que le firmware n'a pas réautorisé les opérations Flash, ou prévoir une séquence de redémarrage intermédiaire puis l'effacement NVM ; vérifier un vrai redémarrage plutôt que seulement une reconnexion série.
4. **M-02 SimHub** : propager les réponses `FAIL` et vérifier la persistance réelle avant d'afficher un succès.
5. **M-05 compatibilité** : documenter les cookies/layouts acceptés et le caractère destructif de la récupération pour les anciennes EEPROM.
6. **M-06 documentation/build** : corriger les rapports, ajouter les documents absents et rendre le script explicitement hors-ligne/sans installation automatique, ou documenter clairement ses effets.

Aucun code n'a été changé dans cette contre-expertise. Aucune conclusion ne remplace un essai sur carte pour le timeout SPI, la coexistence HEF/AS5047P ou la tenue FFB sous charge.
