# Godox C3 : émission seule avec Arduino

Projet autonome pour ESP32-C3 SuperMini (Flash 4 Mo), basé sur la partie émission de Sakura, intégrée à cette fork dans le commit a90268f. Radio interne, sans CC2500. Application Arduino `setup()` / `loop()`, compilée comme composant d'ESP-IDF **5.5.x**, avec Arduino-ESP32 **3.3.7** figé.

## Configuration validee (11 decembre 2026)

Branche d'utilisation: `feature/c3-tx-validated`. La branche
`feature/c3-tx-only-arduino` conserve les diagnostics avec les anciens
reglages de demarrage.

Au demarrage: CH01 / ID OFF / A / 1/128, profil D (quantification I/Q
et coefficient gaussien corriges), amplitude I/Q 48, correction 0 Hz,
un TEST sans PREPARE ni UNPREPARE. Le canal, le groupe et la puissance
restent configurables. Les commandes de diagnostic restent disponibles
pour comparaison; un redemarrage restaure ces valeurs.

Essais MF12, CH01, ID OFF, A, 1/128, 20 tirs par configuration:

| Distance | Profil | Amplitude configuree | Reussites |
| --- | --- | ---: | ---: |
| 30 cm | A | 384 (inactive) | 18/20 |
| 30 cm | B | 384 | 19/20 |
| 30 cm | C | 384 (inactive) | 11/20 |
| 30 cm | D | 384 | 20/20 |
| 1 m | D | 384 | 20/20 |
| 3 m | A | 384 (inactive) | 0/20 |
| 3 m | B | 384 | 18/20 |
| 3 m | D | 384 | 20/20 |
| 3 m | D | 48 | 20/20 |
| 3 m | D | 24 | 17/20 |
| 3 m | D | 12 | 10/20 |
| 3 m | D | 3 | 0/20 |

Aucun declenchement multiple ni erreur TX signales. A courte distance,
le test SYNC puis FIRE a egalement ete confirme par l'operateur pour
la sequence 1/128, 1/16, 1/64, 1/4, 1/32, 1/8, 1/128, avec D/48/0 Hz
et un TEST seul. Resultats de banc manuels, pas de mesure optique ou
spectrale absolue. Portee maximale, TTL, latence et synchro Sony non valides.

## Périmètre

- TEST par bouton BOOT (GPIO9) ou console USB série.
- CH 1–32, ID OFF / 1–99, groupe ALL / A–E et puissance manuelle 1/1–1/128.
- Aucun module de réception, FFT, balayage, JOINT, BLE, Web ou écran dans cette cible. Les sources historiques restent dans le dépôt, mais hors du graphe de compilation de `tx-arduino`.
- Les réglages restent en RAM. Au redémarrage : CH01, ID OFF, groupe A, 1/128.
- Le groupe sélectionne les destinataires du réglage de puissance. TEST déclenche les flashs du même CH/ID ; il n'isole pas un groupe.
- Pas de TTL, HSS ni protocole numérique Sony.

## Pourquoi Arduino comme composant ?

Le backend radio utilise des fonctions PHY privées, des registres C3 et 128 Kio de SRAM réservés. Le projet conserve donc la compilation ESP-IDF et ses options PHY / éditeur de liens. Une bibliothèque à déposer directement dans l'IDE Arduino n'est pas validée. Le code applicatif est bien du code Arduino, modifiable dans `main/main.cpp`.

Les bibliothèques Arduino réseau et Bluetooth sont désactivées. Le backend initialise brièvement le pilote Wi-Fi pour la calibration, puis utilise la radio directement. Ne pas ajouter `WiFi.begin()` ou du BLE en parallèle.

## VS Code avec PlatformIO

Installer l'extension PlatformIO IDE, sélectionner la branche `feature/c3-tx-validated`, puis ouvrir le dossier **`tx-arduino`** avec **File → Open Folder** (ou PlatformIO → Open Project). Son `platformio.ini` décrit la cible `c3-tx`.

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
config 1 0 1 7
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

`config` ne transmet rien. `sync` applique mode manuel et puissance au(x) groupe(s). `fire` ou BOOT envoie un seul TEST, sans PREPARE ni UNPREPARE. Les deux trames de `sync` gardent le chemin radio testé.

