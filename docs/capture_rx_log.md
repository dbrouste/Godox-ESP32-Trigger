# Enregistrer directement les journaux de réception

Fermez d'abord le moniteur série, puis ouvrez PowerShell à la racine du projet :

```powershell
./tools/capture_rx_log.ps1 -Port COM5 -Seconds 60
```

Le programme consulte l'état, arrête les tâches en cours, lance un balayage de tous les canaux, l'arrête après 60 secondes, puis exporte les données IQ. Pendant le balayage, appuyez plusieurs fois sur TEST sur un véritable émetteur. Les fichiers sont enregistrés dans `artifacts/rx-logs`. En fin d'opération, l'outil affiche le chemin absolu et vérifie l'intégrité des **16 128 échantillons**.

Pour un canal connu, ajoutez `-Channel 14` afin de recevoir uniquement sur CH14. Sans cette option, le balayage automatique normal est utilisé.

Depuis la v0.6.3, l'export IQ conserve de préférence les échantillons de vérification à **40 MS/s**, utiles lorsqu'un candidat est détecté mais non ajouté à la liste.

La commande suivante affiche séparément le décodage des trames complètes et des en-têtes capturés lors de la vérification :

```sh
python tools/decode_rx_dump.py CHEMIN_DU_JOURNAL
```

Pour exporter uniquement les échantillons déjà conservés par l'appareil :

```powershell
./tools/capture_rx_log.ps1 -Port COM5 -DumpOnly
```

Si `-Port` est omis, le seul périphérique USB Espressif détecté est choisi automatiquement. L'outil utilise `pyserial` de l'environnement Python ESP-IDF existant, gère les requêtes de position du curseur émises par la console et écrit directement les octets reçus dans le fichier. Le terminal ne montre que la progression.

**Attention :** le démarrage d'un nouveau balayage efface les échantillons diagnostiques de la session précédente. Attendez la fin de l'export avant de rouvrir un autre programme série. En cas d'interruption, d'expiration du délai ou de refus d'export par l'appareil, les données déjà reçues restent dans le fichier.

Pour diagnostiquer CH11 et CH14, enregistrez idéalement un balayage indépendant par canal, dans des fichiers différents. L'export contient un seul candidat IQ conservé pendant le balayage : utilisez sa fréquence d'oscillateur local (LO) et les résultats du décodage pour déterminer le canal concerné.
