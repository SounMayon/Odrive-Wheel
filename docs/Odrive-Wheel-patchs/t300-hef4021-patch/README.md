# Odrive-Wheel patch — T300 RS / 3× HEF4021BT (24 boutons)

Ce kit ajoute la lecture des commandes du volant Thrustmaster T300 RS à Odrive-Wheel, sans changer le descripteur HID existant ni la partie FFB.

## Base source inspectée

- Dépôt : `eagabriel/Odrive-Wheel`
- Branche : `main`
- Commit inspecté : `a2beb5cfc9e42a103f42e0aa1cb5e2b8daf5c6a2`
- Carte visée : MKS XDrive Mini V1.0, build Odrive-Wheel `HW_VERSION_MAJOR=3`, `HW_VERSION_MINOR=6`

Le script vérifie des points d'insertion uniques dans ces fichiers. Si ton fork a divergé et que les points d'insertion ne correspondent plus, il s'arrête au lieu de modifier les fichiers à l'aveugle.

## Ce que le patch fait

1. Ajoute `t300_buttons.h` et `t300_buttons.cpp`.
2. Ajoute à `Stm32SpiArbiter` une lecture SPI avec PL/LATCH actif HIGH, sous le même garde atomique que les autres transferts bloquants.
3. Configure SPI3 en 8 bits, LSB-first, CPOL bas, première arête, prescaler 32.
4. Capture le registre avec PL HIGH pendant 5 µs, puis PL LOW et lecture de **4 octets**.
5. Reproduit le traitement Thrustmaster/OpenFFBoard pour 24 boutons : le premier octet est le préfixe/ID, les 24 bits suivants sont inversés et masqués avec `0x00FFFFFF` (`1 = appuyé`).
6. Fusionne les boutons avec `rpt.buttons` sans changer le descripteur USB. Le descripteur Odrive-Wheel actuel déclare déjà 64 boutons.
7. Réserve GPIO6/PB2 au signal PL ; une ancienne configuration EEPROM `gpio.6.*` n'est plus appliquée.

### Pourquoi 4 octets et non 3 ?

Le pilote Thrustmaster `SPIButtons.cpp` d'OpenFFBoard calcule, pour le mode TM et 24 boutons, `bytes = 1 + ((numButtons + 2) / 8)`, soit 4 octets. Il décale ensuite le mot de 8 bits avant inversion et masque. Le patch suit ce format. Ton ancien code Arduino ne conservait que deux octets dans le masque 16 bits parce que la variable du premier `shiftIn()` était écrasée ; ce n'est pas suffisant pour 24 commandes.

## Répartition HID

Pour ne pas déplacer les affectations déjà enregistrées de GPIO1–4, le patch place le T300 sur les bits **40 à 63** du masque HID, soit les boutons Windows **41 à 64**. Les GPIO existants gardent leurs indices actuels. Vérifie toutefois qu'aucun GPIO configuré en mode `BUTTON` n'utilise déjà un index 40 à 63 (`gpio.1.idx?` à `gpio.4.idx?`) : ces entrées seraient en collision avec le T300. Au besoin, réaffecte ces GPIO sur 0 à 39. Les GPIO configurés en mode `AXIS` pour les pédales ne sont pas concernés. Si tu préfères attribuer les boutons T300 aux boutons HID 1–24, change `T300_HID_FIRST_BIT` dans `Odrive-Wheel/inc/t300_buttons.h` de `40u` à `0u`, en vérifiant d'abord les collisions avec les entrées GPIO existantes.

## Câblage

| MKS XDrive Mini V1.0 | Carte boutons T300 / HEF4021 |
|---|---|
| 3V3 | VCC (3,3 V) des trois HEF4021 |
| GND | GND commun |
| GPIO6 / PB2 | PL / LATCH commun |
| SPI3 SCK / PC10 | CP / CLOCK commun |
| SPI3 MISO / PC11 | DS / DATA série de la chaîne |
| SPI3 MOSI / PC12 | Non raccordé |

Ne pas alimenter les HEF4021 en 5 V dans ce montage : leurs sorties doivent rester compatibles avec les entrées 3,3 V du STM32. Vérifie le repérage du connecteur sur ton PCB avant raccordement.

**GPIO6/PB2 est réservé** au LATCH après installation. Ne configure plus `gpio.6.*` ni `axis0.config.gpio6_mode` pour une autre fonction.

## Installation dans ton fork

1. Clone ton fork avec le sous-module OpenFFBoard :

   ```bash
   git clone --recurse-submodules https://github.com/<TON_COMPTE>/Odrive-Wheel.git
   cd Odrive-Wheel
   ```

   Si le dépôt est déjà cloné :

   ```bash
   git submodule update --init --recursive
   ```

2. Crée une branche dédiée et vérifie que ton arbre de travail est propre :

   ```bash
   git switch -c feature/t300-hef4021
   git status
   ```

3. Décompresse ce kit à côté du dépôt, par exemple dans `../t300-hef4021-patch/`.

4. Vérifie d'abord les points d'insertion sans modifier le dépôt :

   ```bash
   python ../t300-hef4021-patch/apply_patch.py --repo . --dry-run
   ```