Cette première cible sert aux essais d'émission manuelle. Elle ne reprend pas le chemin rapide X-Sync de Sakura : les formes d'onde sont générées à chaque commande et la latence reste à mesurer. Ne pas la considérer comme un firmware de synchronisation sur griffe ; aucun branchement au contact central n'est utilisé ici. Une future synchro nécessitera cache TEST, maintien PREPARE et mesure de la latence sur matériel.

## Validation et limites

Les tests hôte `tests/test_tx_arduino.py` vérifient les trames transmises, la sélection des canaux, la puissance, le nettoyage après erreurs et la reprise. Ils simulent le backend radio. Le workflow fournit la validation de compilation réelle lorsqu'il réussit ; les essais radio, la latence et la compatibilité avec chaque flash restent à réaliser.

Le chemin TX utilise une correction de 0 Hz, testee sur un SuperMini. La correction historique de -77 kHz reste disponible pour les diagnostics.

Licence GPL-3.0-or-later ; attributions et licences : `../third_party/README.md` et `../LICENSE`.

### Placement mémoire des tables DSP

La cible TX précalcule ses tables Q15/Q14 en Flash (`GODOX_DSP_FLASH_TABLES=1`), ce qui retire 3 074 octets de tables de la RAM statique et leur initialisation au premier envoi. Les autres cibles conservent leur chemin d'origine. Le générateur est `tools/generate_dsp_q15.c`.

Après mise à jour, refaire **Build**. Le correctif porte sur les sources ; aucune modification de `sdkconfig` n'est nécessaire. La protection de la SRAM radio reste active. Le workflow conserve le rapport mémoire et les fichiers de placement même en cas d'échec.

Le test hôte compare les deux chemins sur 256 trames (32 canaux, ID OFF/99, trois commandes et une trame de puissance) : même durée et écart maximal autorisé de 1 LSB sur chaque composante I/Q 10 bits.

## Diagnostic MF12

Sur le flash : CH01, ID OFF, groupe A, r?ception radio, mode manuel, faible puissance.
Envoyer `diag` pour 60 essais automatiques (12 corrections de -250 a +250 kHz,
5 sequences par frequence; numeros de cas historiques conserves).
Chaque cas envoie SYNC puis TEST, avec une puissance differente parmi 1/128,
1/64, 1/32, 1/16, 1/8. Pour `diag CH ID GROUP STOP`, STOP (3..7) est le
point de depart du cycle. Une pause de 1 s apres SYNC permet de lire l'ecran,
puis une pause de 1,5 s apres TEST permet d'observer l'eclair. BOOT interrompt
le balayage. A la fin, correction et sequence validees par defaut et puissance de
depart sont restaurees dans l'ESP32, sans retransmission au flash.
Les retours ESP_OK ne sont pas des acquittements du flash.

`fine` concentre le diagnostic sur CH01 / ID OFF / A, de -100 a +100 kHz
par pas de 10 kHz (21 points aller, 21 retour), avec le mode 0 et le delai 20 ms.
Chaque point teste les deux fonctions, avec cinq puissances cycliques.
`fine MODE GAP_MS PASSES` permet de choisir une sequence et 1 ou 2 passages.
Faire les essais a distance et orientation fixes, noter CASE, puissance
reellement affichee et eclair oui/non; recommencer a une autre distance
sans changer les autres conditions.

```text
diag
fine
fine 1 0 1
fine 2 80 2
config 1 0 1 7
probe -77 0 20
```

`probe CORR_KHZ MODE GAP_MS` m?morise les param?tres radio puis d?clenche une fois.
Mode 0 = PREPARE, TEST x2, UNPREPARE x2; mode 1 = TEST seul;
mode 2 = PREPARE, pause configurable, TEST seul. Les r?p?titions RF internes
restent inchang?es. `sync` permet de tester la puissance avec la correction
courante; `probe -77 0 20` r?tablit les valeurs historiques et ?met un TEST.
La correction est limit?e ? +/-250 kHz, les d?lais ? 1000 ms.

## Benchmark du nombre de trames TEST (MF12)

Regler manuellement le flash en RX, CH01, ID OFF, groupe A, M 1/128.
Le benchmark ne fait pas de SYNC et ne modifie pas la puissance du flash.
Il teste TEST seul puis PREPARE + TEST (20 ms de pause logicielle) pour
1, 2, 3 copies TEST, a chaque correction de frequence.
PREPARE et les autres commandes conservent leurs 3 copies d'origine.
Intervalle entre copies TEST : 900 us. Fenetre de saisie BOOT de 2 s apres chaque tir, plus 0,8 s entre cas.

