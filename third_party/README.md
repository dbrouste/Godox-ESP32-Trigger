# Provenance, versions figées et licences

La variante C3, le support X-Sync et la console Web proviennent de [Sakura2222/Godox-C3-IT30PRO](https://github.com/Sakura2222/Godox-C3-IT30PRO), commit `b29c26d9731b3a0fa56f29c175e646f59dd8944e`, sous GPL-3.0-or-later. L'historique Git conserve les auteurs et leurs commits. Les validations historiques ci-dessous concernent principalement la cible S3.

La version de référence actuelle est **v0.6.5**. Les sections ci-dessous présentent les dépendances par version d'intégration et retracent les modifications locales.

Le firmware utilise désormais une file de réception en **PSRAM de 8 Mo**. La réception réelle sur **CH14 / ID OFF** a été validée, comme indiqué dans le README principal.

## v0.6.0 — Détection des candidats et pipeline de référence

[Ran-ying/esp32-godox-flash](https://github.com/Ran-ying/esp32-godox-flash), commit figé :

`c05b3a99139216fc5a53d371445a7ecc348fe88a` — **GPL-3.0-or-later**.

Ce projet a servi de référence pour la détection de candidats en priorité et l'architecture en file à deux tâches. Les variantes de fréquences de réception se fondent sur `main/dsp/channels.inc`.

L'implémentation locale comprend une détection FFT sur neuf segments, un balayage de six bandes de fréquences, une file IQ8 et une validation locale du protocole, adaptés à **ESP-IDF v5.5.5**.

L'origine est indiquée dans `components/godox_protocol/godox_scan.c`. La licence GPL à la racine couvre les composants GPL locaux.

## v0.5.0 — Réception native et sélection locale du canal

L'acquisition RX par rafales s'inspire de [ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr), commit :

`9b61e7465bee6da15209c5c09308043d08c46a1d` — **GPL-3.0-or-later**.

Le fichier S3 d'origine, sa licence et les limites des adaptations sont conservés dans `esp-sdr-reference/`. Il est fourni uniquement à titre de référence et **n'entre pas dans la compilation**.

L'adaptation locale ne reprend que le chemin de captures de **64 Kio à 16 MS/s**, et non la mémoire circulaire continue de 192 Kio. La démodulation discriminante GFSK, les vérifications Godox et la gestion des couples ont été développées localement.

Les validations du RX original et de l'adaptation locale à ESP-IDF v5.5.5 sont consignées séparément. Voir `docs/validation-current.json` pour les validations de réception du projet.

Une entrée S3 a été ajoutée à l'émission IQ locale pour permettre le changement de canal **uniquement à l'arrêt**. Au prochain PLAY, l'initialisation PHY et l'effacement du NCO d'origine sont conservés. Ni la fenêtre RF ni les adresses SRAM n'ont été modifiées. Les changements entre canaux restent à confirmer sur matériel réel.

## v0.4.0 — Police numérique actuelle

[Spleen](https://github.com/fcambus/spleen), commit figé :

`5116f8eac7f65da2cfa169626ec43b5d041665fe`

Copyright (c) 2018–2026 Frederic Cambus — **BSD-2-Clause**.

Les fichiers BDF d'origine en **8×16, 12×24 et 16×32**, ainsi que leur licence complète, se trouvent dans `assets/fonts/spleen/`. Le firmware ne contient que le sous-ensemble ASCII requis. Les matrices de pixels ne sont ni redimensionnées ni redessinées ; les BDF d'origine restent inchangés.

Les informations sur le commit sont conservées dans `source.json`. Spleen sert aux chiffres et aux valeurs. La police QiuYe 16 pixels, décrite ci-dessous, sert aux caractères chinois, aux descriptions anglaises et aux résumés d'exécution.

## v0.3.0 — Police de description et batterie

Les glyphes descriptifs proviennent de `assets/QiuYeYuanTi-16.ttf`, fourni par l'utilisateur. Attributions intégrées : **yzdnn**, **Keitarou Hiraki / Font Silo**. Licence : **SIL OFL 1.1**.

Le fichier original n'a pas été modifié. Le sous-ensemble bitmap embarqué dans StageUI conserve sa licence dans `assets/QiuYeYuanTi-16.LICENSE.txt`.

SHA256 : `179b02c56ffc8683dab39a5e54fc5cc1613fb86e8e7b5f255cd674cda2ac03cc`.

La mention de Noto dans la section v0.2.0 est uniquement historique : Noto n'est plus une dépendance de génération de la police actuelle.

La broche ADC de batterie, le pont diviseur et les points de référence de l'estimation ont été comparés aux exemples **V2/01_ADC_Test** et **V2/11_FactoryProgram/port_adc.cpp** du même commit Waveshare. L'acquisition, le filtrage et la gestion des erreurs sont développés localement.

## v0.2.0 — Écran et glyphes ajoutés

- [Exemples de la carte tactile Waveshare](https://github.com/waveshareteam/ESP32-S3-ePaper-1.54), commit étudié `aaf395c1bbd86f7c5b7a2f9f0401241ff5c44956`. Les broches, la polarité d'alimentation et les registres de coordonnées du FT6336 proviennent de `02_Example/ESP-IDF/V2/13_FT6336_Test/main` et de la configuration V2/11_FactoryProgram. Les classes de la carte sans licence explicite n'ont **pas** été importées directement.
- [Waveshare EPD_1in54_V2.c](https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_1in54_V2.c) : licence de type MIT. Le fichier d'origine intégral, avec sa licence, se trouve dans `waveshare-epd/EPD_1in54_V2.c`, pour tracer les tables LUT et les séquences de registres. `components/stage_ui/epd_lut.h` contient les tables extraites. SPI, les tâches et les délais d'attente sont gérés localement.
- Glyphes chinois : **Noto Sans CJK SC Regular**, sous-ensemble rasterisé StageUI Bitmap, **SIL OFL 1.1**. Licence et copyrights dans `ui-font/OFL.txt` ; aucune modification ou dépendance aux polices du système utilisateur. [Police source](https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf), SHA256 `2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b`. Script de génération : `tools/generate_ui_font.py`. Les données des glyphes C sont soumises à l'OFL ; le nouveau code firmware, à la GPL-3.0-or-later.
- **TinyCC** sert uniquement aux tests locaux sur hôte. Il se trouve dans `artifacts`, ignoré par Git, et n'est pas une dépendance distribuée avec le firmware.

Le DSP exécuté actuellement est une implémentation mathématique locale : `godox_dsp.c` et `dsp_tables.h`. Le périmètre de validation du découpage des longues trames, du fenêtrage/gating et de la correspondance CH figure dans `docs/user-guide.md`. Les séquences de registres RF en amont proviennent des versions figées précisées ci-dessous.

## Pilote effectivement intégré au firmware

[whstudio123/esp32-iq-tx](https://github.com/whstudio123/esp32-iq-tx), commit figé :

`cf88cb6ab367c9db44d5af81d85923cfc883751e` — **GPL-3.0-or-later**.

`esp32_iq_tx/` conserve le code S3, l'API publique, la licence, le README, les attributions et le suivi de provenance de cette version.

Les attributions d'origine et les identifiants SPDX ont été préservés. Les parties rédigées localement sont elles aussi placées sous GPL-3.0-or-later.

ESP-IDF et les bibliothèques PHY propriétaires d'Espressif sont fournis par le SDK installé par l'utilisateur et conservent leurs propres conditions.

**Modifications locales (4 novembre 2026) :**

- Ajout de `iq_tx_deinit` pour libérer, après arrêt RF, le PHY, les horloges des périphériques Wi-Fi et le domaine d'alimentation, puis remettre à zéro l'état de l'API.
- Correction du nettoyage lors d'un échec intermédiaire de l'initialisation Wi-Fi ; après un tel échec, l'application interdit toute nouvelle émission jusqu'au redémarrage.
- Ajout de `iq_tx_play_bounded` pour S3 : préparation PHY/CW du constructeur en dehors de la section critique ; entrée en section critique juste avant l'activation de PLAY, puis appel de l'arrêt d'origine après **380 µs**, avec mesure d'une fenêtre incluant le coût de désactivation.
- Ajout de la dépendance `esp_timer`. Les adresses des registres, la remise à zéro du NCO, la configuration du DAC et les séquences de démarrage/arrêt d'origine ont été conservées.
- L'extension locale ne prend en charge que le **S3** ; le code S31 n'a pas été intégré.

Le README de cette version amont utilisait **ESP-IDF v5.3.5** pour ses tests S3. À la demande de l'utilisateur, ce projet est figé sur **v5.5.5**. La compatibilité compilation/édition de liens et la compatibilité matérielle sont validées séparément. La nouvelle gestion des fenêtres et les cycles répétés init/deinit n'ont pas encore été confirmés sur une carte réelle.

## Protocole et références hors ligne

[mildsunrise/godox-flash-radio](https://github.com/mildsunrise/godox-flash-radio), révision de recherche locale :

`07849bb9796e7aeb12fca8404471f27211d983ca`.

Aucun fichier LICENSE ni déclaration de licence dans `transmitter.py` n'a été trouvé pour ce commit. **Il ne faut donc pas présumer d'une licence MIT ou d'une autre autorisation de redistribution.**

`tools/godox_model.py` implémente indépendamment le protocole décrit et les algorithmes mathématiques ; les coefficients de filtrage passe-bas sont calculés par formule, sans copier le fichier source.

Le dépôt local de recherche en lecture seule `godox-flash-radio/` est exclu par `.gitignore` et n'est pas redistribué comme code autorisé dans ce projet.

Les tests automatiques peuvent importer cette copie pour comparer, octet par octet, les trames et les signaux en bande de base. Pour reproduire cette étude sur une nouvelle machine :

```powershell
git clone https://github.com/mildsunrise/godox-flash-radio.git third_party/godox-flash-radio
git -C third_party/godox-flash-radio checkout 07849bb9796e7aeb12fca8404471f27211d983ca
```

En l'absence de cette copie, **trois tests de comparaison** sont signalés `skipped`. Les autres tests autonomes restent exécutables.

Avant de republier les sources de référence, vérifiez les conditions de licence auprès de leur auteur.

**Lectures complémentaires (sans importation de code) :**

- [Analyse du récepteur Godox X par Martin Sivák](https://marsik.codeberg.page/godox-olympus-protocol-article/)
- [Captures de trames radio X1T par antono / bitDealer](https://gist.github.com/antono/5fe6c459fea414dedf1aa4981794ec3e)

Les descriptions des canaux et de la polarité des bits dans l'ancien gist X1T ne doivent pas remplacer directement la référence CH08 utilisée ici. L'implémentation suit la référence mildsunrise : **CH08 = 2424,5 MHz**, déviation négative pour représenter **1**, et trame courte de **81 bits**. Les règles d'inversion d'octets du nRF24 ne sont pas mélangées à ce protocole.