5. Applique les changements :

   ```bash
   python ../t300-hef4021-patch/apply_patch.py --repo .
   ```

   Le script sauvegarde les fichiers originaux dans un dossier voisin `../<nom-du-depot>.t300-patch-backup/<horodatage>/`. Il ne touche pas au descripteur HID, au MT6701, aux paramètres moteur ou à l'EEPROM ODrive.

6. Vérifie le diff :

   ```bash
   git diff --check
   git status --short
   git diff -- Odrive-Wheel/ ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware/Drivers/STM32/
   ```

7. Lance le test natif du décodeur (sans matériel STM32) :

   ```bash
   bash ../t300-hef4021-patch/tests/run-native-test.sh
   ```

   Résultats attendus : `T300 decoder tests: PASS ...` et
   `T300 driver native integration: PASS`. Le second test compile également
   `t300_buttons.cpp` contre de petits stubs HAL/arbiter pour vérifier la
   syntaxe C++ et le comportement de fusion HID ; ce n'est pas une simulation
   électrique du SPI ni un build ARM.

8. Compile le firmware, sans le flasher tout de suite.

## Compilation avec GitHub Actions

Le dépôt possède déjà `.github/workflows/build.yml`. Il compile sur Ubuntu avec `gcc-arm-none-eabi`, initialise les sous-modules, génère les fichiers ODrive autogénérés, puis lance `make`.

Le workflow existant se déclenche sur les Pull Requests vers `main` ou `master`, et sur les push vers ces branches. Pour compiler ta branche dédiée :

1. `git add` les changements, puis `git commit -m "Add T300 RS HEF4021 button input"`.
2. `git push -u origin feature/t300-hef4021`.
3. Ouvre une Pull Request de `feature/t300-hef4021` vers `main` de ton fork.
4. Dans GitHub → Actions, ouvre **Build Firmware**. Le job doit se terminer au vert.
5. Télécharge l'artefact `odrive-wheel-firmware` ; il contient `odrive-wheel.bin`.

Le dépôt amont est utilisé uniquement comme référence ; ce kit ne pousse aucun changement sur le dépôt d'origine.

## Compilation locale sous Windows 10/11

Le dépôt fournit `build-local.ps1` à sa racine. Depuis PowerShell, à la racine du dépôt :

```powershell
.\build-local.ps1
```

Le script détecte normalement ARM GNU Toolchain, initialise les sous-modules,
prépare les fichiers autogénérés et compile avec MSYS2. Par défaut, il attend
MSYS2 sous `C:\msys64\usr\bin\bash.exe`. Pour un autre emplacement :

```powershell
.\build-local.ps1 -MsysBash "D:\msys64\usr\bin\bash.exe"
```

Pour une compilation incrémentale après le premier build :

```powershell
.\build-local.ps1 -NoClean -SkipSubmoduleInit
```

## Compilation locale sous Linux / WSL

Prérequis indiqués par `docs/BUILDING.md` :
- ARM GNU Toolchain `arm-none-eabi-gcc` 12.x ;
- GNU Make ;
- Python 3 avec `pyyaml`, `jinja2`, `jsonschema` ;
- sous-modules Git initialisés.

Sous Linux/WSL, depuis la racine du dépôt :

```bash
cd ODrive-fw-v0.5.6/ODrive-fw-v0.5.6/Firmware
mkdir -p autogen
python3 ../tools/odrive/version.py --output autogen/version.c
python3 interface_generator_stub.py --definitions odrive-interface.yaml --template fibre-cpp/interfaces_template.j2 --output autogen/interfaces.hpp
python3 interface_generator_stub.py --definitions odrive-interface.yaml --template fibre-cpp/function_stubs_template.j2 --output autogen/function_stubs.hpp
python3 interface_generator_stub.py --definitions odrive-interface.yaml --generate-endpoints ODrive --template fibre-cpp/endpoints_template.j2 --output autogen/endpoints.hpp
python3 interface_generator_stub.py --definitions odrive-interface.yaml --template fibre-cpp/type_info_template.j2 --output autogen/type_info.hpp
cd ../../../Odrive-Wheel
make clean
make -j4
```

Sorties attendues : `Odrive-Wheel/build/odrive-wheel.elf`, `.hex` et `.bin`.

## Vérifications après compilation et avant flash

- `git diff --check` ne doit rien signaler.
- Les deux tests natifs doivent passer (décodeur et intégration du pilote avec stubs).
- Le build ARM doit produire ELF/HEX/BIN.
- Ne flashe pas avant d'avoir sauvegardé ton JSON de configuration Odrive-Wheel.
- Premier test du T300 : alimentation logique 3,3 V uniquement, moteur désarmé, puis vérification de chaque bouton dans le contrôleur de jeu Windows.
- Vérifie que la MKS reste reconnue comme un seul périphérique USB et que le test FFB précédent fonctionne toujours.

## Limites de validation de ce kit

Le décodeur pur est accompagné d'un test natif. Le patch cible la structure des sources inspectée au commit indiqué ci-dessus. Le test natif du décodeur ne remplace pas une compilation croisée ARM. Ce kit n'a pas été compilé avec `arm-none-eabi-gcc` dans l'environnement de préparation et n'a pas été testé électriquement sur ta carte. Le build GitHub Actions de ton fork (ou `build-local.ps1`) est donc obligatoire avant flash.