- bench : 18 corrections (-200 a +200 kHz, pas de 25 kHz, plus -77 kHz),
  108 cas de 3 tirs chacun (324 tirs). BOOT arrete le benchmark.
- bench 0 : 6 cas a 0 kHz, 3 tirs par cas.
- bench 150 5 : 6 cas a +150 kHz, 5 tirs par cas (1 a 10 autorises).
- reps 1 : une seule copie TEST pour fire/probe; reps 2 1500 : deux copies,
  intervalle de 1500 us. 1 a 3 copies et 0 a 5000 us autorises.
- config 1 0 1 7 puis reps 1 puis probe 0 1 0 : TEST unique sans PREPARE.
- reps 3 : retour aux 3 copies / 900 us.

Apres chaque tir, appuyer bri?vement sur BOOT une fois par eclair observe.
Ne rien faire si aucun eclair. Le compteur est valide au relachement du bouton
(apres anti-rebond de 30 ms). Une pression longue (700 ms) interrompt le
benchmark; le tir interrompu n'est pas note comme rate.
Ne pas appuyer pendant les pauses entre cas (clics ignores, appui long actif).
Le benchmark imprime un CSV entre BENCH_SUMMARY_BEGIN et BENCH_SUMMARY_END,
meme si interrompu. scored = tirs notes; missed/single/multiple = categories;
tx_error = erreurs du pilote; unscored = tirs emis mais non notes.
success_pct = 100 * single/scored (NA si aucun tir note).
Les cas partiels ne sont pas consideres comme valides a 100 % du plan.
Les commandes diag/fine gardent leur ancien comportement (BOOT = arret immediat).
TX_us mesure la duree logicielle complete du tir (pas la latence optique).
ESP_OK n'est pas un acquittement du flash. A la fin, le benchmark restaure
les valeurs radio validees (0 kHz, mode 1, 1 copie / 900 us).

## Banc RF ESP-SDR (CH01 / ID OFF)

Le mode RF est indépendant de la configuration normale (CH, ID, puissance,
correction, mode et répétitions). Il réutilise le DSP et le backend radio
sans changer la modulation ni le backoff RF. Une seule copie physique par
émission, aucun SYNC, aucune commande associée.

**Éteindre le MF12 avant ce test spectral** : les TEST peuvent déclencher le
flash de manière répétée. Garder le S3 au même emplacement et au même gain
que lors de la mesure du X1.

```text
rf_freq 2413.0
rf_test 100 100
rf_prepare 100 100
rf_stop
```

- rf_freq MHZ : fréquence nominale CH01, réglable de 2412.75 à 2413.25 MHz
  (défaut 2413.0, correction 0 Hz). La fréquence physique reste à mesurer.
- rf_test / rf_prepare COUNT PERIOD_MS : 1 à 1000 émissions, période de
  départ à départ de 20 à 10000 ms, sous réserve du temps de traitement.
  100 émissions à 100 ms durent environ 10 s. Aucune rafale de rattrapage.
- rf_stop ou BOOT arrête entre deux émissions ; les autres commandes sont
  refusées pendant le test. La console affiche le nombre envoyé et la durée.
- Pas d'acquittement du flash ; utiliser le SDR pour vérifier les émissions.


### RF lab: experimental DSP profiles

The startup default is the validated profile D, scale 48. Profiles are RAM-only and
apply to all transmissions, including the existing bench, sync and fire.

| Serial command | Action |
| --- | --- |
| `a` | Original DSP |
| `b` | Corrected I/Q scale only |
| `c` | Corrected Gaussian centre coefficient only |
| `d` | Both corrections |
| `l` | Show selected profile and scale |
| `l 48` | Set nominal corrected I/Q amplitude (1..384; B/D only) |
| `t` | 50 single TEST frames, one per 100 ms |
| `p` | Same, PREPARE instead of TEST |
| `t 100 100` | 100 single TEST frames, 100 ms spacing |
| `s` | Stop RF frame train (BOOT also stops it) |
| `f 2413.0` | RF lab nominal frequency in MHz, 2412.75..2413.25 |
| `n 10` | Fixed one-TEST benchmark, 10 trials (1..100; `n` = 100) |

RF lab commands use CH01/ID OFF, independent of normal TX settings.
Set the MF12 manually to 1/128 for the benchmark. Press BOOT once per
observed flash during the 2 s scoring window; hold to abort. The CSV summary
records the DSP profile, scale, correction and all outcome counts.

