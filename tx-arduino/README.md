# Godox C3 : émission seule avec Arduino

Projet autonome pour ESP32-C3 SuperMini (Flash 4 Mo), basé sur la partie émission de Sakura, intégrée à cette fork dans le commit a90268f. Radio interne, sans CC2500. Application Arduino `setup()` / `loop()`, compilée comme composant d'ESP-IDF **5.5.x**, avec Arduino-ESP32 **3.3.7** figé.

## Périmètre

- TEST par bouton BOOT (GPIO9) ou console USB série.
- CH 1–32, ID OFF / 1–99, groupe ALL / A–E et puissance manuelle 1/1–1/128.
- Aucun module de réception, FFT, balayage, JOINT, BLE, Web ou écran dans cette cible. Les sources historiques restent dans le dépôt, mais hors du graphe de compilation de `tx-arduino`.
- Les réglages restent en RAM. Au redémarrage : CH8, ID OFF, groupe A, 1/128.
- Le groupe sélectionne les destinataires du réglage de puissance. TEST déclenche les flashs du même CH/ID ; il n'isole pas un groupe.
- Pas de TTL, HSS ni protocole numérique Sony.

## Pourquoi Arduino comme composant ?

Le backend radio utilise des fonctions PHY privées, des registres C3 et 128 Kio de SRAM réservés. Le projet conserve donc la compilation ESP-IDF et ses options PHY / éditeur de liens. Une bibliothèque à déposer directement dans l'IDE Arduino n'est pas validée. Le code applicatif est bien du code Arduino, modifiable dans `main/main.cpp`.

Les bibliothèques Arduino réseau et Bluetooth sont désactivées. Le backend initialise brièvement le pilote Wi-Fi pour la calibration, puis utilise la radio directement. Ne pas ajouter `WiFi.begin()` ou du BLE en parallèle.

## VS Code avec PlatformIO

Installer l'extension PlatformIO IDE, sélectionner la branche `feature/c3-tx-only-arduino`, puis ouvrir le dossier **`tx-arduino`** avec **File → Open Folder** (ou PlatformIO → Open Project). Son `platformio.ini` décrit la cible `c3-tx`.

Utiliser **Build**, **Upload**, puis **Monitor** dans PlatformIO. En terminal :

```powershell
pio run -e c3-tx
pio run -e c3-tx -t upload
pio device monitor -b 115200
```

Le port est détecté automatiquement ; au besoin, ajouter `upload_port = COM6` et `monitor_port = COM6` dans l'environnement. La première compilation télécharge la plateforme pioarduino **55.03.37** (ESP-IDF **5.5.2**) et Arduino **3.3.7**. `framework = espidf` est volontaire : Arduino est fourni par le manifeste de composants, avec `setup()` / `loop()` ; ne pas ajouter une seconde copie avec `framework = arduino`.

Le projet ESP-IDF classique et PlatformIO utilisent des fichiers sdkconfig distincts. Les essais radio restent nécessaires avec la version ESP-IDF fournie par PlatformIO.

## Compilation sous PowerShell ESP-IDF 5.5.x

Depuis la racine du dépôt, après activation de l'environnement ESP-IDF :

```powershell
cd tx-arduino
idf.py set-target esp32c3
idf.py build
python ../tools/check_elf.py build/Godox-C3-TX-Arduino.elf
idf.py -p COM6 flash monitor
```

Adapter COM6. Le gestionnaire de composants télécharge Arduino et ses dépendances à la première compilation. La sortie USB utilise le contrôleur USB Serial/JTAG natif du C3, via USB-C sur SuperMini. Console à 115200 bauds.

Le script de liens refuse un chevauchement DRAM/IRAM avec la SRAM radio. `check_elf.py` vérifie les segments chargés ; les formes d'onde sont générées en RAM, aucun fichier de cache n'est à flasher. La table de partitions par défaut suffit.

Une GitHub Action compile cette cible et publie les binaires et les arguments de flashage. Une compilation réussie ne valide pas l'émission sur un flash réel.

