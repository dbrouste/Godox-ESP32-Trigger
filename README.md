# Godox-ESP32-Trigger — ESP32-C3 / ESP32-S3

**Cible émission seule ESP32-C3 avec Arduino : [tx-arduino/README.md](tx-arduino/README.md).**

Contrôlez des flashs Godox à l'aide d'un ESP32-S3 doté d'un écran e-paper tactile. Le projet prend en charge le déclenchement répété sur un couple canal (CH) / ID et le déclenchement successif de plusieurs couples découverts par analyse des signaux radio présents sur le terrain. L'émission et la réception radio utilisent le matériel intégré à l'ESP32-S3.

Version S3 de référence : **v0.6.5**. Environnement imposé : **ESP-IDF v5.5.5**. Matériel cible : **Waveshare ESP32-S3-ePaper-1.54**, écran tactile 200 × 200 pixels.

**Ce projet est destiné uniquement à l'apprentissage, à la recherche sur les protocoles et à l'expérimentation. Il appartient à chaque utilisateur de respecter la réglementation radio locale, de vérifier les fréquences, la puissance, les émissions parasites et les conditions d'utilisation, et d'obtenir les autorisations requises avant tout essai.**

![Interface réelle du firmware : menu, contrôle du flash, édition du canal, déclenchement groupé, réception et compteur](docs/images/overview.png)

Les illustrations sont générées directement à partir des fonctions de rendu C et des polices embarquées du firmware, en résolution native 200 × 200 pixels. Les valeurs et les groupes détectés sont des exemples. Voir [la génération des images](docs/images/README.md).

## Variante ESP32-C3 SuperMini