Start B/D at the conservative default scale 48 and increase gradually (96,
192, 384) while checking for RX/TX overload. Set a common SDR gain and geometry
for A/B/C/D, reset max-hold for each capture, and record the chosen scale.
A/C retain the original scaling; the displayed scale is inactive for them.
No changes to the PHY power/backoff, protocol or timing are made by the profiles.

Offline FFT from the actual C3 generator (Linux/WSL, no RF):

    python3 tools/compare_c3_dsp.py --scale 384

Run from the repository root. The reported dBc values are relative to each
profile's own simulated peak, not measured RF power.

### Automatic RF diagnostic sequences

- w : 2 passes of nominal TEST frequencies 2412.750, .875, 2413.000,
  .125, .250, .125, .000, 2412.875 MHz. DSP profile/scale unchanged.
- r : 2 passes through r0..r5: full PHY setup without PLAY, zero IQ,
  constant IQ (2412 MHz), +1 MHz, +2 MHz, -1 MHz. Same LO, DAC rate,
  backoff and 380 us bounded playback (except r0).
- w 500 3 / r 500 3 : custom dwell in ms (250..5000), passes (1..10).
- r0 through r5 : one individual probe stage.
- s or BOOT : stop. No continuous carrier; bursts start at 50 ms intervals
  within each stage; 250 ms silent separation. Existing settings preserved.

Observe the waterfall or live spectrum, not accumulated max-hold.
Use manual RX gain; reduce gain or increase distance if overload is suspected.
Turn the MF12 off while doing spectral sweeps.

### Long-window IQ test

- v : automatic 17-stage sequence, 1.5 s per stage, one pass.
- v 2000 2 : 2 s per stage, two passes (same limits as r/w).
- Stage 1: normal PHY preparation without PLAY. Then, for each PLAY duration
  380 us, 1 ms, 5 ms and 20 ms: zero IQ, -1 MHz, +1 MHz, +2 MHz.
- Tone frequencies are nominal 2411, 2413, 2414 MHz with LO at 2412 MHz.
- 150 ms burst period and 250 ms silent stage separation. s or BOOT aborts
  between bounded bursts. The MF12 should be off during these RF tests.
- All tones use a 15360-word phase-continuous loop, 40 MS/s, and selected
  scale (start at 48). Longer gates allow interrupts and are best-effort.
- Normal Godox timing is unchanged. Use a fixed RX gain and 16 MS/s
  centred at 2416 MHz; observe waterfall/live spectrum rather than max hold.

### Hardware channel sweep and read-only trace

- h : 18 stages, 1.5 s per stage, one pass, Wi-Fi channels 1,3,5,7,9,11.
  For each channel: PHY without PLAY, zero IQ, +1 MHz tone; 20 ms PLAY
  windows where applicable, 150 ms burst interval and 250 ms gaps.
  h 3000 1 changes dwell/cycles; s or BOOT aborts.
- reg : one CH1 +1 MHz diagnostic burst at current scale, with SRAM
  readback before RF ownership and register snapshots before/after PLAY.
- reg 7 0 : channel 7 preparation only. reg 7 1 : zero IQ; reg 7 3 : tone.
  Channels 1..11, probe modes 0..5. REG_BEGIN/REG_END delimit output.
  Register values are observations, not proof of actual DAC output.
  The snapshots add a little latency to this single diagnostic burst.
- For h, use RX centre 2442 MHz, 80 MS/s, analog bandwidth open, fixed
  gain, waterfall/live trace; keep MF12 off. Do not use accumulated max hold.

### Independent RF references T15-T17

Reboot the C3 before each test to isolate radio initialization. Use fixed
RX gain, 80 MS/s centred at 2442 MHz, open bandwidth, live waterfall.
MF12 off. Each command runs CH1,3,5,7,9,11 for 3 s per channel.
- wifi: standard ESP-IDF Wi-Fi AP beacons, HT20, TX power limit 7 dBm,
  WPA2 isolated AP without IP service; no experimental IQ backend.
- cw: stock Wi-Fi calibration followed by vendor PHY certification CW
  start/stop; 20 ms pulses every 150 ms, 12 dB requested backoff.
  No direct RF register writes, SRAM or IQ replay in this reference.
- iq: same channel sequence using the experimental IQ backend at +1 MHz,
  20 ms nominal PLAY; set scale with l 48 before running.
- wifi/cw/iq 5000 1: dwell 5 s, one pass; s or BOOT stops between pulses.
  Any reference initialization/cleanup fault requires a board reset.