## Utilisation

```text
config 8 0 1 7
sync
fire
```

`config CH ID GROUP STOP` :

| Argument | Valeurs |
| --- | --- |
| CH | 1–32 |
| ID | 0 = OFF, 1–99 |
| GROUP | 0 = ALL, 1 = A, …, 5 = E |
| STOP | 0 = 1/1, 1 = 1/2, …, 7 = 1/128 |

`config` ne transmet rien. `sync` applique mode manuel et puissance au(x) groupe(s). `fire` ou BOOT envoie PREPARE, deux TEST, puis deux UNPREPARE. Chaque commande utilise les trois répétitions radio du backend Sakura.

Cette première cible sert aux essais d'émission manuelle. Elle ne reprend pas le chemin rapide X-Sync de Sakura : les formes d'onde sont générées à chaque commande et PREPARE ajoute un délai. Ne pas la considérer comme un firmware de synchronisation sur griffe ; aucun branchement au contact central n'est utilisé ici. Une future synchro nécessitera cache TEST, maintien PREPARE et mesure de la latence sur matériel.

## Validation et limites

Les tests hôte `tests/test_tx_arduino.py` vérifient les trames transmises, la sélection des canaux, la puissance, le nettoyage après erreurs et la reprise. Ils simulent le backend radio. Le workflow fournit la validation de compilation réelle lorsqu'il réussit ; les essais radio, la latence et la compatibilité avec chaque flash restent à réaliser.

La correction de quartz de −77 kHz dans `godox_dsp.c` est héritée du SuperMini mesuré par Sakura, pas étalonnée pour toutes les cartes.

Licence GPL-3.0-or-later ; attributions et licences : `../third_party/README.md` et `../LICENSE`.

### Placement mémoire des tables DSP

La cible TX précalcule ses tables Q15/Q14 en Flash (`GODOX_DSP_FLASH_TABLES=1`), ce qui retire 3 074 octets de tables de la RAM statique et leur initialisation au premier envoi. Les autres cibles conservent leur chemin d'origine. Le générateur est `tools/generate_dsp_q15.c`.

Après mise à jour, refaire **Build**. Le correctif porte sur les sources ; aucune modification de `sdkconfig` n'est nécessaire. La protection de la SRAM radio reste active. Le workflow conserve le rapport mémoire et les fichiers de placement même en cas d'échec.

Le test hôte compare les deux chemins sur 256 trames (32 canaux, ID OFF/99, trois commandes et une trame de puissance) : même durée et écart maximal autorisé de 1 LSB sur chaque composante I/Q 10 bits.

## Diagnostic MF12

Sur le flash : CH01, ID OFF, groupe A, r?ception radio, mode manuel, faible puissance.
Envoyer `diag` pour 60 essais automatiques (12 corrections de -250 ? +250 kHz,
5 s?quences par fr?quence). Chaque correction commence par SYNC de puissance 1/128.
Les cas sont affich?s avant ?mission, suivis du r?sultat logiciel; 1,2 s de pause
permet d'observer le flash. BOOT interrompt le balayage. La correction et la
s?quence par d?faut sont r?tablies ? la fin, le CH/ID/groupe/puissance restent
ceux du diagnostic. Aucun acquittement du flash n'est disponible.

```text
diag
diag 1 0 1 7
config 1 0 1 7
probe -77 0 20
```

`probe CORR_KHZ MODE GAP_MS` m?morise les param?tres radio puis d?clenche une fois.
Mode 0 = PREPARE, TEST x2, UNPREPARE x2; mode 1 = TEST seul;
mode 2 = PREPARE, pause configurable, TEST seul. Les r?p?titions RF internes
restent inchang?es. `sync` permet de tester la puissance avec la correction
courante; `probe -77 0 20` r?tablit les valeurs historiques et ?met un TEST.
La correction est limit?e ? +/-250 kHz, les d?lais ? 1000 ms.