Cette branche intègre [Sakura2222/Godox-C3-IT30PRO](https://github.com/Sakura2222/Godox-C3-IT30PRO), révision `b29c26d9731b3a0fa56f29c175e646f59dd8944e`, tout en conservant la cible S3 d'origine. Le C3 utilise sa radio 2,4 GHz interne en I/Q, sans CC2500 externe, avec 4 Mo de Flash et sans PSRAM.

![Prototype C3 sur Sony ZV-E10](docs/images/godox-c3-hotshoe-test.jpg)

- Synchronisation mécanique X-Sync : GPIO4 relié au contact central et GND à la masse de la griffe, avec pull-up et interruption sur front descendant. Vérifier les niveaux électriques avant raccordement.
- Maintien en état prêt par PREPARE toutes les 950 ms ; formes d'onde précalculées. L'auteur annonce 3,45 ms pour le premier paquet, 6,01 ms pour trois paquets et un essai réussi au 1/160 s sur Sony ZV-E10. Ces mesures restent à reproduire sur notre matériel.
- BOOT (GPIO9) : appui court pour alterner veille X-Sync et configuration BLE/Web ; appui long (≥ 0,55 s) pour un TEST. LED GPIO8 : allumée en veille X-Sync, éteinte en attente BLE, clignotante pendant émission/balayage.
- Console Web [web/index.html](web/index.html) : Web Bluetooth (Godox-C3), WebSerial et WebUSB/OTG Android ; réglage CH, ID, groupe, puissance, synchronisation de puissance (`sync`) et TEST.
- Recherche active de flashs en mode RX (`prange`) : balayage des 100 ID par canal, puis recherche dichotomique en sept étapes avec confirmation visuelle de l'utilisateur.
- Réception GFSK et FFT à neuf fenêtres en arithmétique entière 32 bits : décodage annoncé de 152 ms à 5,5 ms sur C3 ; mode JOINT conservé.
- Compatibilité annoncée Godox iT30 Pro. Le TTL, le HSS et le protocole numérique Sony ne sont pas implémentés par cette synchronisation X-Sync.

### Compilation C3 (Windows, ESP-IDF 5.5.x)

```powershell
./tools/build.ps1 -IdfPath C:\tools\esp-idf-v5.5.4 -Target esp32c3
python -m esptool --chip esp32c3 -p COM6 -b 921600 --before usb_reset --after hard_reset write_flash "@build_c3/flash_args"
```

Adapter le chemin ESP-IDF et le port COM. Le script vérifie les limites SRAM RF (0x3fca0000..0x3fcc0000).

Pour ouvrir la console Web sur Chrome/Edge :

```powershell
python -m http.server 8088 --directory web
```

Ouvrir http://localhost:8088 sur le poste local. Pour une utilisation distante de Web Bluetooth, privilégier un hébergement HTTPS. Le port USB-C sert également à l'alimentation 5 V et à la console.

Pour compiler la variante S3 avec le script Windows, utiliser `-Target esp32s3`. Les sections suivantes décrivent principalement cette variante et les validations historiques de l'amont S3.

## Fonctionnalités

| Fonction | Description |
| --- | --- |
| [Contrôle du flash](docs/user-guide.md#single) | Régler CH, groupe, ID, puissance, nombre de déclenchements et intervalle ; lancer une séquence finie avec BOOT |
| [Déclenchement groupé](docs/user-guide.md#joint) | Identifier les couples CH / ID des émetteurs présents et les déclencher successivement avec des réglages communs |
| [Ajout manuel](docs/user-guide.md#manual) | Enregistrer plusieurs couples CH / ID, avec ID OFF, détection des doublons et sauvegarde persistante |
| [Balayage des signaux](docs/user-guide.md#scan) | Explorer automatiquement CH1 à CH32, reconnaître ID OFF ou 1–99 et mémoriser jusqu'à 32 couples |
| [Édition tactile](docs/user-guide.md#parameters) | Clavier numérique et boutons de sélection ; sauvegarde des paramètres dans la NVS |
| [Cache des formes d'onde](docs/user-guide.md#preparation) | Préparer les formes d'onde après un changement de paramètres, avec progression affichée |
| [État à l'écran](docs/user-guide.md#display) | Rafraîchissement partiel, compteur d'exécution, arrêt et pourcentage de batterie estimé à partir de la tension |
| [Gestion de l'alimentation](docs/user-guide.md#power) | PWR revient au menu depuis une fonction ; au menu, PWR efface l'écran et met en veille |
| [Diagnostic série](docs/user-guide.md#console) | Configurer, consulter l'état, recevoir sur un canal fixe et exporter les captures IQ |

Le déclenchement groupé utilise une seule chaîne radio et envoie les commandes les unes après les autres : il existe donc un décalage temporel entre les couples. TEST déclenche les flashs ayant le même CH / ID. Le choix Group détermine à quel groupe la puissance est configurée ; ALL configure séparément les groupes A à E.

## Matériel et validation

- Testé avec la **Waveshare ESP32-S3-ePaper-1.54** : écran e-paper 200 × 200, tactile FT6336 et boutons BOOT / PWR.
- Configuration vérifiée : **ESP32-S3-PICO-1**, 8 Mo de Flash, 8 Mo de PSRAM Octal. Flash DIO à 40 MHz, PSRAM à 40 MHz et CPU à 240 MHz par défaut.
- Un utilisateur a confirmé le déclenchement du **Godox V850II**. Les autres flashs et émetteurs Godox X doivent être testés individuellement.
- L'intégration PHY privée impose **ESP-IDF v5.5.5**.

Les 32 canaux et deux tables de fréquences ont été vérifiés en rejeu hors ligne. En v0.6.3, un essai réel de balayage automatique a confirmé **CH14 / ID OFF** : sur une session de 60 secondes, un candidat a été trouvé après environ 7 secondes et confirmé à 10,6 secondes, avec 6 595 acquisitions et aucune erreur d'acquisition. Les délais réels sur les autres canaux, à d'autres distances ou en présence d'interférences restent à vérifier. Cette capture radio provient de la v0.6.3 ; l'ajout manuel et la navigation PWR ont été testés sur hôte, mais restent à vérifier sur le matériel.

## Compilation et flashage

Installez et activez [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5), puis exécutez depuis la racine du projet :

```sh
idf.py set-target esp32s3
idf.py build
python tools/check_elf.py build/Godox-S3-Trigger.elf --waves components/godox_waveform/waves
idf.py -p YOUR_PORT flash monitor
```

Remplacez `YOUR_PORT` par le port réellement détecté, par exemple `COM5` sous Windows ou `/dev/ttyACM0` sous Linux. Dans le PowerShell ESP-IDF de Windows, `./tools/build.ps1` compile également le projet et vérifie les zones mémoire réservées à la radio.

Tous les pilotes, glyphes et fichiers de formes d'onde nécessaires à la compilation sont inclus. Au premier flashage, utilisez la commande `flash` complète pour écrire la table des partitions et l'application. Pour la cible S3, une Flash de 8 Mo est requise (voir [partitions.csv](partitions.csv)).

Le firmware produit se trouve dans `build/Godox-S3-Trigger.bin`. Les `.bin` de `components/godox_waveform/waves/` sont des données I/Q.

## Premiers pas

Le [guide illustré](docs/user-guide.md) détaille les réglages, la réception, la gestion des couples, le déclenchement groupé, la préparation des formes d'onde, l'arrêt, la batterie, la veille et les commandes série.

### Déclenchement sur un canal

1. Configurez CH, Group et ID sur le flash. Pour un ancien modèle sans réglage d'ID, utilisez OFF.
2. Depuis le menu principal, ouvrez « 引闪控制 » (contrôle du flash), puis touchez les paramètres pour faire correspondre CH / ID au flash.
3. Pour un premier essai, utilisez par exemple CH08, groupe A, ID OFF, puissance 1/128, 3 déclenchements et un intervalle de 1 000 ms.
4. Lorsque la préparation est terminée, appuyez sur **BOOT** pour démarrer. Pendant l'exécution, appuyez à nouveau sur BOOT ou touchez Arrêter en bas de l'écran.

| Paramètre | Valeurs |
| --- | --- |
| CH | 1–32 |
| Group | ALL, A–E |
| ID | OFF, 1–99 |
| Puissance | De 1/128 à 1/1 par valeurs entières de diaphragme |
| Nombre | 1–999 |
| Intervalle | 1–60 000 ms |

L'intervalle correspond à la cadence demandée au logiciel. Le recyclage du flash, la préparation radio et l'envoi à plusieurs couples influencent la cadence réelle. Si celle-ci ne peut être respectée, l'écran peut afficher une indication de retard. Le système ne reçoit pas d'acquittement des flashs : le compteur mesure les commandes envoyées, et non les éclairs effectivement produits.

### Déclenchement groupé

1. Si les CH / ID sont connus, ouvrez « 共同引闪 » (déclenchement groupé), puis « 已存 » (couples enregistrés) et « 手动添加 » (ajout manuel). Ajoutez autant de couples que nécessaire.
2. Si vous devez découvrir des couples inconnus, ouvrez « 接收信号 » (réception des signaux).
3. Faites émettre TEST à chaque émetteur présent. La réception continue jusqu'à l'arrêt manuel, pendant au maximum deux minutes.
4. Les couples CH / ID confirmés sont mémorisés. La section « 已存 » permet de les consulter, de parcourir les pages et de vider la liste.
5. Revenez au déclenchement groupé, réglez la puissance, le nombre de cycles, l'intervalle et le groupe communs, puis appuyez sur **BOOT**.

Le balayage nécessite de véritables émissions radio. La confirmation à deux fréquences d'échantillonnage attend des signaux répétés. La file de quatre tampons en PSRAM permet l'acquisition et le décodage en parallèle, mais les captures et les changements de fréquence créent encore des périodes sans réception.

Le pourcentage de batterie est estimé à partir de la tension. Depuis une fonction, PWR arrête la tâche et retourne au menu principal. Depuis le menu, PWR blanchit l'écran et passe en veille ; PWR permet ensuite le réveil.

## Port série et journaux

```text
status
plan
set ch 8
set group ALL
set id OFF
set power 1/128
set count 3
set interval 1000
prepare
stage
stop
```

`stage` exécute le programme de déclenchement ; `stop` l'arrête. `scan` lance le balayage automatique, `scan 14` reçoit uniquement sur CH14 et `rx_dump` exporte les IQ conservées. L'ancienne commande diagnostique `fire [gap_ms]` émet deux trames TEST sur CH08 / ID OFF ; `dryrun [gap_ms]` affiche le plan hors ligne.

Fermez les autres moniteurs série pour enregistrer directement le balayage et les IQ dans un fichier :

```powershell
./tools/capture_rx_log.ps1 -Port COM5 -Seconds 60
```

La variante multiplateforme est `python tools/capture_rx_log.py --port YOUR_PORT --seconds 60` ; elle nécessite `pyserial`. Voir [l'exportation des journaux](docs/capture_rx_log.md).

## Structure et développement

| Répertoire | Contenu |
| --- | --- |
| `main/` | Démarrage et console série |
| `components/` | Protocole, formes d'onde, émission/réception RF, tâches, tactile et écran |
| `assets/` | Police QiuYe, fontes bitmap Spleen et licences |
| `third_party/` | Pilotes figés, provenance et licences |
| `tools/` | Compilation, génération des formes d'onde et des captures d'interface, export des journaux |
| `tests/` | Tests sur hôte et captures IQ réelles |
| `docs/` | Documentation actuelle et historique de validation |

La version actuelle a réussi **116 tests sur hôte** et une compilation ESP-IDF v5.5.5 dans l'environnement de développement. Trois tests comparatifs sont ignorés lorsque les sources de recherche externes facultatives sont absentes. Voir [le guide de développement](docs/development.md) et [les résultats de validation](docs/validation-current.json).

## Licence et remerciements

Le code du projet est distribué sous **GPL-3.0-or-later** (voir [LICENSE](LICENSE)). La police QiuYe est sous SIL OFL 1.1, Spleen sous BSD-2-Clause et les tables EPD Waveshare conservent leur licence MIT d'origine.

Remerciements à whstudio123/esp32-iq-tx, ESPARGOS/esp-sdr et aux chercheurs ayant documenté le protocole Godox. Les révisions, adaptations et attributions détaillées figurent dans [les mentions tierces](third_party/README.md).

La puissance d'émission, les rayonnements parasites et la conformité réglementaire du PHY radio privé doivent être vérifiés sur le matériel réel. Godox et les autres marques citées appartiennent à leurs titulaires respectifs.
