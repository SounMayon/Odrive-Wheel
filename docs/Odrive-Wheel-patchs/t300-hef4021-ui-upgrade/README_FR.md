# Extension T300 / HEF4021 — interface de diagnostic Odrive-Wheel

Ce correctif ajoute une première intégration de l'extension T300 à l'outil Web `Odrive-Wheel/tools/odrive-wheel.html`.

## Ce que fait cette version

- Ajoute la commande série en lecture seule `t300.status?`.
- Expose l'état 24 bits déjà acquis par le pilote. La commande ne déclenche **aucune transaction SPI** : elle lit seulement le dernier échantillon en cache.
- Ajoute dans **Inputs (GPIO)** un panneau T300 avec les 24 bits, numérotés HID 41 à 64, l'état actif/relâché, la trame brute, le masque décodé, les compteurs de lectures réussies et d'échecs/skips ainsi qu'une estimation de la fréquence de lecture.
- Retire GPIO6/PB2 de la liste des entrées génériques : ce GPIO est réservé à LATCH/PL des HEF4021.
- Conserve GPIO1 à GPIO4, les pédales, le moteur, le FFB, le MT6701 et le pilote SPI partagé existant.

Les 15 boutons déjà testés par VKB Joy Tester correspondent aux numéros HID :
`42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56`.

## Fichiers modifiés

Le script modifie quatre fichiers de ton dépôt :

1. `Odrive-Wheel/inc/t300_buttons.h`
2. `Odrive-Wheel/src/t300_buttons.cpp`
3. `Odrive-Wheel/src/cmd_table.cpp`
4. `Odrive-Wheel/tools/odrive-wheel.html`

Il crée automatiquement une sauvegarde de ces quatre fichiers dans un dossier frère `*.t300-ui-backup/<horodatage>` avant toute écriture.

## Application sous Windows / PowerShell 7

L'archive doit être extraite où tu veux. Depuis la racine du dépôt, celle qui contient le sous-dossier `Odrive-Wheel`, commence par un test à blanc :

```powershell
py .\apply_t300_ui_patch.py --repo . --dry-run
```

Puis applique le patch :

```powershell
py .\apply_t300_ui_patch.py --repo .
```

Si le script est dans un autre dossier, remplace `.\apply_t300_ui_patch.py` par son chemin complet. Le script refuse de modifier quoi que ce soit si les points d'insertion ne correspondent pas exactement.

Ensuite :

```powershell
git diff --check
git status --short
```

## Tests natifs sur le dépôt modifié

Depuis la racine du dépôt :

```powershell
& 'CHEMIN\VERS\t300-hef4021-ui-upgrade\tests\run-native-test-against-repo.ps1' -RepoRoot .
```

Le test compile le pilote T300 **directement depuis ton dépôt modifié** et vérifie le décodeur 24 bits, l'état initialisé, le compteur de lectures réussies, le compteur d'échecs et la conservation de la dernière trame valide lorsqu'un transfert échoue.

Sous Linux/WSL :

```bash
/path/to/t300-hef4021-ui-upgrade/tests/run-native-test-against-repo.sh .
```

## Compilation ARM

Utilise la même toolchain GCC ARM 12.2.1 que lors de ta compilation réussie. Depuis la racine du dépôt :

```powershell
.\build-local.ps1 -ToolchainBin $ToolchainBin
```

Ne flashe pas avant que les tests natifs et la compilation ARM soient réussis. Exporte également ton profil JSON Odrive-Wheel avant toute mise à jour.

## Vérification après flash

1. Ouvre `Odrive-Wheel/tools/odrive-wheel.html` dans Chrome ou Edge.
2. Connecte la carte avec **Connect**.
3. Ouvre **Inputs (GPIO)**.
4. Le panneau **Thrustmaster T300 RS — 3 × HEF4021BT** doit afficher les changements lorsque tu appuies sur les boutons.
5. La fréquence estimée doit évoluer autour de la cadence de lecture du pilote (le moniteur Web interroge le cache à 5 Hz ; il ne ralentit pas le scan SPI).

## Interprétation des diagnostics

- `ready=1` signifie que l'initialisation de la sortie PB2/LATCH a réussi ; cela ne suffit pas à prouver qu'une trame vient d'être lue.
- `OK` est le nombre de lectures SPI réussies depuis l'initialisation.
- `Errors/skips` compte les transferts non réalisés ou échoués. Avec l'arbitrage SPI partagé, certains skips peuvent être normaux lorsque le bus est occupé ; le compteur est cumulatif et ne doit pas être interprété seul comme une panne.
- L'interface affiche **Lecture active** uniquement si le compteur de succès continue d'avancer ; sinon elle indique que la dernière lecture est ancienne.
- `RAW` contient les quatre octets de la trame reçue, préfixe compris. `MASK` est l'état décodé actif-haut sur 24 bits.

Cette première étape est un moniteur et un diagnostic. Elle ne propose pas encore de réaffecter les numéros HID ni de renommer les boutons depuis l'interface.

## Références de version

Le HTML public `tools/odrive-wheel.html` a été vérifié à la révision `07096e0978b1cb0294e434610d2ee34a54a4ae79` ; son blob GitHub est `f318a942421248b8c988aac9d56ec36b2d9edee7`. Les points d'insertion du script ont été vérifiés contre cette version et `cmd_table.cpp` à la même révision (blob `9ef382ea71cbd43f1d6c3cc9188bae92c213de5d`).
