# Images de l'interface du firmware

Ces images proviennent directement de la fonction `stage_view_render()` de `components/stage_ui/stage_view.c`, avec les glyphes embarqués dans le firmware.

`tools/render_ui.c` construit des états d'exemple et appelle la véritable fonction de rendu pour produire des images monochromes de **200 × 200 pixels**. `tools/render_ui.py` convertit simplement les images PBM en PNG et assemble la vue d'ensemble, sans redimensionner les pages.

| Fichier | Écran |
| --- | --- |
| home.png | Menu principal |
| control.png | Contrôle du flash |
| editor.png | Clavier numérique CH |
| joint.png | Déclenchement groupé |
| scan.png | Réception en cours et couples détectés |
| running.png | Compteur d'exécution |
| group.png / id.png / power.png | Édition du groupe, de l'ID radio et de la puissance |
| count.png / interval.png | Nombre de déclenchements et intervalle |
| preparing.png | Progression de la préparation des formes d'onde |
| scan-empty.png | Attente d'un signal radio |
| targets.png / targets-page2.png / targets-empty.png | Liste des couples, pagination et liste vidée |
| joint-running.png | Cycles du déclenchement groupé |
| done.png / stopped.png | Exécution terminée ou arrêt manuel |
| prepare-error.png | Exemple d'échec de préparation |
| sleep.png | Écran blanc en veille |
| manual.png / manual-saved.png / manual-duplicate.png | Ajout manuel, confirmation de sauvegarde et doublon |

Le niveau de batterie, les paramètres, les couples et les compteurs sont des données d'exemple permettant de reproduire les illustrations. Voir [le guide utilisateur](../user-guide.md).

Après avoir installé `tools/requirements.txt` et un compilateur C natif, exécutez à la racine du projet :

```sh
python tools/render_ui.py
python tools/render_ui.py --check
```

Compilateurs pris en charge : `cc`, GCC, Clang et TinyCC. Utilisez `--compiler PATH` pour indiquer un exécutable particulier.

Lorsque l'interface change, régénérez les images depuis le firmware. Le README principal utilise `overview.png`.

## Photo du prototype C3

`godox-c3-hotshoe-test.jpg` est une photo fournie par l'utilisateur du projet Sakura2222, montrant le prototype ESP32-C3 SuperMini monté sur la griffe d'un Sony ZV-E10. Elle a été réduite proportionnellement et compressée.
